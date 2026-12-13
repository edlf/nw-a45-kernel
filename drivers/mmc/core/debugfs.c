/*
 * Copyright 2017 Sony Corporation
 */
/*
 * Debugfs support for hosts and cards
 *
 * Copyright (C) 2008 Atmel Corporation
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */
#include <linux/moduleparam.h>
#include <linux/export.h>
#include <linux/debugfs.h>
#include <linux/fs.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/stat.h>
#include <linux/fault-inject.h>

#include <linux/mmc/card.h>
#include <linux/mmc/host.h>
#include <linux/mmc/sd_misc.h>

#include "core.h"
#include "mmc_ops.h"

#ifdef CONFIG_FAIL_MMC_REQUEST

static DECLARE_FAULT_ATTR(fail_default_attr);
static char *fail_request;
module_param(fail_request, charp, 0);

#endif /* CONFIG_FAIL_MMC_REQUEST */

/* The debugfs functions are optimized away when CONFIG_DEBUG_FS isn't set. */
static int mmc_ios_show(struct seq_file *s, void *data)
{
	static const char *vdd_str[] = {
		[8]	= "2.0",
		[9]	= "2.1",
		[10]	= "2.2",
		[11]	= "2.3",
		[12]	= "2.4",
		[13]	= "2.5",
		[14]	= "2.6",
		[15]	= "2.7",
		[16]	= "2.8",
		[17]	= "2.9",
		[18]	= "3.0",
		[19]	= "3.1",
		[20]	= "3.2",
		[21]	= "3.3",
		[22]	= "3.4",
		[23]	= "3.5",
		[24]	= "3.6",
	};
	struct mmc_host	*host = s->private;
	struct mmc_ios	*ios = &host->ios;
	const char *str;

	seq_printf(s, "clock:\t\t%u Hz\n", ios->clock);
	if (host->actual_clock)
		seq_printf(s, "actual clock:\t%u Hz\n", host->actual_clock);
	seq_printf(s, "vdd:\t\t%u ", ios->vdd);
	if ((1 << ios->vdd) & MMC_VDD_165_195)
		seq_printf(s, "(1.65 - 1.95 V)\n");
	else if (ios->vdd < (ARRAY_SIZE(vdd_str) - 1)
			&& vdd_str[ios->vdd] && vdd_str[ios->vdd + 1])
		seq_printf(s, "(%s ~ %s V)\n", vdd_str[ios->vdd],
				vdd_str[ios->vdd + 1]);
	else
		seq_printf(s, "(invalid)\n");

	switch (ios->bus_mode) {
	case MMC_BUSMODE_OPENDRAIN:
		str = "open drain";
		break;
	case MMC_BUSMODE_PUSHPULL:
		str = "push-pull";
		break;
	default:
		str = "invalid";
		break;
	}
	seq_printf(s, "bus mode:\t%u (%s)\n", ios->bus_mode, str);

	switch (ios->chip_select) {
	case MMC_CS_DONTCARE:
		str = "don't care";
		break;
	case MMC_CS_HIGH:
		str = "active high";
		break;
	case MMC_CS_LOW:
		str = "active low";
		break;
	default:
		str = "invalid";
		break;
	}
	seq_printf(s, "chip select:\t%u (%s)\n", ios->chip_select, str);

	switch (ios->power_mode) {
	case MMC_POWER_OFF:
		str = "off";
		break;
	case MMC_POWER_UP:
		str = "up";
		break;
	case MMC_POWER_ON:
		str = "on";
		break;
	default:
		str = "invalid";
		break;
	}
	seq_printf(s, "power mode:\t%u (%s)\n", ios->power_mode, str);
	seq_printf(s, "bus width:\t%u (%u bits)\n",
			ios->bus_width, 1 << ios->bus_width);

	switch (ios->timing) {
	case MMC_TIMING_LEGACY:
		str = "legacy";
		break;
	case MMC_TIMING_MMC_HS:
		str = "mmc high-speed";
		break;
	case MMC_TIMING_SD_HS:
		str = "sd high-speed";
		break;
	case MMC_TIMING_UHS_SDR50:
		str = "sd uhs SDR50";
		break;
	case MMC_TIMING_UHS_SDR104:
		str = "sd uhs SDR104";
		break;
	case MMC_TIMING_UHS_DDR50:
		str = "sd uhs DDR50";
		break;
	case MMC_TIMING_MMC_HS200:
		str = "mmc high-speed SDR200";
		break;
#ifdef CONFIG_EMMC_50_FEATURE
	case MMC_TIMING_MMC_HS400:
		str = "mmc high-speed HS400(DDR200)";
		break;
#endif
	default:
		str = "invalid";
		break;
	}
	seq_printf(s, "timing spec:\t%u (%s)\n", ios->timing, str);

	switch (ios->signal_voltage) {
	case MMC_SIGNAL_VOLTAGE_330:
		str = "3.30 V";
		break;
	case MMC_SIGNAL_VOLTAGE_180:
		str = "1.80 V";
		break;
	case MMC_SIGNAL_VOLTAGE_120:
		str = "1.20 V";
		break;
	default:
		str = "invalid";
		break;
	}
	seq_printf(s, "signal voltage:\t%u (%s)\n", ios->chip_select, str);

	return 0;
}

