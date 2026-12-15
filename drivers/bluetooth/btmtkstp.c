// SPDX-License-Identifier: GPL-2.0
/*
 * Bluetooth on the MediaTek MT8590's built-in connectivity subsystem
 * (CONSYS), reached over BTIF.
 *
 * The CONSYS is an MCU with Bluetooth and WiFi cores. The host talks to it
 * through BTIF, a UART-like FIFO (driven by 8250_of, this is its serdev
 * child), using STP: a framing protocol that multiplexes the Bluetooth HCI
 * stream with WMT, the MCU's control channel. This driver powers the CONSYS
 * up, brings STP up, downloads the ROM patches over WMT, turns the
 * Bluetooth function on and exposes it as an HCI device.
 *
 * The protocol is re-implemented from MediaTek's 3.10 vendor driver
 * (drivers/misc/mediatek/conn_soc: stp_core.c, wmt_core.c, wmt_ic_soc.c,
 * mt8590/mtk_wcn_consys_hw.c): the command bytes and the order are theirs.
 *
 * STP frame: 4-byte header, payload, 2-byte CRC (CRC-16/ARC, low byte
 * first). header[0] = 0x80 | seq << 3 | ack, header[1] = type << 4 |
 * len >> 8, header[2] = len & 0xff, header[3] = (h0 + h1 + h2) & 0xff.
 * A header with len 0 is a bare acknowledgement (no CRC follows). The link
 * starts in "mandatory" mode (no sequence numbers, CRC or checksum, all
 * zero) and is switched to "full" mode (7-frame window, acks and
 * retransmission) by a WMT command.
 */

#include <linux/clk.h>
#include <linux/crc16.h>
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/hex.h>
#include <linux/soc/mediatek/mt8590-consys.h>
#include <linux/io.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_reserved_mem.h>
#include <linux/pm_runtime.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/reset.h>
#include <linux/serdev.h>
#include <linux/skbuff.h>
#include <linux/sort.h>
#include <linux/timer.h>

#include <net/bluetooth/bluetooth.h>
#include <net/bluetooth/hci_core.h>
#include <net/bluetooth/hci_h4.h>

#define STP_HDR_SIZE		4
#define STP_CRC_SIZE		2
#define STP_MAX_PAYLOAD		2048
#define STP_SEQ_MASK		7
#define STP_WINSIZE		7
#define STP_RETX_MS		180
#define STP_RETRY_LIMIT		10

/* STP channel ("task") numbers */
#define STP_T_BT		0
#define STP_T_WMT		4
#define STP_T_STP		5	/* firmware messages: asserts, dumps */
#define STP_T_INFO		6

#define WMT_TIMEOUT		msecs_to_jiffies(3000)
#define WMT_PATCH_HDR_SIZE	28
#define WMT_PATCH_FRAG_SIZE	1000U

/* infracfg: CONSYS -> DRAM remap (vendor CONSYS_EMI_MAPPING, 0x10001310) */
#define INFRA_CONSYS_EMI_REMAP	0x310
#define CONSYS_EMI_REMAP_EN	BIT(12)
#define CONSYS_EMI_REMAP_MASK	GENMASK(12, 0)
/* where the vendor cleared the firmware's control block in that window */
#define CONSYS_EMI_CTRL_OFFSET	0x80000
#define CONSYS_EMI_CTRL_SIZE	(343 * 1024)

enum stp_mode {
	STP_MODE_OFF,
	STP_MODE_MAND,
	STP_MODE_FULL,
};

enum stp_rx_state {
	RX_SYNC,
	RX_HDR,
	RX_DATA,
	RX_CRC,
};

struct mtkstp_patch {
	const struct firmware *fw;
	u8 seq;
	u8 addr[4];
};

struct mtkstp_dev {
	struct hci_dev *hdev;
	struct serdev_device *serdev;
	struct device *dev;

	struct clk *mcu_clk;
	struct reset_control *mcu_rst;
	struct regulator *vcn18, *vcn28, *vcn33_bt, *vcn33_wifi;
	struct regmap *infracfg;
	struct resource emi;

	/* frames ready for the wire */
	struct sk_buff_head rawq;
	struct work_struct tx_work;

	/* STP link, under lock */
	spinlock_t lock;
	enum stp_mode mode;
	struct sk_buff_head pendq;		/* payloads waiting for window */
	struct sk_buff *unacked[STP_SEQ_MASK + 1];
	u8 txseq, txack, rxack, expected;
	int winspace;
	int retries;
	struct timer_list retx_timer;

	/* receive parser, only touched from receive_buf */
	enum stp_rx_state rx_state;
	u8 rx_hdr[STP_HDR_SIZE];
	unsigned int rx_hdr_len;
	unsigned int rx_len;
	unsigned int rx_crc_len;
	u8 rx_crc[STP_CRC_SIZE];
	struct sk_buff *rx_frame;

	/* H:4 reassembly of the Bluetooth channel */
	struct sk_buff *rx_skb;
	u8 rx_align, rx_pad;

	/* CONSYS users (Bluetooth, WiFi): the first powers it up */
	struct mutex users_lock;
	unsigned int users;

	/* WMT: one command in flight */
	struct mutex wmt_lock;
	struct completion wmt_done;
	struct sk_buff *wmt_evt;		/* under lock */
};

/* --- wire ---------------------------------------------------------------- */

static bool trace;
module_param(trace, bool, 0644);
MODULE_PARM_DESC(trace, "Log every STP frame header");

static void stp_trace(struct mtkstp_dev *bdev, const char *dir,
		      const u8 *h, unsigned int len)
{
	if (trace)
		bt_dev_info(bdev->hdev, "STP %s %4ph +%u", dir, h, len);
}

static void mtkstp_tx_work(struct work_struct *work)
{
	struct mtkstp_dev *bdev = container_of(work, struct mtkstp_dev, tx_work);
	struct sk_buff *skb;
	int len;

	while ((skb = skb_dequeue(&bdev->rawq))) {
		len = serdev_device_write_buf(bdev->serdev, skb->data, skb->len);
		if (len < 0)
			len = 0;
		skb_pull(skb, len);
		if (skb->len) {
			/* FIFO full: write_wakeup reschedules us */
			skb_queue_head(&bdev->rawq, skb);
			break;
		}
		kfree_skb(skb);
	}
}

