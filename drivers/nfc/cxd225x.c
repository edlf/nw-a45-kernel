// SPDX-License-Identifier: GPL-2.0-only
/*
 * Sony CXD225x NFC controller on I2C (Sony NW-A45)
 *
 * The controller speaks plain NCI 1.0 over I2C: a packet is read as its
 * 3-byte header, then the payload the header announces; the interrupt
 * line is low while a packet waits. It is powered by two supplies (2.9 V
 * and 1.8 V), held in reset by XRST and kept out of its low-power mode by
 * PON. Sony's driver for it, cxd224x-i2c, only passed the bytes and the
 * pin controls through to Android's NFC stack; here the kernel's NCI core
 * drives it, and the controller is powered only while the device is open.
 */

#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/regulator/consumer.h>
#include <linux/skbuff.h>
#include <net/nfc/nci_core.h>

#define CXD225X_PROTOCOLS (NFC_PROTO_JEWEL_MASK | NFC_PROTO_MIFARE_MASK | \
			   NFC_PROTO_FELICA_MASK | NFC_PROTO_ISO14443_MASK | \
			   NFC_PROTO_ISO14443_B_MASK | NFC_PROTO_ISO15693_MASK | \
			   NFC_PROTO_NFC_DEP_MASK)

/* a packet's first byte when the controller has nothing to send */
#define CXD225X_NO_DATA		0xff

/* Sony's delays: 10 ms between each supply and the reset release */
#define CXD225X_STEP_US		10100

struct cxd225x {
	struct i2c_client *client;
	struct nci_dev *ndev;
	struct regulator_bulk_data supplies[2];
	struct gpio_desc *reset;	/* XRST, active low */
	struct gpio_desc *wake;		/* PON: high = normal power mode */
	struct mutex lock;		/* powered, and the bus */
	bool powered;
};

static void cxd225x_step(void)
{
	usleep_range(CXD225X_STEP_US, CXD225X_STEP_US + 100);
}

/*
 * One packet, or 0 when there is none. The interrupt line follows the
 * controller's queue, so the caller reads until this returns 0 or fails.
 */
static int cxd225x_read(struct cxd225x *cxd, struct sk_buff **skb)
{
	struct i2c_client *client = cxd->client;
	u8 hdr[NCI_CTRL_HDR_SIZE];
	int r;

	r = i2c_master_recv(client, hdr, sizeof(hdr));
	if (r != sizeof(hdr))
		return r < 0 ? r : -EIO;
	if (hdr[0] == CXD225X_NO_DATA)
		return 0;

	*skb = nci_skb_alloc(cxd->ndev, sizeof(hdr) + hdr[2], GFP_KERNEL);
	if (!*skb)
		return -ENOMEM;
	skb_put_data(*skb, hdr, sizeof(hdr));
	if (hdr[2]) {
		r = i2c_master_recv(client, skb_put(*skb, hdr[2]), hdr[2]);
		if (r != hdr[2]) {
			kfree_skb(*skb);
			return r < 0 ? r : -EIO;
		}
	}
	return 1;
}

static irqreturn_t cxd225x_irq(int irq, void *data)
{
	struct cxd225x *cxd = data;
	struct sk_buff *skb;
	int r;

	mutex_lock(&cxd->lock);
	if (!cxd->powered) {
		mutex_unlock(&cxd->lock);
		return IRQ_HANDLED;
	}
	r = cxd225x_read(cxd, &skb);
	mutex_unlock(&cxd->lock);

	if (r < 0)
		dev_err_ratelimited(&cxd->client->dev, "read failed: %d\n", r);
	else if (r)
		nci_recv_frame(cxd->ndev, skb);
	return IRQ_HANDLED;
}

static void cxd225x_power_off(struct cxd225x *cxd)
{
	gpiod_set_value_cansleep(cxd->wake, 0);
	gpiod_set_value_cansleep(cxd->reset, 1);
	cxd225x_step();
	/* 1.8 V, then 2.9 V: the reverse of the power-up */
	regulator_disable(cxd->supplies[1].consumer);
	cxd225x_step();
	regulator_disable(cxd->supplies[0].consumer);
}

