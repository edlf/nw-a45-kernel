/*
 *  cxd224x-i2c.c - cxd224x NFC i2c driver
 *
 * Copyright 2013-2018 Sony Corporation.
 * Copyright (C) 2012 Broadcom Corporation.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
 *
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/slab.h>
#include <linux/init.h>
#include <linux/list.h>
#include <linux/i2c.h>
#include <linux/irq.h>
#include <linux/jiffies.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/platform_device.h>
#include <linux/gpio.h>
#include <linux/miscdevice.h>
#include <linux/spinlock.h>
#include <linux/poll.h>
#include <linux/version.h>
#include <linux/of_gpio.h>

#include <linux/nfc/cxd22xx.h>

#include <mach/mt_gpio.h>
#include <mach/irqs.h>
#include <mach/eint.h>

#ifdef CONFIG_WAKELOCK
#include <linux/wakelock.h>

#define CXD224X_WAKE_LOCK_TIMEOUT	10		/* wake lock timeout for HOSTINT (sec) */
#define CXD224X_WAKE_LOCK_NAME	"cxd224x-i2c"		/* wake lock for HOSTINT */
#define CXD224X_WAKE_LOCK_TIMEOUT_LP	3		/* wake lock timeout for low-power-mode (sec) */
#define CXD224X_WAKE_LOCK_NAME_LP "cxd224x-i2c-lp"	/* wake lock for low-power-mode */
#endif

/* do not change below */
#define MAX_BUFFER_SIZE		780

/* Read data */
#define PACKET_HEADER_SIZE_NCI	(3)
#define PACKET_HEADER_SIZE_HCI	(3)
#define PACKET_TYPE_NCI		(16)
#define PACKET_TYPE_HCIEV	(4)
#define MAX_PACKET_SIZE		(PACKET_HEADER_SIZE_NCI + 255)

/* RESET */
#define RESET_ASSERT_MS         (10)
#define RESET_ASSERT_US_MIN	(RESET_ASSERT_MS * 1000)
#define RESET_ASSERT_US_MAX	(RESET_ASSERT_US_MIN + RESET_ASSERT_US_MIN / 10)

static int enable_ldo29_ctl;
module_param(enable_ldo29_ctl, int, S_IRUGO | S_IWUSR);

static struct cxd224x_dev *cxd224x_dev_ptr;

struct cxd224x_dev {
	wait_queue_head_t read_wq;
	struct mutex read_mutex;
	struct i2c_client *client;
	struct miscdevice cxd224x_device;
        struct cxd224x_platform_data *gpio;
	bool irq_enabled;
	struct mutex lock;
	spinlock_t irq_enabled_lock;
	unsigned int users;
	unsigned int count_irq;
#ifdef CONFIG_WAKELOCK
	struct wake_lock wakelock;	/* wake lock for HOSTINT */
	struct wake_lock wakelock_lp;	/* wake lock for low-power-mode */
#endif
	/* Driver message queue */
	struct workqueue_struct	*wqueue;
	struct work_struct qmsg;
};

#if defined(CONFIG_NFC_CXD22XX_RST) || defined(CONFIG_NFC_CXD22XX_RST_MODULE)
static void cxd224x_workqueue(struct work_struct *work)
{
	struct cxd224x_dev *cxd224x_dev = container_of(work, struct cxd224x_dev, qmsg);
	unsigned long flags;

	dev_dbg(&cxd224x_dev->client->dev, "%s, xrst assert\n", __func__);
	spin_lock_irqsave(&cxd224x_dev->irq_enabled_lock, flags);
	mt_set_gpio_out(cxd224x_dev->gpio->rst_gpio, GPIO_OUT_ZERO);
	cxd224x_dev->count_irq=0; /* clear irq */
	spin_unlock_irqrestore(&cxd224x_dev->irq_enabled_lock, flags);

	usleep_range(RESET_ASSERT_US_MIN, RESET_ASSERT_US_MAX);
	dev_dbg(&cxd224x_dev->client->dev, "%s, xrst deassert\n", __func__);
	mt_set_gpio_out(cxd224x_dev->gpio->rst_gpio, GPIO_OUT_ONE);
}