static void mtkstp_write_wakeup(struct serdev_device *serdev)
{
	struct mtkstp_dev *bdev = serdev_device_get_drvdata(serdev);

	schedule_work(&bdev->tx_work);
}

/* --- STP transmit ---------------------------------------------------------- */

static struct sk_buff *stp_build(struct mtkstp_dev *bdev, u8 type,
				 const u8 *data, unsigned int len, u8 seq)
{
	struct sk_buff *f;
	u8 *h;
	u16 crc;

	f = alloc_skb(STP_HDR_SIZE + len + STP_CRC_SIZE, GFP_ATOMIC);
	if (!f)
		return NULL;

	h = skb_put(f, STP_HDR_SIZE);
	h[1] = type << 4 | ((len >> 8) & 0x0f);
	h[2] = len & 0xff;
	if (bdev->mode == STP_MODE_FULL) {
		h[0] = 0x80 | seq << 3 | bdev->txack;
		h[3] = h[0] + h[1] + h[2];
		crc = crc16(0, data, len);
	} else {
		h[0] = 0x80;
		h[3] = 0;
		crc = 0;
	}
	skb_put_data(f, data, len);
	h = skb_put(f, STP_CRC_SIZE);
	h[0] = crc & 0xff;
	h[1] = crc >> 8;

	return f;
}

static void stp_queue_raw(struct mtkstp_dev *bdev, struct sk_buff *f)
{
	struct sk_buff *c = skb_clone(f, GFP_ATOMIC);

	stp_trace(bdev, "tx", f->data, f->len - STP_HDR_SIZE);

	if (c)
		skb_queue_tail(&bdev->rawq, c);
}

static unsigned int stp_outstanding(struct mtkstp_dev *bdev)
{
	return (bdev->txseq - bdev->rxack - 1) & STP_SEQ_MASK;
}

/* Called with lock held: move payloads from pendq onto the wire. */
static void stp_kick(struct mtkstp_dev *bdev)
{
	struct sk_buff *p, *f;
	bool sent = false;

	while (bdev->mode != STP_MODE_OFF &&
	       (bdev->mode != STP_MODE_FULL || bdev->winspace > 0) &&
	       (p = skb_dequeue(&bdev->pendq))) {
		u8 type = p->cb[0];

		f = stp_build(bdev, type, p->data, p->len, bdev->txseq);
		kfree_skb(p);
		if (!f)
			continue;

		if (bdev->mode == STP_MODE_FULL) {
			stp_queue_raw(bdev, f);
			bdev->unacked[bdev->txseq] = f;
			bdev->txseq = (bdev->txseq + 1) & STP_SEQ_MASK;
			bdev->winspace--;
		} else {
			skb_queue_tail(&bdev->rawq, f);
		}
		sent = true;
	}

	if (!sent)
		return;
	if (bdev->mode == STP_MODE_FULL)
		mod_timer(&bdev->retx_timer,
			  jiffies + msecs_to_jiffies(STP_RETX_MS));
	schedule_work(&bdev->tx_work);
}

/* Takes ownership of @p on success only (as hdev->send must). */
static int stp_send(struct mtkstp_dev *bdev, u8 type, struct sk_buff *p)
{
	unsigned long flags;

	if (p->len > STP_MAX_PAYLOAD)
		return -EMSGSIZE;

	p->cb[0] = type;
	spin_lock_irqsave(&bdev->lock, flags);
	if (bdev->mode == STP_MODE_OFF) {
		spin_unlock_irqrestore(&bdev->lock, flags);
		return -ENOTCONN;
	}
	skb_queue_tail(&bdev->pendq, p);
	stp_kick(bdev);
	spin_unlock_irqrestore(&bdev->lock, flags);

	return 0;
}

/* Called with lock held. */
static void stp_send_ack(struct mtkstp_dev *bdev)
{
	struct sk_buff *f = alloc_skb(STP_HDR_SIZE, GFP_ATOMIC);
	u8 *h;

	if (!f)
		return;
	h = skb_put(f, STP_HDR_SIZE);
	h[0] = 0x80 | bdev->txack;
	h[1] = 0;
	h[2] = 0;
	h[3] = h[0];
	stp_trace(bdev, "tx", h, 0);
	skb_queue_tail(&bdev->rawq, f);
	schedule_work(&bdev->tx_work);
}

/* Called with lock held: the peer has everything up to and including @ack. */
static void stp_rx_ack(struct mtkstp_dev *bdev, u8 ack)
{
	u8 s = bdev->rxack;
	unsigned int n = 0, out = stp_outstanding(bdev);

	if (ack == bdev->rxack)
		return;

	/* is @ack one of the frames in flight? */
	while (n < out) {
		s = (s + 1) & STP_SEQ_MASK;
		n++;
		if (s == ack)
			break;
	}
	if (s != ack) {
		bt_dev_dbg(bdev->hdev, "stale ack %u (rxack %u txseq %u)",
			   ack, bdev->rxack, bdev->txseq);
		return;
	}

	while (bdev->rxack != ack) {
		bdev->rxack = (bdev->rxack + 1) & STP_SEQ_MASK;
		kfree_skb(bdev->unacked[bdev->rxack]);
		bdev->unacked[bdev->rxack] = NULL;
	}
	bdev->winspace += n;
	bdev->retries = 0;

	if (stp_outstanding(bdev))
		mod_timer(&bdev->retx_timer,
			  jiffies + msecs_to_jiffies(STP_RETX_MS));
	else
		timer_delete(&bdev->retx_timer);

	stp_kick(bdev);
}

