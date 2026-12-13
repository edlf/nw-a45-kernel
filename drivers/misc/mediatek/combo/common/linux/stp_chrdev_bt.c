/*
* Copyright (C) 2011-2017 MediaTek Inc.
*
* This program is free software: you can redistribute it and/or modify it under the terms of the
* GNU General Public License version 2 as published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
* without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
* See the GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License along with this program.
* If not, see <http://www.gnu.org/licenses/>.
*/
#include <linux/init.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/sched.h>
#include <asm/current.h>
#include <asm/uaccess.h>
#include <linux/fcntl.h>
#include <linux/poll.h>
#include <linux/time.h>
#include <linux/delay.h>
#include <linux/device.h>
#include "osal_typedef.h"
#include "stp_exp.h"
#include "wmt_exp.h"


MODULE_LICENSE("Dual BSD/GPL");

#define BT_DRIVER_NAME "mtk_stp_BT_chrdev"

//for mt6630, chage major number from 192 to 193
#define BT_DEV_MAJOR 193	/* never used number */

#define PFX                         "[MTK-BT] "
#define BT_LOG_DBG                  3
#define BT_LOG_INFO                 2
#define BT_LOG_WARN                 1
#define BT_LOG_ERR                  0

#define COMBO_IOC_BT_HWVER           6

#define COMBO_IOC_MAGIC        0xb0
#define COMBO_IOCTL_FW_ASSERT  _IOWR(COMBO_IOC_MAGIC, 0, void*)
#define COMBO_IOCTL_BT_IC_HW_VER  _IOWR(COMBO_IOC_MAGIC, 1, int)
#define COMBO_IOCTL_BT_IC_FW_VER  _IOWR(COMBO_IOC_MAGIC, 2, int)

static UINT32 gDbgLevel = BT_LOG_INFO;