static int __init init_wqueue(struct cxd224x_dev *cxd224x_dev)
{
	INIT_WORK(&cxd224x_dev->qmsg, cxd224x_workqueue);
	cxd224x_dev->wqueue = create_workqueue("cxd224x-i2c_wrokq");
	if (cxd224x_dev->wqueue == NULL)
		return -EBUSY;
	return 0;
}
#endif /* CONFIG_NFC_CXD22XX_RST */

#ifdef CONFIG_NFC_CXD22XX_VEN
static int cxd224x_power_ctrl(struct cxd224x_dev *cxd224x_dev,
			      unsigned long power_ctrl)
{
	if (cxd224x_dev->gpio == NULL &&
	    cxd224x_dev->gpio->vbat_gpio == GPIO_UNSUPPORTED) {
		dev_err(&cxd224x_dev->client->dev,
				"%s unsupported\n", __func__);
		return -EINVAL;
	}

	dev_dbg(&cxd224x_dev->client->dev, "== %s called", __func__);

	if (power_ctrl == POWER_CTL_OFF) {
		/* reset */
		mt_set_gpio_out(cxd224x_dev->gpio->rst_gpio, GPIO_OUT_ZERO);
		usleep_range(10100, 10200);

		/* power off */
		mt_set_gpio_out(cxd224x_dev->gpio->en_gpio, GPIO_OUT_ZERO);
		usleep_range(10100, 10200);

		/* vbat off */
		mt_set_gpio_out(cxd224x_dev->gpio->vbat_gpio, GPIO_OUT_ZERO);
		usleep_range(10100, 10200);
	} else if (power_ctrl == POWER_CTL_ON) {
		/* vbat on */
		mt_set_gpio_out(cxd224x_dev->gpio->vbat_gpio, GPIO_OUT_ONE);
		usleep_range(10100, 10200);

		/* power on and reset will be controlled by libnfc */
	} else {
		dev_err(&cxd224x_dev->client->dev,
				"%s invalid arg\n", __func__);
		return -EINVAL;
	}

	return 0;
}
#endif

static void cxd224x_init_stat(struct cxd224x_dev *cxd224x_dev)
{
	cxd224x_dev->count_irq = 0;
}

static void cxd224x_disable_irq(struct cxd224x_dev *cxd224x_dev)
{
	unsigned long flags;

	dev_dbg(&cxd224x_dev->client->dev, "== %s called", __func__);

	spin_lock_irqsave(&cxd224x_dev->irq_enabled_lock, flags);
	if (cxd224x_dev->irq_enabled) {
		mt_eint_mask(cxd224x_dev->client->irq);
		cxd224x_dev->irq_enabled = false;
	}
	spin_unlock_irqrestore(&cxd224x_dev->irq_enabled_lock, flags);
}

static void cxd224x_enable_irq(struct cxd224x_dev *cxd224x_dev)
{
	unsigned long flags;

	dev_dbg(&cxd224x_dev->client->dev, "== %s called", __func__);

	spin_lock_irqsave(&cxd224x_dev->irq_enabled_lock, flags);
	if (!cxd224x_dev->irq_enabled) {
		cxd224x_dev->irq_enabled = true;
		mt_eint_unmask(cxd224x_dev->client->irq);
	}
	spin_unlock_irqrestore(&cxd224x_dev->irq_enabled_lock, flags);
}

static void cxd224x_dev_irq_handler(void)
{
	struct cxd224x_dev *cxd224x_dev = cxd224x_dev_ptr;
	unsigned long flags;

	dev_dbg(&cxd224x_dev->client->dev, "== %s called", __func__);

	spin_lock_irqsave(&cxd224x_dev->irq_enabled_lock, flags);
	cxd224x_dev->count_irq++;
	spin_unlock_irqrestore(&cxd224x_dev->irq_enabled_lock, flags);
	wake_up(&cxd224x_dev->read_wq);
}