static void stp_retx_timeout(struct timer_list *t)
{
	struct mtkstp_dev *bdev = timer_container_of(bdev, t, retx_timer);
	unsigned long flags;
	u8 s;

	spin_lock_irqsave(&bdev->lock, flags);
	if (bdev->mode != STP_MODE_FULL || !stp_outstanding(bdev))
		goto out;

	if (++bdev->retries > STP_RETRY_LIMIT) {
		bt_dev_err(bdev->hdev, "STP: no ack for seq %u after %d retries",
			   (bdev->rxack + 1) & STP_SEQ_MASK, STP_RETRY_LIMIT);
		bdev->retries = 0;
	}

	for (s = (bdev->rxack + 1) & STP_SEQ_MASK; s != bdev->txseq;
	     s = (s + 1) & STP_SEQ_MASK)
		if (bdev->unacked[s])
			stp_queue_raw(bdev, bdev->unacked[s]);

	mod_timer(&bdev->retx_timer, jiffies + msecs_to_jiffies(STP_RETX_MS));
	schedule_work(&bdev->tx_work);
out:
	spin_unlock_irqrestore(&bdev->lock, flags);
}

static void stp_reset(struct mtkstp_dev *bdev, enum stp_mode mode)
{
	unsigned long flags;
	int i;

	spin_lock_irqsave(&bdev->lock, flags);
	bdev->mode = mode;
	skb_queue_purge(&bdev->pendq);
	for (i = 0; i <= STP_SEQ_MASK; i++) {
		kfree_skb(bdev->unacked[i]);
		bdev->unacked[i] = NULL;
	}
	/* as stp_rest_ctx_state() */
	bdev->txseq = 0;
	bdev->txack = 7;
	bdev->rxack = 7;
	bdev->expected = 0;
	bdev->winspace = STP_WINSIZE;
	bdev->retries = 0;
	bdev->rx_state = RX_SYNC;
	spin_unlock_irqrestore(&bdev->lock, flags);

	timer_delete_sync(&bdev->retx_timer);
}

/* --- STP receive ------------------------------------------------------------ */

static int mtkstp_recv_event(struct hci_dev *hdev, struct sk_buff *skb)
{
	struct hci_event_hdr *hdr = (void *)skb->data;

	/*
	 * The controller reports two extended feature pages, then refuses to
	 * read page 2 (status 0x30), which fails the stack's init. Found by
	 * Cinder's hci_stp.
	 */
	if (hdr->evt == HCI_EV_CMD_COMPLETE && skb->len >= 8 &&
	    get_unaligned_le16(skb->data + 3) == HCI_OP_READ_LOCAL_EXT_FEATURES &&
	    skb->data[5] == 0 && skb->data[7] > 1)
		skb->data[7] = 1;

	return hci_recv_frame(hdev, skb);
}

static const struct h4_recv_pkt mtkstp_recv_pkts[] = {
	{ H4_RECV_ACL,   .recv = hci_recv_frame },
	{ H4_RECV_SCO,   .recv = hci_recv_frame },
	{ H4_RECV_EVENT, .recv = mtkstp_recv_event },
};

static void stp_deliver(struct mtkstp_dev *bdev, u8 type, struct sk_buff *p)
{
	unsigned long flags;

	switch (type) {
	case STP_T_BT:
		bdev->rx_skb = h4_recv_skb(bdev->hdev, &bdev->rx_align,
					   &bdev->rx_pad, bdev->rx_skb,
					   p->data, p->len, mtkstp_recv_pkts,
					   ARRAY_SIZE(mtkstp_recv_pkts));
		if (IS_ERR(bdev->rx_skb)) {
			bt_dev_err(bdev->hdev, "HCI reassembly failed (%ld)",
				   PTR_ERR(bdev->rx_skb));
			bdev->rx_skb = NULL;
		}
		kfree_skb(p);
		break;
	case STP_T_WMT:
		spin_lock_irqsave(&bdev->lock, flags);
		if (!bdev->wmt_evt) {
			bdev->wmt_evt = p;
			p = NULL;
		}
		spin_unlock_irqrestore(&bdev->lock, flags);
		if (p) {
			bt_dev_warn(bdev->hdev, "unexpected WMT event %*ph",
				    min(p->len, 8u), p->data);
			kfree_skb(p);
		} else {
			complete(&bdev->wmt_done);
		}
		break;
	default:
		bt_dev_dbg(bdev->hdev, "STP type %u: %u bytes dropped", type,
			   p->len);
		kfree_skb(p);
	}
}

static void stp_frame_done(struct mtkstp_dev *bdev)
{
	struct sk_buff *p = bdev->rx_frame;
	u8 *h = bdev->rx_hdr;
	u8 type = (h[1] >> 4) & 7, seq = (h[0] >> 3) & 7, ack = h[0] & 7;
	unsigned long flags;

	bdev->rx_frame = NULL;

	if (type == STP_T_STP || type == STP_T_INFO) {
		/* text from the firmware (assert or core dump) */
		bt_dev_err(bdev->hdev, "CONSYS: %.*s", p->len, p->data);
		kfree_skb(p);
		return;
	}

	spin_lock_irqsave(&bdev->lock, flags);
	if (bdev->mode == STP_MODE_FULL) {
		u16 crc = bdev->rx_crc[0] | bdev->rx_crc[1] << 8;

		if (crc16(0, p->data, p->len) != crc) {
			/* no ack: the peer retransmits */
			spin_unlock_irqrestore(&bdev->lock, flags);
			bt_dev_warn(bdev->hdev, "STP CRC error, seq %u", seq);
			kfree_skb(p);
			return;
		}
		if (seq != bdev->expected) {
			/* a retransmission we already have, or a gap */
			stp_send_ack(bdev);
			spin_unlock_irqrestore(&bdev->lock, flags);
			kfree_skb(p);
			return;
		}
		stp_rx_ack(bdev, ack);
		bdev->txack = seq;
		bdev->expected = (seq + 1) & STP_SEQ_MASK;
		stp_send_ack(bdev);
	}
	spin_unlock_irqrestore(&bdev->lock, flags);

	stp_deliver(bdev, type, p);
}