#define BT_DBG_FUNC(fmt, arg...)	\
do { if (gDbgLevel >= BT_LOG_DBG)	\
		pr_warn(PFX "%s: "  fmt, __func__ , ##arg);	\
} while (0)
#define BT_INFO_FUNC(fmt, arg...)	\
do { if (gDbgLevel >= BT_LOG_INFO)	\
		pr_warn(PFX "%s: "  fmt, __func__ , ##arg);	\
} while (0)
#define BT_WARN_FUNC(fmt, arg...)	\
do { if (gDbgLevel >= BT_LOG_WARN)	\
		pr_err(PFX "%s: "  fmt, __func__ , ##arg);	\
} while (0)
#define BT_ERR_FUNC(fmt, arg...)	\
do { if (gDbgLevel >= BT_LOG_ERR)	\
		pr_err(PFX "%s: "   fmt, __func__ , ##arg);	\
} while (0)
#define BT_TRC_FUNC(f)	\
do { if (gDbgLevel >= BT_LOG_DBG)	\
		pr_info(PFX "<%s> <%d>\n", __func__, __LINE__);	\
} while (0)

#define VERSION "1.0"
#define BT_NVRAM_CUSTOM_NAME "/data/BT_Addr"

static INT32 BT_devs = 1;		/* device count */
static INT32 BT_major = BT_DEV_MAJOR;	/* dynamic allocation */
module_param(BT_major, uint, 0);
static struct cdev BT_cdev;

#define BT_BUFFER_SIZE 2048
static UINT8 i_buf[BT_BUFFER_SIZE];	/* input buffer of read() */
static UINT8 o_buf[BT_BUFFER_SIZE];	/* output buffer of write() */

static struct semaphore wr_mtx, rd_mtx;
static wait_queue_head_t inq;	/* read queues */
static DECLARE_WAIT_QUEUE_HEAD(BT_wq);
static INT32 flag = 0;
static volatile INT32 retflag = 0;
#if 0
static unsigned char g_bt_bd_addr[10]={0x01,0x1a,0xfc,0x06,0x00,0x55,0x66,0x77,0x88,0x00};
#endif
static UINT8 g_nvram_btdata[8];

#ifdef MTK_BT_SUPPORT_FWLOG
#include <linux/skbuff.h>
#define FWLOG_QUEUE_COUNT 200
#define BT_DRIVER_FWLOG_NAME "mtk_stp_BT_chrdev_fwlog"
static INT32 fwlog_init_flag = 0;
static struct sk_buff_head fwlog_queue;
static spinlock_t           fwlog_lock;
static wait_queue_head_t    fw_log_inq;
static INT32                BT_majorfwlog = BT_DEV_MAJOR + 1;	/* dynamic allocation */
static struct class        *stpbtfwlog_class = NULL;
static struct cdev         BT_cdevfwlog;
static INT32                BT_devsfwlog = 1;   /* device count */
static INT32                fwlog_capture_flag = 0;
static INT32                copy_length = 0;
static INT32                remain_length = 0;
static INT32                fwlog_read_flag = 0;
static UINT8                fw_buf[BT_BUFFER_SIZE];
#endif

static INT32 nvram_read(PINT8 filename, PINT8 buf, ssize_t len, INT32 offset)
{
	struct file *fd;
	/* ssize_t ret; */
	INT32 retLen = -1;

	mm_segment_t old_fs = get_fs();
	set_fs(KERNEL_DS);

	fd = filp_open(filename, O_WRONLY | O_CREAT, 0644);

	if (IS_ERR(fd)) {
		BT_ERR_FUNC("failed to open!!\n");
		return -1;
	}
	do {
		if ((fd->f_op == NULL) || (fd->f_op->read == NULL)) {
			BT_ERR_FUNC("file can not be read!!\n");
			break;
		}

		if (fd->f_pos != offset) {
			if (fd->f_op->llseek) {
				if (fd->f_op->llseek(fd, offset, 0) != offset) {
					BT_ERR_FUNC("[nvram_read] : failed to seek!!\n");
					break;
				}
			} else {
				fd->f_pos = offset;
			}
		}

		retLen = fd->f_op->read(fd, buf, len, &fd->f_pos);

	} while (false);

	filp_close(fd, NULL);

	set_fs(old_fs);

	return retLen;
}


INT32 platform_load_nvram_data(PINT8 filename, PINT8 buf, INT32 len)
{
	/* int ret; */
	BT_INFO_FUNC("platform_load_nvram_data ++ BDADDR\n");

	return nvram_read(filename, buf, len, 0);
}

static VOID bt_cdev_rst_cb(ENUM_WMTDRV_TYPE_T src,
			   ENUM_WMTDRV_TYPE_T dst,
			   ENUM_WMTMSG_TYPE_T type, PVOID buf, UINT32 sz)
{

	/*
	   To handle reset procedure please
	 */
	ENUM_WMTRSTMSG_TYPE_T rst_msg;

	BT_INFO_FUNC("sizeof(ENUM_WMTRSTMSG_TYPE_T) = %zd\n", sizeof(ENUM_WMTRSTMSG_TYPE_T));
	if (sz <= sizeof(ENUM_WMTRSTMSG_TYPE_T)) {
		memcpy((PINT8)&rst_msg, (PINT8)buf, sz);
		BT_INFO_FUNC("src = %d, dst = %d, type = %d, buf = 0x%x sz = %d, max = %d\n", src,
			     dst, type, rst_msg, sz, WMTRSTMSG_RESET_MAX);
		if ((src == WMTDRV_TYPE_WMT) && (dst == WMTDRV_TYPE_BT)
		    && (type == WMTMSG_TYPE_RESET)) {
			if (rst_msg == WMTRSTMSG_RESET_START) {
				BT_INFO_FUNC("BT restart start!\n");
				retflag = 1;
				wake_up_interruptible(&inq);
				/*reset_start message handling */

			} else if (rst_msg == WMTRSTMSG_RESET_END) {
				BT_INFO_FUNC("BT restart end!\n");
				retflag = 2;
				wake_up_interruptible(&inq);
				/*reset_end message handling */
			}
		}
	} else {
		/*message format invalid */
		BT_INFO_FUNC("message format invalid!\n");
	}
}

VOID BT_event_cb(VOID)
{
	BT_DBG_FUNC("BT_event_cb()\n");

	flag = 1;
	wake_up(&BT_wq);

	/* finally, awake any reader */
	wake_up_interruptible(&inq);	/* blocked in read() and select() */

	return;
}

unsigned int BT_poll(struct file *filp, poll_table *wait)
{
	UINT32 mask = 0;

/* down(&wr_mtx); */
	/*
	 * The buffer is circular; it is considered full
	 * if "wp" is right behind "rp". "left" is 0 if the
	 * buffer is empty, and it is "1" if it is completely full.
	 */
	if (mtk_wcn_stp_is_rxqueue_empty(BT_TASK_INDX, CHIP_TYPE_COMBO)) {
		poll_wait(filp, &inq, wait);

		/* empty let select sleep */
		if ((!mtk_wcn_stp_is_rxqueue_empty(BT_TASK_INDX, CHIP_TYPE_COMBO)) || retflag) {
			mask |= POLLIN | POLLRDNORM;	/* readable */
		}
	} else {
		mask |= POLLIN | POLLRDNORM;	/* readable */
	}

	/* do we need condition? */
	mask |= POLLOUT | POLLWRNORM;	/* writable */
/* up(&wr_mtx); */
	return mask;
}


ssize_t BT_write(struct file *filp, const char __user *buf, size_t count, loff_t *f_pos)
{
	INT32 retval = 0;
	INT32 written = 0;
	down(&wr_mtx);
	BT_DBG_FUNC("%s: count %zd pos %lld\n", __func__, count, *f_pos);
	if (retflag) {
		if (retflag == 1)	/* reset start */
		{
			retval = -88;
			BT_INFO_FUNC("MT662x reset Write: start\n");
		} else if (retflag == 2)	/* reset end */
		{
			retval = -99;
			BT_INFO_FUNC("MT662x reset Write: end\n");
		}
		goto OUT;
	}

	if (count > 0) {
		INT32 copy_size;

		if(count < BT_BUFFER_SIZE){
			copy_size = count;
		}
		else{
			copy_size = BT_BUFFER_SIZE;
			BT_ERR_FUNC(" count > BT_BUFFER_SIZE\n");
		}

		if (copy_from_user(&o_buf[0], &buf[0], copy_size)) {
			retval = -EFAULT;
			goto OUT;
		}
		/* pr_warn("%02x ", val); */

		written = mtk_wcn_stp_send_data(&o_buf[0], copy_size, BT_TASK_INDX, CHIP_TYPE_COMBO);
		if (0 == written) {
			retval = -ENOSPC;
			/*no windowspace in STP is available, native process should not call BT_write with no delay at all */
			BT_ERR_FUNC
			    ("target packet length:%zd, write success length:%d, retval = %d.\n",
			     count, written, retval);
		} else {
			retval = written;
		}

	} else {
		retval = -EFAULT;
		BT_ERR_FUNC("target packet length:%zd is not allowed, retval = %d.\n", count,
			    retval);
	}
 OUT:
	up(&wr_mtx);
	return (retval);
}

ssize_t BT_read(struct file *filp, char __user *buf, size_t count, loff_t *f_pos)
{
	INT32 retval = 0;

	down(&rd_mtx);

	BT_DBG_FUNC("BT_read(): count %zd pos %lld\n", count, *f_pos);
	if (retflag) {
		if (retflag == 1)	/* reset start */
		{
			retval = -88;
			BT_INFO_FUNC("MT662x reset Read: start\n");
		} else if (retflag == 2)	/* reset end */
		{
			retval = -99;
			BT_INFO_FUNC("MT662x reset Read: end\n");
		}
		goto OUT;
	}

	if (count > BT_BUFFER_SIZE) {
		count = BT_BUFFER_SIZE;
		BT_ERR_FUNC(" count > BT_BUFFER_SIZE\n");
	}

	retval = mtk_wcn_stp_receive_data(i_buf, count, BT_TASK_INDX, CHIP_TYPE_COMBO);

	while (retval == 0)	/* got nothing, wait for STP's signal */
	{
		/*If nonblocking mode, return directly O_NONBLOCK is specified during open() */
		if (filp->f_flags & O_NONBLOCK) {
			BT_DBG_FUNC("Non-blocking BT_read()\n");
			retval = -EAGAIN;
			goto OUT;
		}

		BT_DBG_FUNC("BT_read(): wait_event 1\n");
		wait_event(BT_wq, flag != 0);
		BT_DBG_FUNC("BT_read(): wait_event 2\n");
		flag = 0;
		retval = mtk_wcn_stp_receive_data(i_buf, count, BT_TASK_INDX, CHIP_TYPE_COMBO);
		BT_DBG_FUNC("BT_read(): mtk_wcn_stp_receive_data() = %d\n", retval);
	}

#ifdef MTK_BT_SUPPORT_FWLOG
    if (1 == fwlog_init_flag) {
        struct sk_buff *skb_fwlog = NULL;
        UINT32 flags = 0;
        INT32 checked = 0;

        if ((1 == count) && (0 == fwlog_read_flag)) {
            if (0x4 == i_buf[0]) {
                memset(fw_buf, 0, BT_BUFFER_SIZE);
                fwlog_read_flag = 1;
                checked = 1;
            } else {
                fwlog_read_flag = 0;
                copy_length = 0;
            }
        }

        if ((0 == checked) && (1 == fwlog_read_flag)) {
            if ((2 == count) && (0xFF == i_buf[0])) {
                fwlog_read_flag = 2;
                checked = 1;
            } else {
                fwlog_read_flag = 0;
                copy_length = 0;
            }
        }

        if ((0 == checked) && (2 == fwlog_read_flag)) {
            if ((i_buf[0] == 0x50) || (i_buf[0] == 0x51)) {
                fwlog_read_flag = 3;
                checked = 1;
            } else {
                fwlog_read_flag = 0;
                copy_length = 0;
            }
        }

        if ((0 != fwlog_read_flag) && (1 != fwlog_read_flag)) {
            memcpy(&fw_buf[copy_length], i_buf, count);
            copy_length += count;
            if (copy_length == (fw_buf[1] + 2)) {
                if (skb_queue_len(&fwlog_queue) < FWLOG_QUEUE_COUNT) {
                    /* 0x50: picus log or syslog */
                    skb_fwlog = alloc_skb(copy_length, GFP_ATOMIC);
                    if (skb_fwlog == NULL) {
                        BT_ERR_FUNC("%s: alloc_skb return 0, error", __func__);
                    } else {
                        memcpy(&skb_fwlog->data[0], &fw_buf[0], copy_length);
                        skb_fwlog->len = copy_length;
                        spin_lock_irqsave(&fwlog_lock, flags);
                        skb_queue_tail(&fwlog_queue, skb_fwlog);
                        spin_unlock_irqrestore(&fwlog_lock, flags);
                        wake_up_interruptible(&fw_log_inq);
                    }
                } else {
                    BT_WARN_FUNC("btmtk_usb Picus queue size is full");
                }

                fwlog_read_flag = 0;
                copy_length = 0;
#if 0
                /* should drop this packet */
                retval = -77;
                goto OUT;
#endif
            }
        }
    }
#endif

	/* we got something from STP driver */
	if (copy_to_user(buf, i_buf, retval)) {
		retval = -EFAULT;
		goto OUT;
	}

 OUT:
	up(&rd_mtx);
	BT_DBG_FUNC("BT_read(): retval = %d\n", retval);
	return (retval);
}

/* int BT_ioctl(struct inode *inode, struct file *filp, unsigned int cmd, unsigned long arg) */
long BT_unlocked_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	INT32 retval = 0;
	MTK_WCN_BOOL bRet = MTK_WCN_BOOL_TRUE;

	ENUM_WMTHWVER_TYPE_T hw_ver_sym = WMTHWVER_INVALID;
	BT_DBG_FUNC("BT_ioctl(): cmd (%d)\n", cmd);

	switch (cmd) {
#if 0
	case 0:		/* enable/disable STP */
		/* George: STP is controlled by WMT only */
		/* mtk_wcn_stp_enable(arg); */
		break;
#endif
	case 1:		/* send raw data */
		BT_DBG_FUNC("BT_ioctl(): disable raw data from BT dev\n");
		retval = -EINVAL;
		break;
	case COMBO_IOC_BT_HWVER:
		/*get combo hw version */
		hw_ver_sym = mtk_wcn_wmt_hwver_get(CHIP_TYPE_COMBO);

		BT_INFO_FUNC("BT_ioctl(): get hw version = %d, sizeof(hw_ver_sym) = %zd\n",
			     hw_ver_sym, sizeof(hw_ver_sym));
		if (copy_to_user((int __user *)arg, &hw_ver_sym, sizeof(hw_ver_sym))) {
			retval = -EFAULT;
		}
		break;

	case COMBO_IOCTL_FW_ASSERT:
		/* BT trigger fw assert for debug */
		BT_INFO_FUNC("BT Set fw assert......, reason:%lu\n", arg);
		bRet = mtk_wcn_wmt_assert(WMTDRV_TYPE_BT, arg, CHIP_TYPE_COMBO);
		if (bRet == MTK_WCN_BOOL_TRUE) {
			BT_INFO_FUNC("BT Set fw assert OK\n");
			retval = 0;
		} else {
			BT_INFO_FUNC("BT Set fw assert Failed\n");
			retval = (-1000);
		}
		break;
	case COMBO_IOCTL_BT_IC_HW_VER:
		return mtk_wcn_wmt_ic_info_get(WMTCHIN_HWVER, CHIP_TYPE_COMBO);
		break;
	case COMBO_IOCTL_BT_IC_FW_VER:
		return mtk_wcn_wmt_ic_info_get(WMTCHIN_FWVER, CHIP_TYPE_COMBO);
		break;
	default:
		retval = -EFAULT;
		BT_DBG_FUNC("BT_ioctl(): unknown cmd (%d)\n", cmd);
		break;
	}

	return retval;
}

static int BT_open(struct inode *inode, struct file *file)
{
	BT_INFO_FUNC("%s: major %d minor %d (pid %d)\n", __func__,
		     imajor(inode), iminor(inode), current->pid);
	if (current->pid == 1)
		return 0;
#if 1				/* GeorgeKuo: turn on function before check stp ready */
	/* turn on BT */
	if (MTK_WCN_BOOL_FALSE == mtk_wcn_wmt_func_on(WMTDRV_TYPE_BT, CHIP_TYPE_COMBO)) {
		BT_WARN_FUNC("WMT turn on BT fail!\n");
		return -ENODEV;
	} else {
		retflag = 0;
		mtk_wcn_wmt_msgcb_reg(WMTDRV_TYPE_BT, bt_cdev_rst_cb, CHIP_TYPE_COMBO);
		BT_INFO_FUNC("WMT register BT rst cb!\n");
	}
#endif

	if (mtk_wcn_stp_is_ready(CHIP_TYPE_COMBO)) {
#if 0				/* GeorgeKuo: turn on function before check stp ready */
		/* turn on BT */
		if (MTK_WCN_BOOL_FALSE == mtk_wcn_wmt_func_on(WMTDRV_TYPE_BT)) {
			BT_WARN_FUNC("WMT turn on BT fail!\n");
			return -ENODEV;
		}
#endif
		mtk_wcn_stp_set_bluez(0, CHIP_TYPE_COMBO);

		BT_INFO_FUNC("Now it's in MTK Bluetooth Mode\n");
		BT_INFO_FUNC("WMT turn on BT OK!\n");
		BT_INFO_FUNC("STP is ready!\n");
		platform_load_nvram_data(BT_NVRAM_CUSTOM_NAME,
					 (PINT8)&g_nvram_btdata, sizeof(g_nvram_btdata));

		BT_INFO_FUNC
		    ("Read NVRAM : BD address %02x%02x%02x%02x%02x%02x Cap 0x%02x Codec 0x%02x\n",
		     g_nvram_btdata[0], g_nvram_btdata[1], g_nvram_btdata[2], g_nvram_btdata[3],
		     g_nvram_btdata[4], g_nvram_btdata[5], g_nvram_btdata[6], g_nvram_btdata[7]);

		mtk_wcn_stp_register_event_cb(BT_TASK_INDX, BT_event_cb, CHIP_TYPE_COMBO);
		BT_INFO_FUNC("mtk_wcn_stp_register_event_cb finish\n");
	} else {
		BT_ERR_FUNC("STP is not ready\n");

		/*return error code */
		return -ENODEV;
	}

/* init_MUTEX(&wr_mtx); */
	sema_init(&wr_mtx, 1);
/* init_MUTEX(&rd_mtx); */
	sema_init(&rd_mtx, 1);

	BT_INFO_FUNC("finish\n");

	return 0;
}

static int BT_close(struct inode *inode, struct file *file)
{
	BT_INFO_FUNC("%s: major %d minor %d (pid %d)\n", __func__,
		     imajor(inode), iminor(inode), current->pid);
	if (current->pid == 1)
		return 0;
	retflag = 0;
	mtk_wcn_wmt_msgcb_unreg(WMTDRV_TYPE_BT, CHIP_TYPE_COMBO);
	mtk_wcn_stp_register_event_cb(BT_TASK_INDX, NULL, CHIP_TYPE_COMBO);

	if (MTK_WCN_BOOL_FALSE == mtk_wcn_wmt_func_off(WMTDRV_TYPE_BT, CHIP_TYPE_COMBO)) {
		BT_INFO_FUNC("WMT turn off BT fail!\n");
		return -EIO;	/* mostly, native programmer will not check this return value. */
	} else {
		BT_INFO_FUNC("WMT turn off BT OK!\n");
	}

	return 0;
}

struct file_operations BT_fops = {
	.open = BT_open,
	.release = BT_close,
	.read = BT_read,
	.write = BT_write,
/* .ioctl = BT_ioctl, */
	.unlocked_ioctl = BT_unlocked_ioctl,
	.poll = BT_poll
};

#if REMOVE_MK_NODE
struct class *stpbt_class = NULL;
#endif

#ifdef MTK_BT_SUPPORT_FWLOG
static int BT_openfwlog(struct inode *inode, struct file *file)
{
    if (fwlog_init_flag == 1) {
        BT_ERR_FUNC("%s: ERROR, flag is 1!");
        return -ENODEV;
    }

    fwlog_init_flag = 1;

    BT_INFO_FUNC("%s: OK", __func__);
    return 0;
}

static int BT_closefwlog(struct inode *inode, struct file *file)
{
    if (fwlog_init_flag == 0) {
        BT_ERR_FUNC("%s: ERROR, flag is 0!");
        return -ENODEV;
    }

    fwlog_init_flag = 0;

    BT_INFO_FUNC("%s: OK", __func__);
    return 0;
}

static int strtol_access_ok(char ch)
{
    if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F')
        || (ch >= 'a' && ch <= 'f'))
        return 0;
    return -1;
}

static UINT8 str_to_u8(const UINT8 *ptr)
{
    UINT8 ret = 0;
    char temp_str[3] = { 0 };
    char res = 0;
    temp_str[0] = *ptr;
    temp_str[1] = *(ptr + 1);
    ret = kstrtol((char *)temp_str, 16, &res) & 0xff;
    return res;
}
static int str_to_bytes(UINT8 *cmd_buf, const UINT8 *ptr, INT32 length)
{
	INT32 i = 0, j = 0, len = 0;
	len = length;
	while (i < len) {
		if (ptr[i] == ' ' || ptr[i] == '\t' || ptr[i] == '\r'
			|| ptr[i] == '\n') {
			i++;
			continue;
		}
		if ((ptr[i] == '0' && ptr[i + 1] == 'x')
			|| (ptr[0] == '0' && ptr[i + 1] == 'X')) {
			i += 2;
			continue;
		}
		if (strtol_access_ok(ptr[i]) != 0)
			break;
		cmd_buf[j++] = str_to_u8(&ptr[i]);
		i += 2;
	}
	return j;
}

static ssize_t BT_writefwlog(struct file *filp, const char __user *buf,
                size_t count, loff_t *f_pos)
{
    INT32 retval = 0;
    INT32 written = 0;
    INT32 length = 0;
    static UINT8 tmp_buf[BT_BUFFER_SIZE];
    UINT8 *val_param = NULL;

    if (fwlog_init_flag == 0)
        return -ENODEV;

    down(&wr_mtx);
    BT_DBG_FUNC("%s: count %zd pos %lld\n", __func__, count, *f_pos);
    if (retflag) {
        if (retflag == 1)	/* reset start */
        {
            retval = -88;
            BT_INFO_FUNC("MT662x reset Write: start\n");
        } else if (retflag == 2)	/* reset end */
        {
            retval = -99;
            BT_INFO_FUNC("MT662x reset Write: end\n");
        }
        goto OUT;
    }

    if (count > 0) {
        INT32 copy_size;

        if(count < BT_BUFFER_SIZE){
            copy_size = count;
        }
        else{
            copy_size = BT_BUFFER_SIZE;
            BT_ERR_FUNC(" count > BT_BUFFER_SIZE\n");
        }

        if (copy_from_user(&tmp_buf[0], &buf[0], copy_size)) {
            retval = -EFAULT;
            goto OUT;
        }

        val_param = &tmp_buf[0];
        memset(o_buf, 0, BT_BUFFER_SIZE);
        length = str_to_bytes(o_buf, val_param, count);
        retval = count;
        /* pr_warn("%02x ", val); */

        written = mtk_wcn_stp_send_data(&o_buf[0], length, BT_TASK_INDX, CHIP_TYPE_COMBO);
        if (0 == written) {
            retval = -ENOSPC;
            /*no windowspace in STP is available, native process should not call BT_write with no delay at all */
            BT_ERR_FUNC
                ("target packet length:%zd, write success length:%d, retval = %d.\n",
                count, written, retval);
        } else {
            if (length == written) {
                retval = count;
            } else {
                retval = -ENOSPC;
                /*no windowspace in STP is available, native process should not call BT_write with no delay at all */
                BT_ERR_FUNC
                    ("target packet length:%zd, write success length:%d, retval = %d.\n",
                    count, written, retval);
            }
        }
    } else {
        retval = -EFAULT;
        BT_ERR_FUNC("target packet length:%zd is not allowed, retval = %d.\n", count,
            retval);
    }

OUT:
    up(&wr_mtx);
    return (retval);
}

static ssize_t BT_readfwlog(struct file *filp, char __user *buf, size_t count, loff_t *f_pos)
{
    int copyLen = 0;
    ulong flags = 0;
    struct sk_buff *skb = NULL;

    if (fwlog_init_flag == 0)
        return -ENODEV;

    /* picus read a queue, it may occur performace issue */
    spin_lock_irqsave(&fwlog_lock, flags);
    if (skb_queue_len(&fwlog_queue))
        skb = skb_dequeue(&fwlog_queue);
    spin_unlock_irqrestore(&fwlog_lock, flags);
    if (skb == NULL) return 0;

    if (skb->len <= count) {
        memcpy(buf, skb->data, skb->len);
        copyLen = skb->len;
        BT_DBG_FUNC("%s: Reading data and buf is %02X %02X %02X", __func__, buf[0], buf[1], buf[2]);
    } else {
        BT_ERR_FUNC("%s: socket buffer length error(count: %d, skb.len: %d)", __func__, (int)count, skb->len);
    }
    kfree_skb(skb);
    return copyLen;
}

static long BT_unlocked_ioctlfwlog(struct file *filp, unsigned int cmd, unsigned long arg)
{
    int retval = 0;

    BT_ERR_FUNC("%s: ->", __func__);
    if (fwlog_init_flag == 0) {
        BT_ERR_FUNC("%s: ERROR, g_data is NULL!", __func__);
        return -ENODEV;
    }

    return retval;
}

static unsigned int BT_pollfwlog(struct file *file, poll_table *wait)
{
    unsigned int mask = 0;

    if (fwlog_init_flag == 0) {
        BT_ERR_FUNC("%s: ERROR, g_data is NULL!", __func__);
        return -ENODEV;
    }

    poll_wait(file, &fw_log_inq, wait);
    if (skb_queue_len(&fwlog_queue) > 0)
        mask |= POLLIN | POLLRDNORM;         /* readable */

    BT_DBG_FUNC("%s: g_data count is %d!", __func__, skb_queue_len(&fwlog_queue));
    return mask;
}

const struct file_operations BT_fopsfwlog = {
    .open = BT_openfwlog,
    .release = BT_closefwlog,
    .read = BT_readfwlog,
    .write = BT_writefwlog,
    .unlocked_ioctl = BT_unlocked_ioctlfwlog,
    .poll = BT_pollfwlog,
};
#endif

static int BT_init(void)
{
	dev_t dev = MKDEV(BT_major, 0);
	INT32 alloc_ret = 0;
	INT32 cdev_err = 0;
#if REMOVE_MK_NODE
	struct device *stpbt_dev = NULL;
#endif
#ifdef MTK_BT_SUPPORT_FWLOG
	dev_t devfwlog = MKDEV(BT_majorfwlog, 1);
	struct device *stpbtfwlog_dev = NULL;
#endif
	/*static allocate chrdev */
	alloc_ret = register_chrdev_region(dev, 1, BT_DRIVER_NAME);
	if (alloc_ret) {
		BT_ERR_FUNC("fail to register chrdev\n");
		return alloc_ret;
	}

	cdev_init(&BT_cdev, &BT_fops);
	BT_cdev.owner = THIS_MODULE;

	cdev_err = cdev_add(&BT_cdev, dev, BT_devs);
	if (cdev_err)
		goto error;
#if REMOVE_MK_NODE		/* mknod replace */

	//for mt6630, chage class from "stpbt" to "stpbt6630"
	stpbt_class = class_create(THIS_MODULE, "stpbt6630");
	if (IS_ERR(stpbt_class))
		goto error;
	//for mt6630, chage device from "stpbt" to "stpbt6630"
	stpbt_dev = device_create(stpbt_class, NULL, dev, NULL, "stpbt6630");
	if (IS_ERR(stpbt_dev))
		goto error;
#endif

	BT_INFO_FUNC("%s driver(major %d) installed.\n", BT_DRIVER_NAME, BT_major);
	retflag = 0;
	mtk_wcn_stp_register_event_cb(BT_TASK_INDX, NULL, CHIP_TYPE_COMBO);

	/* init wait queue */
	init_waitqueue_head(&(inq));

#ifdef MTK_BT_SUPPORT_FWLOG
	spin_lock_init(&fwlog_lock);
	skb_queue_head_init(&fwlog_queue);
	init_waitqueue_head(&(fw_log_inq));

	/*static allocate chrdev */
	alloc_ret = register_chrdev_region(devfwlog, 1, BT_DRIVER_FWLOG_NAME);
	if (alloc_ret) {
		BT_ERR_FUNC("fail to register chrdev\n");
		return alloc_ret;
	}

	cdev_init(&BT_cdevfwlog, &BT_fopsfwlog);
	BT_cdevfwlog.owner = THIS_MODULE;

	cdev_err = cdev_add(&BT_cdevfwlog, devfwlog, BT_devsfwlog);
	if (cdev_err)
		goto error;

	stpbtfwlog_class = class_create(THIS_MODULE, "stpbtfwlog6630");
	if (IS_ERR(stpbtfwlog_class))
		goto error;
	stpbtfwlog_dev = device_create(stpbtfwlog_class, NULL, devfwlog, NULL, "stpbtfwlog6630");
	if (IS_ERR(stpbtfwlog_dev))
		goto error;
#endif

	return 0;

 error:

#if REMOVE_MK_NODE
	if (!IS_ERR(stpbt_dev))
		device_destroy(stpbt_class, dev);
	if (!IS_ERR(stpbt_class)) {
		class_destroy(stpbt_class);
		stpbt_class = NULL;
	}
#endif
	if (cdev_err == 0)
		cdev_del(&BT_cdev);

	if (alloc_ret == 0)
		unregister_chrdev_region(dev, BT_devs);

	return -1;
}

static void BT_exit(void)
{
	dev_t dev = MKDEV(BT_major, 0);
	retflag = 0;
	mtk_wcn_stp_register_event_cb(BT_TASK_INDX, NULL, CHIP_TYPE_COMBO);	/* unregister event callback function */
#if REMOVE_MK_NODE
	device_destroy(stpbt_class, dev);
	class_destroy(stpbt_class);
	stpbt_class = NULL;
#endif

	cdev_del(&BT_cdev);
	unregister_chrdev_region(dev, BT_devs);

	BT_INFO_FUNC("%s driver removed.\n", BT_DRIVER_NAME);
}

#ifdef MTK_WCN_REMOVE_KERNEL_MODULE

int mtk_wcn_stpbt_drv_init(void)
{
	return BT_init();
}

void mtk_wcn_stpbt_drv_exit(void)
{
	return BT_exit();
}


EXPORT_SYMBOL(mtk_wcn_stpbt_drv_init);
EXPORT_SYMBOL(mtk_wcn_stpbt_drv_exit);
#else

module_init(BT_init);
module_exit(BT_exit);


#endif