static unsigned int cxd224x_dev_poll(struct file *filp, poll_table *wait)
{
	struct cxd224x_dev *cxd224x_dev = filp->private_data;
	unsigned int mask = 0;
	unsigned long flags;

	poll_wait(filp, &cxd224x_dev->read_wq, wait);

	spin_lock_irqsave(&cxd224x_dev->irq_enabled_lock, flags);
	if (cxd224x_dev->count_irq > 0) {
		cxd224x_dev->count_irq--;
		mask |= POLLIN | POLLRDNORM;
	}
	spin_unlock_irqrestore(&cxd224x_dev->irq_enabled_lock, flags);

#ifdef CONFIG_WAKELOCK
	if (mask)
		wake_lock_timeout(&cxd224x_dev->wakelock, CXD224X_WAKE_LOCK_TIMEOUT*HZ);
#endif

	return mask;
}

static ssize_t cxd224x_dev_read(struct file *filp, char __user *buf,
				  size_t count, loff_t *offset)
{
	struct cxd224x_dev *cxd224x_dev = filp->private_data;
	unsigned char tmp[MAX_BUFFER_SIZE];
	int total, len, ret;

	total = 0;
	len = 0;

	if (count > MAX_BUFFER_SIZE)
		count = MAX_BUFFER_SIZE;

	mutex_lock(&cxd224x_dev->read_mutex);

	ret = i2c_master_recv(cxd224x_dev->client, tmp, 3);
	if (ret == 3 && (tmp[0] != 0xff)) {
		total = ret;

		len = tmp[PACKET_HEADER_SIZE_NCI-1];

		/** make sure full packet fits in the buffer
		**/
		if (len > 0 && (len + total) <= count) {
			/** read the remainder of the packet.
			**/
			ret = i2c_master_recv(cxd224x_dev->client, tmp+total, len);
			if (ret == len)
				total += len;
		}
	}

	mutex_unlock(&cxd224x_dev->read_mutex);

	if (total > count || copy_to_user(buf, tmp, total)) {
		dev_err(&cxd224x_dev->client->dev,
			"failed to copy to user space, total = %d\n", total);
		total = -EFAULT;
	}

	return total;
}

static ssize_t cxd224x_dev_write(struct file *filp, const char __user *buf,
				   size_t count, loff_t *offset)
{
	struct cxd224x_dev *cxd224x_dev = filp->private_data;
	char tmp[MAX_BUFFER_SIZE];
	int ret;

	if (count > MAX_BUFFER_SIZE) {
		dev_err(&cxd224x_dev->client->dev, "out of memory\n");
		return -ENOMEM;
	}

	if (copy_from_user(tmp, buf, count)) {
		dev_err(&cxd224x_dev->client->dev,
			"failed to copy from user space\n");
		return -EFAULT;
	}

	mutex_lock(&cxd224x_dev->read_mutex);
	/* Write data */

	ret = i2c_master_send(cxd224x_dev->client, tmp, count);
	if (ret != count) {
		dev_err(&cxd224x_dev->client->dev,
			"failed to write %d\n", ret);
		ret = -EIO;
	}
	mutex_unlock(&cxd224x_dev->read_mutex);

	return ret;
}

static int cxd224x_dev_open(struct inode *inode, struct file *filp)
{
	int ret = 0;
	int call_enable = 0;
	struct cxd224x_dev *cxd224x_dev = container_of(filp->private_data,
                                                       struct cxd224x_dev,
                                                       cxd224x_device);
	filp->private_data = cxd224x_dev;
	mutex_lock(&cxd224x_dev->lock);
	if (!cxd224x_dev->users)
	{
		cxd224x_init_stat(cxd224x_dev);
		call_enable = 1;
	}
	cxd224x_dev->users++;
	mutex_unlock(&cxd224x_dev->lock);
	if (call_enable)
		cxd224x_enable_irq(cxd224x_dev);

	dev_info(&cxd224x_dev->client->dev,
		 "open %d,%d users=%d\n", imajor(inode), iminor(inode), cxd224x_dev->users);

	return ret;
}