static void stp_header_done(struct mtkstp_dev *bdev)
{
	u8 *h = bdev->rx_hdr;
	u8 type = (h[1] >> 4) & 7;
	unsigned int len = (h[1] & 0x0f) << 8 | h[2];
	bool full = READ_ONCE(bdev->mode) == STP_MODE_FULL;
	unsigned long flags;

	bdev->rx_state = RX_SYNC;
	stp_trace(bdev, "rx", h, len);

	if (len > STP_MAX_PAYLOAD) {
		bt_dev_warn(bdev->hdev, "STP header %*ph: bad length", 4, h);
		return;
	}

	/* firmware messages carry no checksum */
	if (full && type != STP_T_STP && type != STP_T_INFO &&
	    (u8)(h[0] + h[1] + h[2]) != h[3]) {
		bt_dev_warn(bdev->hdev, "STP header %*ph: bad checksum", 4, h);
		return;
	}

	if (!len) {
		if (full && type != STP_T_STP && type != STP_T_INFO) {
			spin_lock_irqsave(&bdev->lock, flags);
			stp_rx_ack(bdev, h[0] & 7);
			spin_unlock_irqrestore(&bdev->lock, flags);
		}
		return;
	}

	bdev->rx_frame = alloc_skb(len, GFP_KERNEL);
	if (!bdev->rx_frame)
		return;
	bdev->rx_len = len;
	bdev->rx_state = RX_DATA;
}

static size_t mtkstp_receive_buf(struct serdev_device *serdev,
				 const u8 *data, size_t count)
{
	struct mtkstp_dev *bdev = serdev_device_get_drvdata(serdev);
	size_t i = 0, n;

	while (i < count) {
		u8 b = data[i];

		switch (bdev->rx_state) {
		case RX_SYNC:
			i++;
			/* sync byte: 0b10ssseee (0x7f bytes are resync filler) */
			if ((b & 0xc0) != 0x80)
				break;
			bdev->rx_hdr[0] = b;
			bdev->rx_hdr_len = 1;
			bdev->rx_state = RX_HDR;
			break;
		case RX_HDR:
			i++;
			bdev->rx_hdr[bdev->rx_hdr_len++] = b;
			if (bdev->rx_hdr_len == STP_HDR_SIZE)
				stp_header_done(bdev);
			break;
		case RX_DATA:
			n = min_t(size_t, count - i,
				  bdev->rx_len - bdev->rx_frame->len);
			skb_put_data(bdev->rx_frame, data + i, n);
			i += n;
			if (bdev->rx_frame->len < bdev->rx_len)
				break;
			if (((bdev->rx_hdr[1] >> 4) & 7) >= STP_T_STP) {
				/* firmware messages have no CRC either */
				stp_frame_done(bdev);
				bdev->rx_state = RX_SYNC;
			} else {
				bdev->rx_crc_len = 0;
				bdev->rx_state = RX_CRC;
			}
			break;
		case RX_CRC:
			i++;
			bdev->rx_crc[bdev->rx_crc_len++] = b;
			if (bdev->rx_crc_len == STP_CRC_SIZE) {
				bdev->rx_state = RX_SYNC;
				stp_frame_done(bdev);
			}
			break;
		}
	}

	return count;
}

static const struct serdev_device_ops mtkstp_client_ops = {
	.receive_buf = mtkstp_receive_buf,
	.write_wakeup = mtkstp_write_wakeup,
};

/* --- WMT -------------------------------------------------------------------- */

/*
 * Send a WMT command and wait for its event. If @expect is given the event
 * must start with it. If @evt is given the event is returned there.
 */
static int wmt_cmd(struct mtkstp_dev *bdev, const char *what,
		   const u8 *cmd, unsigned int len,
		   const u8 *expect, unsigned int elen, struct sk_buff **evt)
{
	struct sk_buff *p, *e;
	unsigned long flags;
	int err;

	p = alloc_skb(len, GFP_KERNEL);
	if (!p)
		return -ENOMEM;
	skb_put_data(p, cmd, len);

	mutex_lock(&bdev->wmt_lock);
	spin_lock_irqsave(&bdev->lock, flags);
	kfree_skb(bdev->wmt_evt);
	bdev->wmt_evt = NULL;
	spin_unlock_irqrestore(&bdev->lock, flags);
	reinit_completion(&bdev->wmt_done);

	err = stp_send(bdev, STP_T_WMT, p);
	if (err) {
		kfree_skb(p);
		goto out;
	}

	if (!wait_for_completion_timeout(&bdev->wmt_done, WMT_TIMEOUT)) {
		bt_dev_err(bdev->hdev, "WMT %s: no answer", what);
		err = -ETIMEDOUT;
		goto out;
	}

	spin_lock_irqsave(&bdev->lock, flags);
	e = bdev->wmt_evt;
	bdev->wmt_evt = NULL;
	spin_unlock_irqrestore(&bdev->lock, flags);

	if (expect && (e->len < elen || memcmp(e->data, expect, elen))) {
		bt_dev_err(bdev->hdev, "WMT %s: answer %*ph, expected %*ph",
			   what, min(e->len, 16u), e->data, elen, expect);
		kfree_skb(e);
		err = -EIO;
		goto out;
	}

	bt_dev_dbg(bdev->hdev, "WMT %s: %*ph", what, min(e->len, 16u), e->data);
	if (evt)
		*evt = e;
	else
		kfree_skb(e);
out:
	mutex_unlock(&bdev->wmt_lock);
	return err;
}

#define WMT(bdev, what, cmd, evt) \
	wmt_cmd(bdev, what, cmd, sizeof(cmd), evt, sizeof(evt), NULL)

static const u8 wmt_reg_wr_evt[] = { 0x02, 0x08, 0x04, 0x00, 0x00, 0x00, 0x00, 0x01 };

/* Read a CONSYS-side register (wmt_core_reg_rw_raw) */
static int wmt_reg_read(struct mtkstp_dev *bdev, u32 addr, u32 *val)
{
	u8 cmd[] = { 0x01, 0x08, 0x10, 0x00, 0x02, 0x01, 0x00, 0x01,
		     0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff };
	static const u8 evt[] = { 0x02, 0x08, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x01 };
	struct sk_buff *e;
	int err;

	put_unaligned_le32(addr, cmd + 8);
	err = wmt_cmd(bdev, "register read", cmd, sizeof(cmd), evt,
		      sizeof(evt), &e);
	if (err)
		return err;
	if (e->len >= 16)
		*val = get_unaligned_le32(e->data + 12);
	else
		err = -EIO;
	kfree_skb(e);
	return err;
}