static int cxd225x_open(struct nci_dev *ndev)
{
	struct cxd225x *cxd = nci_get_drvdata(ndev);
	struct sk_buff *skb;
	int r, tries;

	r = regulator_enable(cxd->supplies[0].consumer);	/* 2.9 V */
	if (r)
		return r;
	cxd225x_step();
	r = regulator_enable(cxd->supplies[1].consumer);	/* 1.8 V */
	if (r) {
		regulator_disable(cxd->supplies[0].consumer);
		return r;
	}
	cxd225x_step();
	gpiod_set_value_cansleep(cxd->wake, 1);
	gpiod_set_value_cansleep(cxd->reset, 0);

	/*
	 * Out of reset the controller announces itself with an NCI 1.0
	 * CORE_RESET_NTF the core has no use for (it reads that notification
	 * as NCI 2.0's): take it here, before the interrupt is on.
	 */
	for (tries = 0; tries < 10; tries++) {
		cxd225x_step();
		r = cxd225x_read(cxd, &skb);
		if (r > 0) {
			kfree_skb(skb);
			break;
		}
	}

	mutex_lock(&cxd->lock);
	cxd->powered = true;
	mutex_unlock(&cxd->lock);
	enable_irq(cxd->client->irq);
	return 0;
}

static int cxd225x_close(struct nci_dev *ndev)
{
	struct cxd225x *cxd = nci_get_drvdata(ndev);

	disable_irq(cxd->client->irq);
	mutex_lock(&cxd->lock);
	cxd->powered = false;
	mutex_unlock(&cxd->lock);
	cxd225x_power_off(cxd);
	return 0;
}

static int cxd225x_send(struct nci_dev *ndev, struct sk_buff *skb)
{
	struct cxd225x *cxd = nci_get_drvdata(ndev);
	int r;

	mutex_lock(&cxd->lock);
	r = cxd->powered ? i2c_master_send(cxd->client, skb->data, skb->len) :
			   -ENODEV;
	mutex_unlock(&cxd->lock);
	if (r >= 0)
		r = r == skb->len ? 0 : -EIO;
	kfree_skb(skb);
	return r;
}

static const struct nci_ops cxd225x_ops = {
	.open = cxd225x_open,
	.close = cxd225x_close,
	.send = cxd225x_send,
};

static int cxd225x_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct cxd225x *cxd;
	int r;

	cxd = devm_kzalloc(dev, sizeof(*cxd), GFP_KERNEL);
	if (!cxd)
		return -ENOMEM;
	cxd->client = client;
	mutex_init(&cxd->lock);

	cxd->supplies[0].supply = "vbat";
	cxd->supplies[1].supply = "vdd";
	r = devm_regulator_bulk_get(dev, ARRAY_SIZE(cxd->supplies),
				    cxd->supplies);
	if (r)
		return dev_err_probe(dev, r, "failed to get supplies\n");

	/* in reset and in low-power mode until opened */
	cxd->reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(cxd->reset))
		return dev_err_probe(dev, PTR_ERR(cxd->reset),
				     "failed to get reset GPIO\n");
	cxd->wake = devm_gpiod_get(dev, "wake", GPIOD_OUT_LOW);
	if (IS_ERR(cxd->wake))
		return dev_err_probe(dev, PTR_ERR(cxd->wake),
				     "failed to get wake GPIO\n");

	cxd->ndev = nci_allocate_device(&cxd225x_ops, CXD225X_PROTOCOLS, 0, 0);
	if (!cxd->ndev)
		return -ENOMEM;
	nci_set_parent_dev(cxd->ndev, dev);
	nci_set_drvdata(cxd->ndev, cxd);
	i2c_set_clientdata(client, cxd);

	r = devm_request_threaded_irq(dev, client->irq, NULL, cxd225x_irq,
				      IRQF_ONESHOT | IRQF_NO_AUTOEN,
				      "cxd225x", cxd);
	if (r)
		goto err_free;

	r = nci_register_device(cxd->ndev);
	if (r)
		goto err_free;
	return 0;

err_free:
	nci_free_device(cxd->ndev);
	return r;
}

static void cxd225x_remove(struct i2c_client *client)
{
	struct cxd225x *cxd = i2c_get_clientdata(client);

	nci_unregister_device(cxd->ndev);	/* closes it if open */
	nci_free_device(cxd->ndev);
}

static const struct of_device_id cxd225x_of_match[] = {
	{ .compatible = "sony,cxd225x" },
	{ }
};
MODULE_DEVICE_TABLE(of, cxd225x_of_match);

static const struct i2c_device_id cxd225x_id[] = {
	{ "cxd225x" },
	{ }
};
MODULE_DEVICE_TABLE(i2c, cxd225x_id);

static struct i2c_driver cxd225x_driver = {
	.driver = {
		.name = "cxd225x",
		.of_match_table = cxd225x_of_match,
	},
	.probe = cxd225x_probe,
	.remove = cxd225x_remove,
	.id_table = cxd225x_id,
};
module_i2c_driver(cxd225x_driver);

MODULE_DESCRIPTION("Sony CXD225x NFC controller on I2C");
MODULE_LICENSE("GPL");