static int cxd224x_dev_release(struct inode *inode, struct file *filp)
{
	int ret = 0;
	int call_disable = 0;
	struct cxd224x_dev *cxd224x_dev = filp->private_data;

	mutex_lock(&cxd224x_dev->lock);
	cxd224x_dev->users--;
	if (!cxd224x_dev->users)
	{
		call_disable = 1;
	}
	mutex_unlock(&cxd224x_dev->lock);
	if (call_disable)
		cxd224x_disable_irq(cxd224x_dev);

	dev_info(&cxd224x_dev->client->dev,
		 "release %d,%d users=%d\n", imajor(inode), iminor(inode), cxd224x_dev->users);

	return ret;
}

static long cxd224x_dev_unlocked_ioctl(struct file *filp,
					 unsigned int cmd, unsigned long arg)
{
	struct cxd224x_dev *cxd224x_dev = filp->private_data;

	switch (cmd) {
	case CXDNFC_RST_CTL:
#if defined(CONFIG_NFC_CXD22XX_RST) || defined(CONFIG_NFC_CXD22XX_RST_MODULE)
		dev_dbg(&cxd224x_dev->client->dev, "%s, rst arg=%d\n", __func__, (int)arg);
		return (queue_work(cxd224x_dev->wqueue, &cxd224x_dev->qmsg) ? 0 : 1);
#endif
		break;
	case CXDNFC_POWER_CTL:
#ifdef ENABLE_POWER_CTL_IOCTL
#if defined(CONFIG_NFC_CXD22XX_VEN) || defined(CONFIG_NFC_CXD22XX_VEN_MODULE)
		return cxd224x_power_ctrl(cxd224x_dev, arg);
#else
                return 1; /* not support */
#endif
#endif /* ENABLE_POWER_CTL_IOCTL */
		break;
	case CXDNFC_WAKE_CTL:
		if (arg == 0) {
#ifdef CONFIG_WAKELOCK
			wake_lock_timeout(&cxd224x_dev->wakelock_lp, CXD224X_WAKE_LOCK_TIMEOUT_LP*HZ);
#endif
			/* PON HIGH (normal power mode)*/
			mt_set_gpio_out(cxd224x_dev->gpio->wake_gpio, GPIO_OUT_ONE);
		} else if (arg == 1) {
			/* PON LOW (low power mode) */
			mt_set_gpio_out(cxd224x_dev->gpio->wake_gpio, GPIO_OUT_ZERO);
#ifdef CONFIG_WAKELOCK
			wake_unlock(&cxd224x_dev->wakelock_lp);
#endif
		} else {
			/* do nothing */
		}
		break;
	default:
		dev_err(&cxd224x_dev->client->dev,
			"%s, unknown cmd (%x, %lx)\n", __func__, cmd, arg);
		return 0;
	}

	return 0;
}

static const struct file_operations cxd224x_dev_fops = {
	.owner = THIS_MODULE,
	.llseek = no_llseek,
	.poll = cxd224x_dev_poll,
	.read = cxd224x_dev_read,
	.write = cxd224x_dev_write,
	.open = cxd224x_dev_open,
	.release = cxd224x_dev_release,
	.unlocked_ioctl = cxd224x_dev_unlocked_ioctl
};

#if defined(CONFIG_OF)
static int cxd224x_parse_dt(struct device *dev,
                            struct cxd224x_platform_data *pdata)
{
        int ret=0;