static int wmt_reg_write(struct mtkstp_dev *bdev, const char *what, u32 addr,
			 u32 val, u32 mask)
{
	u8 cmd[] = { 0x01, 0x08, 0x10, 0x00, 0x01, 0x01, 0x00, 0x01,
		     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

	put_unaligned_le32(addr, cmd + 8);
	put_unaligned_le32(val, cmd + 12);
	put_unaligned_le32(mask, cmd + 16);
	return wmt_cmd(bdev, what, cmd, sizeof(cmd), wmt_reg_wr_evt,
		       sizeof(wmt_reg_wr_evt), NULL);
}

static int patch_cmp(const void *a, const void *b)
{
	return ((const struct mtkstp_patch *)a)->seq -
	       ((const struct mtkstp_patch *)b)->seq;
}

/*
 * The ROM patches, in the order their headers give. Header (28 bytes):
 * build time[16], platform[4], hw version (le16), sw version (le16),
 * then byte 24 = patch count << 4 | download sequence and bytes 25-27 the
 * upper bytes of the patch address, which goes to register 0x020904c8
 * (the stock launcher, 6620_launcherA, reads them the same way).
 */
static int wmt_load_patches(struct mtkstp_dev *bdev)
{
	static const u8 wmt_patch_evt[] = { 0x02, 0x01, 0x01, 0x00, 0x00 };
	static const u8 wmt_rst_cmd[] = { 0x01, 0x07, 0x01, 0x00, 0x04 };
	static const u8 wmt_rst_evt[] = { 0x02, 0x07, 0x01, 0x00, 0x00 };
	struct device_node *np = bdev->dev->of_node;
	struct mtkstp_patch patch[4] = {};
	int n, i, err = 0;

	n = of_property_count_strings(np, "firmware-name");
	if (n <= 0 || n > ARRAY_SIZE(patch)) {
		bt_dev_err(bdev->hdev, "firmware-name: %d entries", n);
		return -EINVAL;
	}

	for (i = 0; i < n; i++) {
		const char *name;
		const u8 *d;

		of_property_read_string_index(np, "firmware-name", i, &name);
		err = request_firmware(&patch[i].fw, name, bdev->dev);
		if (err) {
			bt_dev_err(bdev->hdev, "%s: %d", name, err);
			goto out;
		}
		d = patch[i].fw->data;
		if (patch[i].fw->size <= WMT_PATCH_HDR_SIZE) {
			bt_dev_err(bdev->hdev, "%s: too short", name);
			err = -EINVAL;
			goto out;
		}
		patch[i].seq = d[24] & 0x0f;
		patch[i].addr[0] = 0;
		memcpy(patch[i].addr + 1, d + 25, 3);
		bt_dev_info(bdev->hdev, "%s: built %.14s, platform %.4s, hw %02x%02x, seq %u",
			    name, d, d + 16, d[20], d[21], patch[i].seq);
	}
	sort(patch, n, sizeof(patch[0]), patch_cmp, NULL);

	for (i = 0; i < n; i++) {
		const u8 *body = patch[i].fw->data + WMT_PATCH_HDR_SIZE;
		size_t left = patch[i].fw->size - WMT_PATCH_HDR_SIZE, off = 0;
		u32 addr = get_unaligned_le32(patch[i].addr);
		u8 *cmd;

		err = wmt_reg_write(bdev, "patch address", 0x02090240, 0,
				    0xffffffff);
		if (!err)
			err = wmt_reg_write(bdev, "patch part address",
					    0x020904c8, addr, 0xffffffff);
		if (err)
			goto out;

		cmd = kmalloc(5 + WMT_PATCH_FRAG_SIZE, GFP_KERNEL);
		if (!cmd) {
			err = -ENOMEM;
			goto out;
		}
		while (left) {
			size_t frag = min_t(size_t, left, WMT_PATCH_FRAG_SIZE);

			cmd[0] = 0x01;
			cmd[1] = 0x01;
			put_unaligned_le16(frag + 1, cmd + 2);
			if (frag == left)
				cmd[4] = 3;		/* last */
			else
				cmd[4] = off ? 2 : 1;	/* middle : first */
			memcpy(cmd + 5, body + off, frag);
			err = wmt_cmd(bdev, "patch", cmd, 5 + frag,
				      wmt_patch_evt, sizeof(wmt_patch_evt),
				      NULL);
			if (err)
				break;
			off += frag;
			left -= frag;
		}
		kfree(cmd);
		if (err)
			goto out;

		err = WMT(bdev, "reset", wmt_rst_cmd, wmt_rst_evt);
		if (err)
			goto out;
		bt_dev_info(bdev->hdev, "patch %u loaded at %08x", patch[i].seq,
			    addr);
	}
out:
	for (i = 0; i < n; i++)
		release_firmware(patch[i].fw);
	return err;
}

/* mtk_wcn_soc_sw_init() for BTIF */
static int wmt_init(struct mtkstp_dev *bdev)
{
	static const u8 query_stp_cmd[] = { 0x01, 0x04, 0x01, 0x00, 0x04 };
	static const u8 query_stp_evt[] = { 0x02, 0x04, 0x06, 0x00, 0x00, 0x04 };
	static const u8 set_stp_cmd[] = { 0x01, 0x04, 0x05, 0x00, 0x03,
					  0xdf, 0x0e, 0x68, 0x01 };
	static const u8 set_stp_evt[] = { 0x02, 0x04, 0x02, 0x00, 0x00, 0x03 };
	static const u8 full_stp_evt[] = { 0x02, 0x04, 0x06, 0x00, 0x00, 0x04,
					   0xdf, 0x0e, 0x68, 0x01 };
	static const u8 calib_cmd[] = { 0x01, 0x14, 0x01, 0x00, 0x01 };
	/* the answer carries the calibration data: only its opcode matters */
	static const u8 calib_evt[] = { 0x02, 0x14 };
	/* WMT_SOC.cfg: coex_wmt_ant_mode=1 */
	static const u8 coex_cmd[] = { 0x01, 0x10, 0x02, 0x00, 0x01, 0x01 };
	static const u8 coex_evt[] = { 0x02, 0x10, 0x01, 0x00, 0x00 };
	/* FM over the common interface (WMT_FM_COMM) */
	static const u8 strap_cmd[] = { 0x01, 0x05, 0x02, 0x00, 0x02, 0x02 };
	static const u8 strap_evt[] = { 0x02, 0x05, 0x02, 0x00, 0x00, 0x02 };
	u32 chip = 0, hwver = 0, fwver = 0;
	int err;

	err = WMT(bdev, "query STP", query_stp_cmd, query_stp_evt);
	if (err)
		return err;
	err = WMT(bdev, "set STP", set_stp_cmd, set_stp_evt);
	if (err)
		return err;

	stp_reset(bdev, STP_MODE_FULL);
	/* the vendor waits 10 ms: the chip needs at least 2 ms to switch */
	usleep_range(10000, 12000);

	err = WMT(bdev, "query STP (full)", query_stp_cmd, full_stp_evt);
	if (err)
		return err;

	wmt_reg_read(bdev, 0x80000008, &chip);
	wmt_reg_read(bdev, 0x80000000, &hwver);
	wmt_reg_read(bdev, 0x80000004, &fwver);
	bt_dev_info(bdev->hdev, "CONSYS chip %04x, hw %04x, fw %04x",
		    chip, hwver, fwver);

	/* power on the data memory (CFG_WMT_POWER_ON_DLM) */
	err = wmt_reg_write(bdev, "DLM power 1", 0x80100060, 0x00000000, 0x00000f00);
	if (!err)
		err = wmt_reg_write(bdev, "DLM power 2", 0x80100060, 0x00000000, 0x000000f0);
	if (!err)
		err = wmt_reg_write(bdev, "DLM power 3", 0x80100060, 0x00000000, 0x00000008);
	if (err)
		bt_dev_warn(bdev->hdev, "DLM power-on failed, going on");

	err = wmt_load_patches(bdev);
	if (err)
		return err;

	/* RF calibration, with both power amplifier LDOs on */
	err = regulator_enable(bdev->vcn33_bt);
	if (err)
		return err;
	err = regulator_enable(bdev->vcn33_wifi);
	if (err) {
		regulator_disable(bdev->vcn33_bt);
		return err;
	}
	err = WMT(bdev, "RF calibration", calib_cmd, calib_evt);
	regulator_disable(bdev->vcn33_wifi);
	regulator_disable(bdev->vcn33_bt);
	if (err)
		return err;

	err = WMT(bdev, "coex", coex_cmd, coex_evt);
	if (!err)
		err = WMT(bdev, "FM strap", strap_cmd, strap_evt);
	return err;
}

/* --- CONSYS power ----------------------------------------------------------- */

static void consys_emi_setup(struct mtkstp_dev *bdev)
{
	void __iomem *ctrl;

	regmap_update_bits(bdev->infracfg, INFRA_CONSYS_EMI_REMAP,
			   CONSYS_EMI_REMAP_MASK,
			   (bdev->emi.start >> 20) | CONSYS_EMI_REMAP_EN);

	ctrl = ioremap(bdev->emi.start + CONSYS_EMI_CTRL_OFFSET,
		       CONSYS_EMI_CTRL_SIZE);
	if (ctrl) {
		memset_io(ctrl, 0, CONSYS_EMI_CTRL_SIZE);
		iounmap(ctrl);
	}
}

/* mtk_wcn_consys_hw_reg_ctrl(1, co-clock off) */
static int consys_power_on(struct mtkstp_dev *bdev)
{
	struct device *dev = bdev->dev;
	int err;

	err = regulator_enable(bdev->vcn18);
	if (err)
		return err;
	udelay(150);
	err = regulator_enable(bdev->vcn28);
	if (err)
		goto err_vcn18;

	err = reset_control_assert(bdev->mcu_rst);
	if (err)
		goto err_vcn28;

	err = pm_runtime_resume_and_get(dev);
	if (err)
		goto err_vcn28;
	udelay(10);

	err = clk_prepare_enable(bdev->mcu_clk);
	if (err)
		goto err_pm;

	consys_emi_setup(bdev);

	/* the vendor polls the chip ID for up to 200 ms here */
	msleep(40);

	err = reset_control_deassert(bdev->mcu_rst);
	if (err)
		goto err_clk;
	usleep_range(5000, 6000);

	return 0;

err_clk:
	clk_disable_unprepare(bdev->mcu_clk);
err_pm:
	pm_runtime_put_sync(dev);
err_vcn28:
	regulator_disable(bdev->vcn28);
err_vcn18:
	regulator_disable(bdev->vcn18);
	return err;
}

static void consys_power_off(struct mtkstp_dev *bdev)
{
	reset_control_assert(bdev->mcu_rst);
	clk_disable_unprepare(bdev->mcu_clk);
	pm_runtime_put_sync(bdev->dev);
	regulator_disable(bdev->vcn28);
	regulator_disable(bdev->vcn18);
}

/* --- HCI -------------------------------------------------------------------- */

static void mtkstp_link_down(struct mtkstp_dev *bdev)
{
	stp_reset(bdev, STP_MODE_OFF);
	serdev_device_close(bdev->serdev);
	cancel_work_sync(&bdev->tx_work);
	skb_queue_purge(&bdev->rawq);
	kfree_skb(bdev->rx_frame);
	bdev->rx_frame = NULL;
	kfree_skb(bdev->rx_skb);
	bdev->rx_skb = NULL;
}

/* Power CONSYS up and bring WMT up for a first user. */
static int consys_get(struct mtkstp_dev *bdev)
{
	int err = 0;

	mutex_lock(&bdev->users_lock);
	if (bdev->users) {
		bdev->users++;
		goto out;
	}

	err = consys_power_on(bdev);
	if (err) {
		dev_err(bdev->dev, "CONSYS power-on failed (%d)\n", err);
		goto out;
	}

	err = serdev_device_open(bdev->serdev);
	if (err)
		goto err_power;
	serdev_device_set_flow_control(bdev->serdev, false);

	stp_reset(bdev, STP_MODE_MAND);

	err = wmt_init(bdev);
	if (err) {
		dev_err(bdev->dev, "WMT init failed (%d)\n", err);
		goto err_link;
	}

	bdev->users = 1;
	goto out;

err_link:
	mtkstp_link_down(bdev);
err_power:
	consys_power_off(bdev);
out:
	mutex_unlock(&bdev->users_lock);
	return err;
}

static void consys_put(struct mtkstp_dev *bdev)
{
	mutex_lock(&bdev->users_lock);
	if (!WARN_ON(!bdev->users) && !--bdev->users) {
		mtkstp_link_down(bdev);
		consys_power_off(bdev);
	}
	mutex_unlock(&bdev->users_lock);
}

static const u8 wmt_func_evt[] = { 0x02, 0x06, 0x01, 0x00, 0x00 };

static int mtkstp_open(struct hci_dev *hdev)
{
	static const u8 bt_on_cmd[] = { 0x01, 0x06, 0x02, 0x00, 0x00, 0x01 };
	struct mtkstp_dev *bdev = hci_get_drvdata(hdev);
	int err;

	err = consys_get(bdev);
	if (err)
		return err;

	err = regulator_enable(bdev->vcn33_bt);
	if (err)
		goto err_put;
	err = WMT(bdev, "Bluetooth on", bt_on_cmd, wmt_func_evt);
	if (err)
		goto err_pa;

	return 0;

err_pa:
	regulator_disable(bdev->vcn33_bt);
err_put:
	consys_put(bdev);
	return err;
}

static int mtkstp_close(struct hci_dev *hdev)
{
	static const u8 bt_off_cmd[] = { 0x01, 0x06, 0x02, 0x00, 0x00, 0x00 };
	struct mtkstp_dev *bdev = hci_get_drvdata(hdev);

	WMT(bdev, "Bluetooth off", bt_off_cmd, wmt_func_evt);
	regulator_disable(bdev->vcn33_bt);
	consys_put(bdev);

	return 0;
}

/* --- WiFi ------------------------------------------------------------------- */

/*
 * The WiFi function has a bus of its own (the AHB slave at 0x180f0000);
 * all it needs from here is CONSYS up, WMT initialised and its power
 * amplifier supply: its driver loads its own firmware.
 */
static DEFINE_MUTEX(consys_instance_lock);
static struct mtkstp_dev *consys_instance;
static bool consys_wifi_on;

int mtk_consys_wifi_power(bool on)
{
	struct mtkstp_dev *bdev;
	int err = 0;

	mutex_lock(&consys_instance_lock);
	bdev = consys_instance;
	if (!bdev) {
		err = -EPROBE_DEFER;
		goto out;
	}
	if (on == consys_wifi_on)
		goto out;

	if (on) {
		err = consys_get(bdev);
		if (err)
			goto out;
		err = regulator_enable(bdev->vcn33_wifi);
		if (err) {
			consys_put(bdev);
			goto out;
		}
	} else {
		regulator_disable(bdev->vcn33_wifi);
		consys_put(bdev);
	}
	consys_wifi_on = on;
out:
	mutex_unlock(&consys_instance_lock);
	return err;
}
EXPORT_SYMBOL_GPL(mtk_consys_wifi_power);

phys_addr_t mtk_consys_emi_base(void)
{
	phys_addr_t base = 0;

	mutex_lock(&consys_instance_lock);
	if (consys_instance)
		base = consys_instance->emi.start;
	mutex_unlock(&consys_instance_lock);

	return base;
}
EXPORT_SYMBOL_GPL(mtk_consys_emi_base);

static int mtkstp_flush(struct hci_dev *hdev)
{
	struct mtkstp_dev *bdev = hci_get_drvdata(hdev);
	unsigned long flags;

	spin_lock_irqsave(&bdev->lock, flags);
	skb_queue_purge(&bdev->pendq);
	spin_unlock_irqrestore(&bdev->lock, flags);

	return 0;
}

static int mtkstp_send_frame(struct hci_dev *hdev, struct sk_buff *skb)
{
	struct mtkstp_dev *bdev = hci_get_drvdata(hdev);

	memcpy(skb_push(skb, 1), &hci_skb_pkt_type(skb), 1);

	switch (hci_skb_pkt_type(skb)) {
	case HCI_COMMAND_PKT:
		hdev->stat.cmd_tx++;
		break;
	case HCI_ACLDATA_PKT:
		hdev->stat.acl_tx++;
		break;
	case HCI_SCODATA_PKT:
		hdev->stat.sco_tx++;
		break;
	}
	hdev->stat.byte_tx += skb->len;

	return stp_send(bdev, STP_T_BT, skb);
}

static int mtkstp_set_bdaddr(struct hci_dev *hdev, const bdaddr_t *bdaddr)
{
	struct sk_buff *skb;

	skb = __hci_cmd_sync(hdev, 0xfc1a, sizeof(*bdaddr), bdaddr,
			     HCI_INIT_TIMEOUT);
	if (IS_ERR(skb))
		return PTR_ERR(skb);
	kfree_skb(skb);

	return 0;
}

/*
 * The ROM's address is the same on every unit. The unit's own one is in the
 * vendor NVRAM on the user data partition, which only userspace reaches: it
 * hands it over here, and every power-on programs it.
 */
static char *bdaddr;
module_param(bdaddr, charp, 0644);
MODULE_PARM_DESC(bdaddr, "Public address (aa:bb:cc:dd:ee:ff), set at every power-on");

static int mtkstp_setup(struct hci_dev *hdev)
{
	char *str = READ_ONCE(bdaddr);
	u8 mac[ETH_ALEN];
	bdaddr_t ba;
	int err;

	if (!str || !*str)
		return 0;
	if (!mac_pton(str, mac)) {
		bt_dev_warn(hdev, "ignoring bad bdaddr=%s", str);
		return 0;
	}
	baswap(&ba, (bdaddr_t *)mac);	/* written MSB first, sent LSB first */

	err = mtkstp_set_bdaddr(hdev, &ba);
	if (err)
		bt_dev_err(hdev, "setting address %pMR failed (%d)", &ba, err);
	/* Not fatal: the controller still works on its ROM address. */
	return 0;
}

/* --- probe ------------------------------------------------------------------ */

static int mtkstp_probe(struct serdev_device *serdev)
{
	struct device *dev = &serdev->dev;
	struct mtkstp_dev *bdev;
	struct hci_dev *hdev;
	int err;

	bdev = devm_kzalloc(dev, sizeof(*bdev), GFP_KERNEL);
	if (!bdev)
		return -ENOMEM;

	bdev->serdev = serdev;
	bdev->dev = dev;
	spin_lock_init(&bdev->lock);
	skb_queue_head_init(&bdev->rawq);
	skb_queue_head_init(&bdev->pendq);
	INIT_WORK(&bdev->tx_work, mtkstp_tx_work);
	timer_setup(&bdev->retx_timer, stp_retx_timeout, 0);
	mutex_init(&bdev->users_lock);
	mutex_init(&bdev->wmt_lock);
	init_completion(&bdev->wmt_done);

	bdev->mcu_clk = devm_clk_get(dev, "mcu");
	if (IS_ERR(bdev->mcu_clk))
		return dev_err_probe(dev, PTR_ERR(bdev->mcu_clk), "mcu clock\n");

	bdev->mcu_rst = devm_reset_control_get_exclusive(dev, "mcu");
	if (IS_ERR(bdev->mcu_rst))
		return dev_err_probe(dev, PTR_ERR(bdev->mcu_rst), "mcu reset\n");

	bdev->vcn18 = devm_regulator_get(dev, "vcn18");
	if (IS_ERR(bdev->vcn18))
		return PTR_ERR(bdev->vcn18);
	bdev->vcn28 = devm_regulator_get(dev, "vcn28");
	if (IS_ERR(bdev->vcn28))
		return PTR_ERR(bdev->vcn28);
	bdev->vcn33_bt = devm_regulator_get(dev, "vcn33-bt");
	if (IS_ERR(bdev->vcn33_bt))
		return PTR_ERR(bdev->vcn33_bt);
	bdev->vcn33_wifi = devm_regulator_get(dev, "vcn33-wifi");
	if (IS_ERR(bdev->vcn33_wifi))
		return PTR_ERR(bdev->vcn33_wifi);

	bdev->infracfg = syscon_regmap_lookup_by_phandle(dev->of_node,
							 "mediatek,infracfg");
	if (IS_ERR(bdev->infracfg))
		return dev_err_probe(dev, PTR_ERR(bdev->infracfg), "infracfg\n");

	err = of_reserved_mem_region_to_resource(dev->of_node, 0, &bdev->emi);
	if (err)
		return dev_err_probe(dev, err, "memory-region\n");
	if (bdev->emi.start & (SZ_1M - 1) || resource_size(&bdev->emi) < SZ_1M)
		return dev_err_probe(dev, -EINVAL, "memory-region %pR: needs 1 MiB, 1 MiB aligned\n",
				     &bdev->emi);

	serdev_device_set_drvdata(serdev, bdev);
	serdev_device_set_client_ops(serdev, &mtkstp_client_ops);

	err = devm_pm_runtime_enable(dev);
	if (err)
		return err;

	hdev = hci_alloc_dev();
	if (!hdev)
		return -ENOMEM;

	bdev->hdev = hdev;
	hdev->bus = HCI_UART;
	hci_set_drvdata(hdev, bdev);
	SET_HCIDEV_DEV(hdev, dev);

	hdev->open = mtkstp_open;
	hdev->close = mtkstp_close;
	hdev->flush = mtkstp_flush;
	hdev->send = mtkstp_send_frame;
	hdev->set_bdaddr = mtkstp_set_bdaddr;
	hdev->setup = mtkstp_setup;

	/*
	 * Only with an address to take: without one the controller would
	 * stay unconfigured. The patched ROM has a default address of its own.
	 */
	if (of_property_present(serdev->dev.of_node, "local-bd-address"))
		hci_set_quirk(hdev, HCI_QUIRK_USE_BDADDR_PROPERTY);
	hci_set_quirk(hdev, HCI_QUIRK_NON_PERSISTENT_SETUP);

	err = hci_register_dev(hdev);
	if (err < 0) {
		dev_err(dev, "can't register HCI device\n");
		hci_free_dev(hdev);
		return err;
	}

	mutex_lock(&consys_instance_lock);
	consys_instance = bdev;
	mutex_unlock(&consys_instance_lock);

	dev_info(dev, "CONSYS window at %pR\n", &bdev->emi);
	return 0;
}

static void mtkstp_remove(struct serdev_device *serdev)
{
	struct mtkstp_dev *bdev = serdev_device_get_drvdata(serdev);

	mutex_lock(&consys_instance_lock);
	if (consys_wifi_on) {
		regulator_disable(bdev->vcn33_wifi);
		consys_put(bdev);
		consys_wifi_on = false;
	}
	consys_instance = NULL;
	mutex_unlock(&consys_instance_lock);

	hci_unregister_dev(bdev->hdev);
	hci_free_dev(bdev->hdev);
}

/*
 * CONSYS has to stay powered while it is in use: losing its power domain
 * in suspend crashes its MCU, which then needs a full WMT restart. Put the
 * device on the wakeup path, which keeps an active-wakeup domain on.
 */
static int mtkstp_suspend(struct device *dev)
{
	struct mtkstp_dev *bdev = dev_get_drvdata(dev);

	mutex_lock(&bdev->users_lock);
	if (bdev->users)
		device_set_wakeup_path(dev);
	mutex_unlock(&bdev->users_lock);
	return 0;
}

static DEFINE_SIMPLE_DEV_PM_OPS(mtkstp_pm_ops, mtkstp_suspend, NULL);

static const struct of_device_id mtkstp_of_match[] = {
	{ .compatible = "mediatek,mt8590-bluetooth" },
	{ }
};
MODULE_DEVICE_TABLE(of, mtkstp_of_match);

static struct serdev_device_driver mtkstp_driver = {
	.probe = mtkstp_probe,
	.remove = mtkstp_remove,
	.driver = {
		.name = "btmtkstp",
		.of_match_table = mtkstp_of_match,
		.pm = pm_sleep_ptr(&mtkstp_pm_ops),
	},
};
module_serdev_device_driver(mtkstp_driver);

MODULE_DESCRIPTION("Bluetooth on the MediaTek MT8590 CONSYS (STP over BTIF)");
MODULE_LICENSE("GPL");
MODULE_FIRMWARE("ROMv2_lm_patch_1_0_hdr.bin");
MODULE_FIRMWARE("ROMv2_lm_patch_1_1_hdr.bin");