static int mmc_ios_open(struct inode *inode, struct file *file)
{
	return single_open(file, mmc_ios_show, inode->i_private);
}

static const struct file_operations mmc_ios_fops = {
	.open		= mmc_ios_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= single_release,
};

static int mmc_clock_opt_get(void *data, u64 *val)
{
	struct mmc_host *host = data;

	*val = host->ios.clock;

	return 0;
}

static int mmc_clock_opt_set(void *data, u64 val)
{
	struct mmc_host *host = data;

	/* We need this check due to input value is u64 */
	if (val > host->f_max)
		return -EINVAL;

	mmc_claim_host(host);
	mmc_set_clock(host, (unsigned int) val);
	mmc_release_host(host);

	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(mmc_clock_fops, mmc_clock_opt_get, mmc_clock_opt_set,
	"%llu\n");

#ifdef CONFIG_ICX_MMC_SAMPLE_POINT_DEBUGFS
extern void msdc_get_resp_dly_pt(struct mmc_host *mmc, u32 *dly);
extern void msdc_get_data_dly_pt(struct mmc_host *mmc, u32 *dly);
extern void msdc_set_resp_dly_pt(struct mmc_host *mmc, u32 dly);
extern void msdc_set_data_dly_pt(struct mmc_host *mmc, u32 dly);
extern void msdc_get_map(struct mmc_host *mmc, u64 *resp_map, u64 *data_map);

static int mmc_spdump_show(struct seq_file *s, void *data)
{
	struct mmc_host	*host = s->private;
	u32 dly = 0;
	u64 resp_map = 0;
	u64 data_map = 0;

	mmc_claim_host(host);

	msdc_get_map(host, &resp_map, &data_map);

	msdc_get_resp_dly_pt(host, &dly);
	seq_printf(s, "RESP map[0x%llx]\n", resp_map);
	seq_printf(s, "RESP dly : %d\n", dly);

	msdc_get_data_dly_pt(host, &dly);
	seq_printf(s, "DATA map[0x%llx]\n", data_map);
	seq_printf(s, "DATA dly : %d\n", dly);

	mmc_release_host(host);
	return 0;
}

static int mmc_spdump_open(struct inode *inode, struct file *file)
{
	return single_open(file, mmc_spdump_show, inode->i_private);
}

static const struct file_operations mmc_spdump_fops = {
	.open		= mmc_spdump_open,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= single_release,
};


static int mmc_resp_sp_get(void *data, u64 *val)
{
	struct mmc_host *host = data;
	u32 dly = 0;

	mmc_claim_host(host);
	msdc_get_resp_dly_pt(host, &dly);
	mmc_release_host(host);

	*val = dly;
	return 0;
}

static int mmc_resp_sp_set(void *data, u64 val)
{
	struct mmc_host *host = data;

	mmc_claim_host(host);
	msdc_set_resp_dly_pt(host, val);
	mmc_release_host(host);

	return 0;
}

static int mmc_data_sp_get(void *data, u64 *val)
{
	struct mmc_host *host = data;
	u32 dly = 0;

	mmc_claim_host(host);
	msdc_get_data_dly_pt(host, &dly);
	mmc_release_host(host);

	*val = dly;
	return 0;
}

static int mmc_data_sp_set(void *data, u64 val)
{
	struct mmc_host *host = data;

	mmc_claim_host(host);
	msdc_set_data_dly_pt(host, val);
	mmc_release_host(host);

	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(mmc_resp_sp_fops, mmc_resp_sp_get, mmc_resp_sp_set,
	"0x%08llx\n");

DEFINE_SIMPLE_ATTRIBUTE(mmc_data_sp_fops, mmc_data_sp_get, mmc_data_sp_set,
	"0x%08llx\n");

#endif /*CONFIG_ICX_MMC_SAMPLE_POINT_DEBUGFS*/

void mmc_add_host_debugfs(struct mmc_host *host)
{
	struct dentry *root;

	root = debugfs_create_dir(mmc_hostname(host), NULL);
	if (IS_ERR(root))
		/* Don't complain -- debugfs just isn't enabled */
		return;
	if (!root)
		/* Complain -- debugfs is enabled, but it failed to
		 * create the directory. */
		goto err_root;

	host->debugfs_root = root;

	if (!debugfs_create_file("ios", S_IRUSR, root, host, &mmc_ios_fops))
		goto err_node;

	if (!debugfs_create_file("clock", S_IRUSR | S_IWUSR, root, host,
			&mmc_clock_fops))
		goto err_node;

#ifdef CONFIG_MMC_CLKGATE
	if (!debugfs_create_u32("clk_delay", (S_IRUSR | S_IWUSR),
				root, &host->clk_delay))
		goto err_node;
#endif
#ifdef CONFIG_ICX_MMC_SAMPLE_POINT_DEBUGFS
	if (!debugfs_create_file("spdump", S_IRUSR, root, host, &mmc_spdump_fops))
		goto err_node;

	if (!debugfs_create_file("resp_sp", S_IRUSR | S_IWUSR, root, host,
							&mmc_resp_sp_fops))
		goto err_node;

	if (!debugfs_create_file("data_sp", S_IRUSR | S_IWUSR, root, host,
							&mmc_data_sp_fops))
		goto err_node;
#endif /*CONFIG_ICX_MMC_SAMPLE_POINT_DEBUGFS*/
#ifdef CONFIG_FAIL_MMC_REQUEST
	if (fail_request)
		setup_fault_attr(&fail_default_attr, fail_request);
	host->fail_mmc_request = fail_default_attr;
	if (IS_ERR(fault_create_debugfs_attr("fail_mmc_request",
					     root,
					     &host->fail_mmc_request)))
		goto err_node;
#endif
	return;

err_node:
	debugfs_remove_recursive(root);
	host->debugfs_root = NULL;
err_root:
	dev_err(&host->class_dev, "failed to initialize debugfs\n");
}

void mmc_remove_host_debugfs(struct mmc_host *host)
{
	debugfs_remove_recursive(host->debugfs_root);
}

static int mmc_dbg_card_status_get(void *data, u64 *val)
{
	struct mmc_card	*card = data;
	u32		status;
	int		ret;

	mmc_claim_host(card->host);

	ret = mmc_send_status(data, &status);
	if (!ret)
		*val = status;

	mmc_release_host(card->host);

	return ret;
}
DEFINE_SIMPLE_ATTRIBUTE(mmc_dbg_card_status_fops, mmc_dbg_card_status_get,
		NULL, "%08llx\n");

#define EXT_CSD_STR_LEN 1025

static int mmc_ext_csd_open(struct inode *inode, struct file *filp)
{
	struct mmc_card *card = inode->i_private;
	char *buf;
	ssize_t n = 0;
	u8 *ext_csd;
	int err, i;

	buf = kmalloc(EXT_CSD_STR_LEN + 1, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;

	ext_csd = kmalloc(512, GFP_KERNEL);
	if (!ext_csd) {
		err = -ENOMEM;
		goto out_free;
	}

	mmc_claim_host(card->host);
	err = mmc_send_ext_csd(card, ext_csd);
	mmc_release_host(card->host);
	if (err)
		goto out_free;

	for (i = 0; i < 512; i++)
		n += sprintf(buf + n, "%02x", ext_csd[i]);
	n += sprintf(buf + n, "\n");
	BUG_ON(n != EXT_CSD_STR_LEN);

	filp->private_data = buf;
	kfree(ext_csd);
	return 0;

out_free:
	kfree(buf);
	kfree(ext_csd);
	return err;
}

static ssize_t mmc_ext_csd_read(struct file *filp, char __user *ubuf,
				size_t cnt, loff_t *ppos)
{
	char *buf = filp->private_data;

	return simple_read_from_buffer(ubuf, cnt, ppos,
				       buf, EXT_CSD_STR_LEN);
}

static int mmc_ext_csd_release(struct inode *inode, struct file *file)
{
	kfree(file->private_data);
	return 0;
}

static const struct file_operations mmc_dbg_ext_csd_fops = {
	.open		= mmc_ext_csd_open,
	.read		= mmc_ext_csd_read,
	.release	= mmc_ext_csd_release,
	.llseek		= default_llseek,
};

#ifdef CONFIG_ICX_MMC_BAD_BLOCK
#define BAD_BLOCK_STR_LEN 100
#define MMC_MICRON_MANFID 0x13
#define MMC_MICRON_BAD_BLOCK_COUNTERS 0x11

static int mmc_bad_block_micron(struct inode *inode, struct file *filp)
{
	struct mmc_card *card = inode->i_private;
	char *buf;
	ssize_t n = 0;
	u8 *bad_block;
	int err;

	buf = kmalloc(BAD_BLOCK_STR_LEN + 1, GFP_KERNEL);
	if (!buf)
		return -ENOMEM;

	bad_block = kmalloc(512, GFP_KERNEL);
	if (!bad_block) {
		err = -ENOMEM;
		goto out_free;
	}

	mmc_claim_host(card->host);
	err = mmc_gen_cmd(card, MMC_MICRON_BAD_BLOCK_COUNTERS, bad_block, 512);
	mmc_release_host(card->host);
	if (err)
		goto out_free;

	/* BAD BLOCK COUNTERS Response Data
	 * [0]: Initial bad block count (MSB)
	 * [1]: Initial bad block count (LSB)
	 * [2]: Run time bad block count (MSB)
	 * [3]: Run time bad block count (LSB)
	 * [4]: Remaining spare block count (MSB)
	 * [5]: Remaining spare block count (LSB)
	 * [511-6]: Don't care */
	n += snprintf(buf + n, BAD_BLOCK_STR_LEN - n,
		"Initial bad block count=%d\n",
		((bad_block[0] << 8) | bad_block[1]));
	n += snprintf(buf + n, BAD_BLOCK_STR_LEN - n,
		"Run time bad block count=%d\n",
		((bad_block[2] << 8) | bad_block[3]));
	n += snprintf(buf + n, BAD_BLOCK_STR_LEN - n,
		"Remaining spare block count=%d\n",
		((bad_block[4] << 8) | bad_block[5]));

	filp->private_data = buf;
	kfree(bad_block);
	return 0;

out_free:
	kfree(buf);
	kfree(bad_block);
	return err;
}

static int mmc_bad_block_open(struct inode *inode, struct file *filp)
{
	struct mmc_card *card = inode->i_private;

	if (card->cid.manfid == MMC_MICRON_MANFID)
		return mmc_bad_block_micron(inode, filp);

	return -ENODEV;
}

static ssize_t mmc_bad_block_read(struct file *filp, char __user *ubuf,
				size_t cnt, loff_t *ppos)
{
	char *buf = filp->private_data;
	size_t len = strnlen(buf, BAD_BLOCK_STR_LEN);

	return simple_read_from_buffer(ubuf, cnt, ppos, buf, len);
}

static int mmc_bad_block_release(struct inode *inode, struct file *filp)
{
	kfree(filp->private_data);
	return 0;
}

static const struct file_operations mmc_dbg_bad_block_fops = {
	.open		= mmc_bad_block_open,
	.read		= mmc_bad_block_read,
	.release	= mmc_bad_block_release,
	.llseek		= default_llseek,
};
#endif /*CONFIG_ICX_MMC_BAD_BLOCK*/

#ifdef CONFIG_ICX_MMC_EXTCSD_EXTENSION
static int mmc_get_extcsd_single(struct mmc_card *card, int idx, u8 *val)
{
	u8 *ext_csd;
	int err;

	if (!val)
		return -EIO;

	ext_csd = kmalloc(512, GFP_KERNEL);
	if (!ext_csd)
		return -ENOMEM;

	mmc_claim_host(card->host);
	err = mmc_send_ext_csd(card, ext_csd);
	mmc_release_host(card->host);
	if (err)
		goto out;
	*val = *(ext_csd + idx);

out:
	kfree(ext_csd);
	return err;
}

static int mmc_set_extcsd_single(struct mmc_card *card, int idx, u8 val)
{
	int err;

	mmc_claim_host(card->host);
#ifdef CONFIG_MMC_MULTIPLE_CARDS
	err = mmc_select_card(card);
	if (err)
		goto out;
#endif
	err = mmc_switch(card, EXT_CSD_CMD_SET_NORMAL,
			idx, val, card->ext_csd.generic_cmd6_time);
	if (err)
		goto out;

out:
	mmc_release_host(card->host);
	return err;
}

#define EXT_CSD_PARTITION_CONFIG	179	/* R/W */
#define EXT_CSD_BOOT_NONE		0x00
#define EXT_CSD_BOOT_PARTITION_1	0x48
#define EXT_CSD_BOOT_PARTITION_2	0x50
extern int msdc_reinit_emmc(struct mmc_host *mmc);

static int mmc_boot_config_set(void *data, u64 val)
{
	struct mmc_card	*card = data;
	struct mmc_host *host = card->host;
	int err;
	u8 ecd;

	if (val == 0ULL)
		ecd = EXT_CSD_BOOT_NONE;
	else if (val == 1ULL && card->rca == 1)
		ecd = EXT_CSD_BOOT_PARTITION_1;
	else if (val == 2ULL && card->rca == 1)
		ecd = EXT_CSD_BOOT_PARTITION_2;
	else if (val == 99ULL) {
		ecd = EXT_CSD_BOOT_NONE;
		pr_warn("[boot_config] rescue mode start\n");
		mmc_claim_host(host);
		err = msdc_reinit_emmc(host);
		mmc_release_host(host);
		if (err) {
			pr_warn("[boot_config] mmc reinit error(%d)\n", err);
			return err;
		}
	} else {
		pr_warn("[boot_config] argment(%llu) error\n", val);
		return -EIO;
	}

	err = mmc_set_extcsd_single(card, EXT_CSD_PARTITION_CONFIG, ecd);
	if (err) {
		pr_warn("[boot_config] write(0x%x) error(%d)\n", ecd, err);
		return err;
	}
	pr_warn("[boot_config] set(0x%x) ok\n", ecd);
	return 0;
}

static int mmc_boot_config_get(void *data, u64 *val)
{
	struct mmc_card	*card = data;
	int err;
	u8 ecd;

	err = mmc_get_extcsd_single(card, EXT_CSD_PARTITION_CONFIG, &ecd);
	if (err)
		return err;

	*val = (u64)ecd;
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(mmc_boot_config_fops,
			mmc_boot_config_get, mmc_boot_config_set, "%.2llx\n");

static int mmc_rst_n_en_set(void *data, u64 val)
{
	struct mmc_card	*card = data;
	int err;

	if (val != 1ULL) {
		pr_warn("[rst_n_en] argment(%llu) error\n", val);
		return -EIO;
	}

	err = mmc_set_extcsd_single(card, EXT_CSD_RST_N_FUNCTION, 0x01);
	if (err) {
		pr_warn("[rst_n_en] write(0x1) error(%d)\n", err);
		return err;
	}
	pr_warn("[rst_n_en] set(0x1) ok\n");
	return 0;
}

static int mmc_rst_n_en_get(void *data, u64 *val)
{
	struct mmc_card	*card = data;
	int err;
	u8 ecd;

	err = mmc_get_extcsd_single(card, EXT_CSD_RST_N_FUNCTION, &ecd);
	if (err)
		return err;

	*val = (u64)ecd;
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(mmc_rst_n_en_fops, mmc_rst_n_en_get, mmc_rst_n_en_set,
			"%.2llx\n");

static int mmc_bkops_en_set(void *data, u64 val)
{
	struct mmc_card	*card = data;
	int err;
	u8 ecd;

	if (val != 1ULL && val != 3ULL) {
		pr_warn("[bkops_en] argment(%llu) error\n", val);
		return -EIO;
	}

	ecd = (u8)(val & 0xFF);
	err = mmc_set_extcsd_single(card, EXT_CSD_BKOPS_EN, ecd);
	if (err) {
		pr_warn("[bkops_en] write error(%d)\n", err);
		return err;
	}
	pr_warn("[bkops_en] set(0x%x) ok\n", ecd);
	return 0;
}

static int mmc_bkops_en_get(void *data, u64 *val)
{
	struct mmc_card	*card = data;
	int err;
	u8 ecd;

	err = mmc_get_extcsd_single(card, EXT_CSD_BKOPS_EN, &ecd);
	if (err)
		return err;

	*val = (u64)ecd;
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(mmc_bkops_en_fops, mmc_bkops_en_get, mmc_bkops_en_set,
			"%.2llx\n");

#define EXT_CSD_ENHANCED_SIZE_MULTI_2	140
#define EXT_CSD_ENHANCED_SIZE_MULTI_1	141
#define EXT_CSD_ENHANCED_SIZE_MULTI_0	142
#define EXT_CSD_ENHANCED_ATTRIBUTE	156
#define EXT_CSD_PARTITION_COMPLETE	155

static int mmc_enhanced_set(void *data, u64 val)
{
	struct mmc_card	*card = data;
	u8 ecd0, ecd1, ecd2;
	int err;

	ecd0 = (u8)(val & 0xff);
	ecd1 = (u8)((val >> 8) & 0xff);
	ecd2 = (u8)((val >> 16) & 0xff);

	err = mmc_set_extcsd_single(card, EXT_CSD_ENHANCED_SIZE_MULTI_2, ecd2);
	if (err) {
		pr_warn("[enhanced] write(ENH_SIZE_MULTI_2=0x%x) error(%d)\n",
			ecd2, err);
		return err;
	}
	err = mmc_set_extcsd_single(card, EXT_CSD_ENHANCED_SIZE_MULTI_1, ecd1);
	if (err) {
		pr_warn("[enhanced] write(ENH_SIZE_MULTI_1=0x%x) error(%d)\n",
			ecd1, err);
		return err;
	}
	err = mmc_set_extcsd_single(card, EXT_CSD_ENHANCED_SIZE_MULTI_0, ecd0);
	if (err) {
		pr_warn("[enhanced] write(ENH_SIZE_MULTI_0=0x%x) error(%d)\n",
			ecd0, err);
		return err;
	}
	err = mmc_set_extcsd_single(card, EXT_CSD_ENHANCED_ATTRIBUTE, 1);
	if (err) {
		pr_warn("[enhanced] write(ENH_ATTRIBUTE=0x1) error(%d)\n",
			err);
		return err;
	}
	err = mmc_set_extcsd_single(card, EXT_CSD_PARTITION_COMPLETE, 1);
	if (err) {
		pr_warn("[enhanced] write(PARTITION_COMPLETE=0x1) error(%d)\n",
			err);
		return err;
	}

	pr_warn("[enhanced] set(%02x%02x%02x) ok\n", ecd2, ecd1, ecd0);
	return 0;
}

static int mmc_enhanced_get(void *data, u64 *val)
{
	struct mmc_card	*card = data;
	int err;
	u8 ecd0, ecd1, ecd2;

	err = mmc_get_extcsd_single(card, EXT_CSD_ENHANCED_SIZE_MULTI_2, &ecd2);
	if (err)
		return err;
	err = mmc_get_extcsd_single(card, EXT_CSD_ENHANCED_SIZE_MULTI_1, &ecd1);
	if (err)
		return err;
	err = mmc_get_extcsd_single(card, EXT_CSD_ENHANCED_SIZE_MULTI_0, &ecd0);
	if (err)
		return err;

	*val = (u64)ecd0 + ((u64)ecd1 << 8) + ((u64)ecd2 << 16);
	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(mmc_enhanced_fops, mmc_enhanced_get, mmc_enhanced_set,
			"%.6llx\n");
#endif /*CONFIG_ICX_MMC_EXTCSD_EXTENSION*/

void mmc_add_card_debugfs(struct mmc_card *card)
{
	struct mmc_host	*host = card->host;
	struct dentry	*root;

	if (!host->debugfs_root)
		return;

	root = debugfs_create_dir(mmc_card_id(card), host->debugfs_root);
	if (IS_ERR(root))
		/* Don't complain -- debugfs just isn't enabled */
		return;
	if (!root)
		/* Complain -- debugfs is enabled, but it failed to
		 * create the directory. */
		goto err;

	card->debugfs_root = root;

	if (!debugfs_create_x32("state", S_IRUSR, root, &card->state))
		goto err;

	if (mmc_card_mmc(card) || mmc_card_sd(card))
		if (!debugfs_create_file("status", S_IRUSR, root, card,
					&mmc_dbg_card_status_fops))
			goto err;

	if (mmc_card_mmc(card))
		if (!debugfs_create_file("ext_csd", S_IRUSR, root, card,
					&mmc_dbg_ext_csd_fops))
			goto err;
//#ifdef CONFIG_MMC_FFU
#if 0
	if (mmc_card_mmc(card))
		if (!debugfs_create_file("ffu", S_IRUSR, root, card,
					&mmc_dbg_ffu_fops))
			goto err;
#endif
#ifdef CONFIG_ICX_MMC_EXTCSD_EXTENSION
	if (mmc_card_mmc(card))
		if (!debugfs_create_file("boot_config", S_IRUSR | S_IWUSR,
					root, card, &mmc_boot_config_fops))
			goto err;
	if (mmc_card_mmc(card))
		if (!debugfs_create_file("rst_n_en", S_IRUSR | S_IWUSR,
					root, card, &mmc_rst_n_en_fops))
			goto err;
	if (mmc_card_mmc(card))
		if (!debugfs_create_file("bkops_en", S_IRUSR | S_IWUSR,
					root, card, &mmc_bkops_en_fops))
			goto err;
	if (mmc_card_mmc(card))
		if (!debugfs_create_file("enhanced", S_IRUSR | S_IWUSR,
					root, card, &mmc_enhanced_fops))
			goto err;
#endif /*CONFIG_ICX_MMC_EXTCSD_EXTENSION*/
#ifdef CONFIG_ICX_MMC_BAD_BLOCK
	if (mmc_card_mmc(card))
		if (!debugfs_create_file("bad_block", S_IRUSR, root, card,
					&mmc_dbg_bad_block_fops))
			goto err;
#endif /*CONFIG_ICX_MMC_BAD_BLOCK*/
	return;

err:
	debugfs_remove_recursive(root);
	card->debugfs_root = NULL;
	dev_err(&card->dev, "failed to initialize debugfs\n");
}

void mmc_remove_card_debugfs(struct mmc_card *card)
{
	debugfs_remove_recursive(card->debugfs_root);
}