        /*nfc_int*/
	pdata->irq_gpio =  of_get_named_gpio_flags(dev->of_node, "sony,nfc_int", 0,NULL);
	if (pdata->irq_gpio < 0) {
		pr_err( "failed to get \"nfc_int\"\n");
		goto dt_err;
	}

#if defined(CONFIG_NFC_CXD22XX_VEN) || defined(CONFIG_NFC_CXD22XX_VEN_MODULE)
        pdata->en_gpio = of_get_named_gpio_flags(dev->of_node, "sony,nfc_ven", 0,NULL);
	if (pdata->en_gpio< 0) {
		pr_err( "failed to get \"nfc_ven\"\n");
		goto dt_err;
	}
#endif

#if defined(CONFIG_NFC_CXD22XX_RST) || defined(CONFIG_NFC_CXD22XX_RST_MODULE)
	pdata->rst_gpio = of_get_named_gpio_flags(dev->of_node, "sony,nfc_rst", 0,NULL);
	if (pdata->rst_gpio< 0) {
		pr_err( "failed to get \"nfc_rst\"\n");
		goto dt_err;
	}
#endif

	pdata->wake_gpio = of_get_named_gpio_flags(dev->of_node, "sony,nfc_wake", 0,NULL);
	if (pdata->wake_gpio< 0) {
		pr_err( "failed to get \"nfc_wake\"\n");
		goto dt_err;
	}
        return 0;

dt_err:
        return ret;
}
#endif

static int cxd224x_probe(struct i2c_client *client,
			   const struct i2c_device_id *id)
{
	int ret = 0;
	struct cxd224x_platform_data *platform_data = NULL;
	struct cxd224x_dev *cxd224x_dev;

	dev_dbg(&client->dev, "== %s called", __func__);

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C)) {
		dev_err(&client->dev, "need I2C_FUNC_I2C\n");
		return -ENODEV;
	}

#if defined(CONFIG_OF)
        platform_data = kzalloc(sizeof(struct cxd224x_platform_data),
				GFP_KERNEL);
	if (platform_data == NULL) {
		dev_err(&client->dev, "failed to allocate memory\n");
		return -ENOMEM;
	}
        ret = cxd224x_parse_dt(&client->dev, platform_data);
        if (ret) {
                dev_err(&client->dev, "failed to parse device tree\n");
                kfree(platform_data);
                return -ENODEV;
        }
#else
	platform_data = client->dev.platform_data;

	dev_info(&client->dev, "%s, probing cxd224x driver flags = %x\n", __func__, client->flags);
	if (platform_data == NULL) {
		dev_err(&client->dev, "nfc probe fail\n");
		return -ENODEV;
	}
#endif
	mt_set_gpio_mode(platform_data->irq_gpio, GPIO_MODE_00);
	mt_set_gpio_dir(platform_data->irq_gpio, GPIO_DIR_IN);
	mt_set_gpio_pull_enable(platform_data->irq_gpio, GPIO_PULL_DISABLE);

#ifdef CONFIG_NFC_CXD22XX_VEN || defined(CONFIG_NFC_CXD22XX_VEN_MODULE)
	if (platform_data->vbat_gpio != GPIO_UNSUPPORTED) {
		mt_set_gpio_mode(platform_data->vbat_gpio, GPIO_MODE_00);
		mt_set_gpio_out(platform_data->vbat_gpio, GPIO_OUT_ZERO);
		mt_set_gpio_dir(platform_data->vbat_gpio, GPIO_DIR_OUT);
	}

	mt_set_gpio_mode(platform_data->en_gpio, GPIO_MODE_00);
	mt_set_gpio_out(platform_data->en_gpio, GPIO_OUT_ZERO);
	mt_set_gpio_dir(platform_data->en_gpio, GPIO_DIR_OUT);
#endif

#if defined(CONFIG_NFC_CXD22XX_RST) || defined(CONFIG_NFC_CXD22XX_RST_MODULE)
	mt_set_gpio_mode(platform_data->rst_gpio, GPIO_MODE_00);
	mt_set_gpio_out(platform_data->rst_gpio, GPIO_OUT_ZERO);
	mt_set_gpio_dir(platform_data->rst_gpio, GPIO_DIR_OUT);
#endif

	mt_set_gpio_mode(platform_data->wake_gpio, GPIO_MODE_00);
	mt_set_gpio_out(platform_data->wake_gpio, GPIO_OUT_ZERO);
	mt_set_gpio_dir(platform_data->wake_gpio, GPIO_DIR_OUT);

	cxd224x_dev = kzalloc(sizeof(*cxd224x_dev), GFP_KERNEL);
	if (cxd224x_dev == NULL) {
		dev_err(&client->dev,
			"failed to allocate memory for module data\n");
		ret = -ENOMEM;
		goto err_exit;
	}

	cxd224x_dev->client = client;
        cxd224x_dev->gpio = platform_data;
	cxd224x_dev_ptr = cxd224x_dev;
#ifdef CONFIG_WAKELOCK
	wake_lock_init(&cxd224x_dev->wakelock, WAKE_LOCK_SUSPEND, CXD224X_WAKE_LOCK_NAME);
	wake_lock_init(&cxd224x_dev->wakelock_lp, WAKE_LOCK_SUSPEND, CXD224X_WAKE_LOCK_NAME_LP);
#endif
	cxd224x_dev->users = 0;

	/* init mutex and queues */
	init_waitqueue_head(&cxd224x_dev->read_wq);
	mutex_init(&cxd224x_dev->read_mutex);
	mutex_init(&cxd224x_dev->lock);
	spin_lock_init(&cxd224x_dev->irq_enabled_lock);

#if defined(CONFIG_NFC_CXD22XX_RST) || defined(CONFIG_NFC_CXD22XX_RST_MODULE)
	if (init_wqueue(cxd224x_dev) != 0) {
		dev_err(&client->dev, "init workqueue failed\n");
		goto err_exit;
	}
#endif

	cxd224x_dev->cxd224x_device.minor = MISC_DYNAMIC_MINOR;
	cxd224x_dev->cxd224x_device.name = "cxd224x-i2c";
	cxd224x_dev->cxd224x_device.fops = &cxd224x_dev_fops;

	ret = misc_register(&cxd224x_dev->cxd224x_device);
	if (ret) {
		dev_err(&client->dev, "misc_register failed\n");
		goto err_misc_register;
	}

	/* request irq.  the irq is set whenever the chip has data available
	 * for reading.  it is cleared when all data has been read.
	 */
	cxd224x_dev->irq_enabled = true;
	mt_eint_set_polarity(platform_data->irq_num, MT_POLARITY_LOW);
	mt_eint_set_sens(platform_data->irq_num, MT_EDGE_SENSITIVE);
	mt_eint_registration(platform_data->irq_num,
				 platform_data->irq_type,
				 cxd224x_dev_irq_handler, 1);

	cxd224x_disable_irq(cxd224x_dev);

	client->ext_flag |= I2C_DMA_FLAG;
	client->timing = platform_data->timing;
	i2c_set_clientdata(client, cxd224x_dev);
	dev_info(&client->dev,
		 "%s, probing cxd224x driver exited successfully\n",
		 __func__);

#ifdef CONFIG_NFC_CXD22XX_VEN
	if (cxd224x_dev->gpio->vbat_gpio != GPIO_UNSUPPORTED) {
		/* vbat on */
		mt_set_gpio_out(platform_data->vbat_gpio, GPIO_OUT_ONE);
		usleep_range(10100, 10200);
	}
	/* power on */
	mt_set_gpio_out(platform_data->en_gpio, GPIO_OUT_ONE);
	usleep_range(10100, 10200);
#endif
	mt_set_gpio_out(platform_data->rst_gpio, GPIO_OUT_ONE);

	return 0;

err_misc_register:
	mutex_destroy(&cxd224x_dev->read_mutex);
	kfree(cxd224x_dev);
err_exit:
#if defined(CONFIG_OF)
	if (platform_data)
		kfree(platform_data);
#endif
	return ret;
}

static int cxd224x_remove(struct i2c_client *client)
{
	struct cxd224x_dev *cxd224x_dev;

	cxd224x_dev = i2c_get_clientdata(client);

#ifdef CONFIG_NFC_CXD22XX_VEN
	cxd224x_power_ctrl(cxd224x_dev, POWER_CTL_OFF);
#endif /* CONFIG_NFC_CXD22XX_VEN */

#ifdef CONFIG_WAKELOCK
	wake_lock_destroy(&cxd224x_dev->wakelock);
	wake_lock_destroy(&cxd224x_dev->wakelock_lp);
#endif
	if (cxd224x_dev->gpio)
		mt_eint_registration(cxd224x_dev->gpio->irq_num,
			cxd224x_dev->gpio->irq_type, NULL, false);

	misc_deregister(&cxd224x_dev->cxd224x_device);
	/* Accessed after shutdown to become kernelpanic. */
	/* mutex_destroy(&cxd224x_dev->read_mutex); */
        if (cxd224x_dev->gpio) {
#if defined(CONFIG_OF)

                kfree(cxd224x_dev->gpio);
#endif
	}
	/* kfree(cxd224x_dev); */

	return 0;
}

static int cxd224x_shutdown(struct i2c_client *client)
{
	cxd224x_remove(client);

	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int cxd224x_suspend(struct device *dev)
{
        struct i2c_client *client = to_i2c_client(dev);
        struct cxd224x_dev *cxd224x_dev = i2c_get_clientdata(client);

	dev_dbg(dev, "== %s called", __func__);

	if (cxd224x_dev == NULL) {
		pr_err("%s : i2c_get_clientdata failed\n", __func__);
		return 0;
	}

#ifdef CONFIG_NFC_CXD22XX_VEN
	if (enable_ldo29_ctl == 1)
		cxd224x_power_ctrl(cxd224x_dev, POWER_CTL_OFF);
#endif /* CONFIG_NFC_CXD22XX_VEN */

	return 0;
}

static int cxd224x_resume(struct device *dev)
{
        struct i2c_client *client = to_i2c_client(dev);
        struct cxd224x_dev *cxd224x_dev = i2c_get_clientdata(client);

	dev_dbg(dev, "== %s called", __func__);

	if (cxd224x_dev == NULL) {
		pr_err("%s : i2c_get_clientdata failed\n", __func__);
		return -1;
	}

#ifdef CONFIG_NFC_CXD22XX_VEN
	if (enable_ldo29_ctl == 1)
		cxd224x_power_ctrl(cxd224x_dev, POWER_CTL_ON);
#endif /* CONFIG_NFC_CXD22XX_VEN */

	return 0;
}

static const struct dev_pm_ops cxd224x_pm_ops = {
	.suspend	= cxd224x_suspend,
	.resume		= cxd224x_resume,
};
#endif

static const struct i2c_device_id cxd224x_id[] = {
	{"cxd224x-i2c", 0},
	{}
};
MODULE_DEVICE_TABLE(i2c, cxd224x_id);

static struct i2c_driver cxd224x_driver = {
	.id_table = cxd224x_id,
	.probe = cxd224x_probe,
	.remove = cxd224x_remove,
	.shutdown = cxd224x_shutdown,
	.driver = {
		.owner = THIS_MODULE,
		.name = "cxd224x-i2c",
#ifdef CONFIG_PM
		.pm	= &cxd224x_pm_ops,
#endif
	},
};

/*
 * module load/unload record keeping
 */

static int __init cxd224x_dev_init(void)
{
	return i2c_add_driver(&cxd224x_driver);
}
module_init(cxd224x_dev_init);

static void __exit cxd224x_dev_exit(void)
{
	i2c_del_driver(&cxd224x_driver);
}
module_exit(cxd224x_dev_exit);

MODULE_AUTHOR("Sony");
MODULE_DESCRIPTION("NFC cxd224x driver");
MODULE_LICENSE("GPL");
