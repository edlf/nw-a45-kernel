/*
 * Copyright 2018 Sony Corporation
 */
/*
 * Copyright (C) 2017 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#include "msdc_tune.h"
#include "msdc_debug.h"
#include <linux/slab.h>
#include <mach/dma.h>
#include <mach/devs.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/spinlock.h>

#define MSDC_TUNING_INACCURACY         (12) /* scan result may find xxxxooxxx */
#define PAD_DELAY_MAX	32 /* PAD delay cells */
#define RESULT_OK		0
#define RESULT_FAIL		1
#define RESULT_UNSUP_HOST	2
#define RESULT_UNSUP_CARD	3

struct BOUND_INFO {
	unsigned int Bound_Start;
	unsigned int Bound_End;
	unsigned int Bound_width;
	bool is_fullbound;
};

#define BD_MAX_CNT 4	/* Max Allowed Boundary Number */
struct MSDC_SCAN_RES {
	/* Bound info record, currently only allow max to 2 bounds exist,
	 * but in extreme case, may have 4 bounds
	 */
	struct BOUND_INFO bd_info[BD_MAX_CNT];
	/* Bound cnt record, must be in rang [0,3] */
	unsigned int bd_cnt;
	/* Full boundary cnt record */
	unsigned int fbd_cnt;
};

struct MSDC_REF_INFO {
	/*info of scan window*/
	struct MSDC_SCAN_RES scan_info;
	/* optimised dly cnt sel */
	unsigned int opt_dly_cnt;
};

enum {
	RD_SCAN_NONE,
	RD_SCAN_PAD_BOUND_S,
	RD_SCAN_PAD_BOUND_E,
	RD_SCAN_PAD_MARGIN,
};

void msdc_adjust_paddly(struct msdc_host *host, unsigned int value, TUNE_TYPE type)
{
	u32 base = host->base;
	unsigned int uCfgL = 0;
	unsigned int uCfgLSel = 0;
	unsigned int uCfgH = 0;
	unsigned int uCfgHSel = 0;
	unsigned int dly_cnt = value;

	uCfgL = (dly_cnt >= 31) ? (31) : dly_cnt;
	uCfgH = (dly_cnt > 31) ? (dly_cnt - 31) : 0;

	uCfgLSel = (uCfgL > 0) ? 1 : 0;
	uCfgHSel = (uCfgH > 0) ? 1 : 0;
	switch (type) {
	case TUNE_DATA:
		sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATRRDLY, uCfgL);
		sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_DATRRDLYSEL, uCfgLSel);
		sdr_set_field(MSDC_PAD_TUNE1, MSDC_PAD_TUNE1_DATRRDLY2, uCfgH);
		sdr_set_field(MSDC_PAD_TUNE1, MSDC_PAD_TUNE1_DATRDLY2SEL, uCfgHSel);
		break;
	case TUNE_CMD:
		sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLY, uCfgL);
		sdr_set_field(MSDC_PAD_TUNE, MSDC_PAD_TUNE_CMDRDLYSEL, uCfgLSel);
		sdr_set_field(MSDC_PAD_TUNE1, MSDC_PAD_TUNE1_CMDRDLY2, uCfgH);
		sdr_set_field(MSDC_PAD_TUNE1, MSDC_PAD_TUNE1_CMDRDLY2SEL, uCfgHSel);
		break;
	default:
		break;
	}
}

/* =====================================================
 * =========== hs200 find best sample point ============
 * =====================================================
 */
static int msdc_check_scan_res64(u64 rawdat, struct MSDC_SCAN_RES *scan_res, unsigned int bd_filter)
{
	unsigned int bit;
	struct BOUND_INFO *pBD = (struct BOUND_INFO *)scan_res->bd_info;
	unsigned int RawScanSta = RD_SCAN_NONE;

	for (bit = 0; bit < 63; bit++) {
		if (rawdat & (1LL << bit)) {
			switch (RawScanSta) {
			case RD_SCAN_NONE:
				RawScanSta = RD_SCAN_PAD_BOUND_S;
				pBD->Bound_Start = 0;
				pBD->Bound_width = 1;
				scan_res->bd_cnt += 1;
				break;
			case RD_SCAN_PAD_MARGIN:
				RawScanSta = RD_SCAN_PAD_BOUND_S;
				pBD->Bound_Start = bit;
				pBD->Bound_width = 1;
				scan_res->bd_cnt += 1;
				break;
			case RD_SCAN_PAD_BOUND_E:
				if ((bit - pBD->Bound_End) <= bd_filter) {
					pr_debug("Msdc try to filter the holes on raw data\n");
					RawScanSta = RD_SCAN_PAD_BOUND_S;

					pBD->Bound_width += (bit - pBD->Bound_End);
					pBD->Bound_End = 0;

					/* update full bound info */
					if (pBD->is_fullbound) {
						pBD->is_fullbound = 0;
						scan_res->fbd_cnt -= 1;
					}
				} else {
					/* No filter Check and Get the next boundary information */
					RawScanSta = RD_SCAN_PAD_BOUND_S;
					pBD++;
					pBD->Bound_Start = bit;
					pBD->Bound_width = 1;
					scan_res->bd_cnt += 1;
					if (scan_res->bd_cnt > BD_MAX_CNT) {
						pr_debug("MSDC WARN: more than %d Boundary Exist\n",
						     BD_MAX_CNT);
						return 0;
					}
				}
				break;
			case RD_SCAN_PAD_BOUND_S:
				pBD->Bound_width++;
				break;
			default:
				break;
			}
		} else {
			switch (RawScanSta) {
			case RD_SCAN_NONE:
				RawScanSta = RD_SCAN_PAD_MARGIN;
				break;
			case RD_SCAN_PAD_BOUND_S:
				RawScanSta = RD_SCAN_PAD_BOUND_E;
				pBD->Bound_End = bit - 1;
				/* update full bound info */
				if (pBD->Bound_Start > 0) {
					pBD->is_fullbound = 1;
					scan_res->fbd_cnt += 1;
				}
				break;
			case RD_SCAN_PAD_MARGIN:
			case RD_SCAN_PAD_BOUND_E:
			default:
				break;
			}
		}
	}
	if ((pBD->Bound_End == 0) && (pBD->Bound_width != 0))
		pBD->Bound_End = pBD->Bound_Start + pBD->Bound_width - 1;
	return 0;
}

static int msdc_pad_dly_sel(struct MSDC_REF_INFO *pInfo)
{
	struct MSDC_SCAN_RES *pBdInfo_R = NULL; /* scan result @ rising edge */
	struct BOUND_INFO *pBdPrev = NULL; /* Save the first boundary info for calc optimised dly count */
	struct BOUND_INFO *pBdNext = NULL; /* Save the second boundary info for calc optimised dly count */
	unsigned int FBound_Cnt_R = 0;	/* Full Boundary count */
	unsigned int Bound_Cnt_R = 0;
	int uDlySel_R = 0;
	unsigned int ret = 0;

	pBdInfo_R = &(pInfo->scan_info);
	FBound_Cnt_R = pBdInfo_R->fbd_cnt;
	Bound_Cnt_R = pBdInfo_R->bd_cnt;

	/*
	* oooooooooooooooooo rising has no fail bound
	*/
	if (pBdInfo_R->bd_cnt == 0) {
		pr_debug("Msdc Warn: can not find boundary both edge\n");
		pInfo->opt_dly_cnt = 31;
		return ret;
	}
	/*
	* xxxxxxxxxxxxxxxxxxxx rising only has one boundary,but all fail
	*/
	if ((pBdInfo_R->bd_cnt == 1)
		&& (pBdInfo_R->bd_info[0].Bound_Start == 0)
		&& (pBdInfo_R->bd_info[0].Bound_End == 62)) {
		pr_debug("Msdc Err: can not find pass window both edge\n");
		return -1;
	}

	switch (FBound_Cnt_R) {
	case 4:
	case 3:
		pr_debug("Msdc Warning: Too Many Full boundary count:%d\n", FBound_Cnt_R);
	case 2:	/* mode_1 : 2 full boudary */
		pBdPrev = &(pBdInfo_R->bd_info[0]);
		pBdNext = &(pBdInfo_R->bd_info[1]);
		uDlySel_R = (pBdPrev->Bound_End + pBdNext->Bound_Start) / 2;
		break;
	case 1:	/* rising edge find one full boundary */
		if (Bound_Cnt_R > 1) {
			/* mode_2: 1 full boundary and boundary count > 1 */
			pBdPrev = &(pBdInfo_R->bd_info[0]);
			pBdNext = &(pBdInfo_R->bd_info[1]);
			uDlySel_R = (pBdNext->Bound_Start + pBdPrev->Bound_End) / 2;
		} else {
			pBdPrev = &(pBdInfo_R->bd_info[0]);
			if (pBdPrev->Bound_Start >= (62 - pBdPrev->Bound_End))
				uDlySel_R = pBdPrev->Bound_Start / 2;
			else
				uDlySel_R = (63 + pBdPrev->Bound_End) / 2;

		}
		break;
	case 0:	/* rising edge cannot find full boudary */
		if (Bound_Cnt_R == 2) {
			pBdPrev = &(pBdInfo_R->bd_info[0]);
			pBdNext = &(pBdInfo_R->bd_info[1]);
			uDlySel_R = (pBdNext->Bound_Start + pBdPrev->Bound_End) / 2;
		} else if (Bound_Cnt_R == 1) {
			pBdPrev = &(pBdInfo_R->bd_info[0]);
			if (pBdPrev->Bound_Start == 0)
				uDlySel_R = (63 + pBdPrev->Bound_End) / 2;
			else
				uDlySel_R = pBdPrev->Bound_Start / 2;
		} else if (Bound_Cnt_R == 0) { /* Rising Edge No Boundary found */
			uDlySel_R = 31;
		}
		break;
	default:
		/* warning if boundary count > 4 (from current hw design, this case cannot happen) */
		return -1;
	}
	pInfo->opt_dly_cnt = uDlySel_R;
	return ret;
}

unsigned int find_best_dly_point(u64 rise_window)
{
	u64 RawData64 = 0LL;
	struct MSDC_REF_INFO uCmdDatInfo;
	struct MSDC_SCAN_RES *pBdInfo;
	u32 final_point = 0xff;

	memset(&uCmdDatInfo, 0, sizeof(struct MSDC_REF_INFO));
	RawData64 = rise_window;
	pBdInfo = (struct MSDC_SCAN_RES *)&(uCmdDatInfo.scan_info);
	if (msdc_check_scan_res64(RawData64, pBdInfo, MSDC_TUNING_INACCURACY) != 0)
		return 0xff;

	if (msdc_pad_dly_sel(&uCmdDatInfo) == 0) {
		final_point = uCmdDatInfo.opt_dly_cnt;
	} else {
		pr_debug("Msdc Err===========Analysis Failed!!============\n");
		return 0xff;
	}
	return final_point;
}

/* =====================================================
 * ================== hs400 ds tune ====================
 * =====================================================
 */
static u32 test_delay_bit(u32 delay, u32 bit)
{
	bit %= PAD_DELAY_MAX;
	return delay & (1 << bit);
}

static int get_delay_len(u32 delay, u32 start_bit)
{
	int i;

	for (i = 0; i < (PAD_DELAY_MAX - start_bit); i++) {
		if (test_delay_bit(delay, start_bit + i) == 0)
			return i;
	}
	return PAD_DELAY_MAX - start_bit;
}

static u32 get_final_delay(struct msdc_host *host, u32 delay)
{
	int start = 0, len = 0;
	int start_final = 0, len_final = 0;
	u8 final_phase = 0xff;

	if (delay == 0) {
		MSDC_ERR_PRINT(MSDC_ERROR,"phase error: [map:%x]\n", delay);
		return final_phase;
	}

	while (start < PAD_DELAY_MAX) {
		len = get_delay_len(delay, start);
		if (len_final < len) {
			start_final = start;
			len_final = len;
		}
		start += len ? len : 1;
		if (len >= 8 && start_final < 4)
			break;
	}

	/* The rule is that to find the smallest delay cell */
	if (start_final == 0)
		final_phase = (start_final + len_final / 3) % PAD_DELAY_MAX;
	else
		final_phase = (start_final + len_final / 2) % PAD_DELAY_MAX;
	MSDC_ERR_PRINT(MSDC_INFO,"phase: [map:%x] [maxlen:%d] [final:%d]\n",
		delay, len_final, final_phase);

	return final_phase;
}

static void mmc_test_prepare_mrq(struct mmc_card *card,
	struct mmc_request *mrq, struct scatterlist *sg, unsigned sg_len,
	unsigned dev_addr, unsigned blocks, unsigned blksz, int write)
{
	WARN_ON(!mrq || !mrq->cmd || !mrq->data || !mrq->stop);

	if (blocks > 1) {
		mrq->cmd->opcode = write ?
			MMC_WRITE_MULTIPLE_BLOCK : MMC_READ_MULTIPLE_BLOCK;
	} else {
		mrq->cmd->opcode = write ?
			MMC_WRITE_BLOCK : MMC_READ_SINGLE_BLOCK;
	}

	mrq->cmd->arg = dev_addr;
	if (!mmc_card_blockaddr(card))
		mrq->cmd->arg <<= 9;

	mrq->cmd->flags = MMC_RSP_R1 | MMC_CMD_ADTC;

	if (blocks == 1)
		mrq->stop = NULL;
	else {
		mrq->stop->opcode = MMC_STOP_TRANSMISSION;
		mrq->stop->arg = 0;
		mrq->stop->flags = MMC_RSP_R1B | MMC_CMD_AC;
	}

	mrq->data->blksz = blksz;
	mrq->data->blocks = blocks;
	mrq->data->flags = write ? MMC_DATA_WRITE : MMC_DATA_READ;
	mrq->data->sg = sg;
	mrq->data->sg_len = sg_len;

	mmc_set_data_timeout(mrq->data, card);
}

static int mmc_test_busy(struct mmc_command *cmd)
{
	return !(cmd->resp[0] & R1_READY_FOR_DATA) ||
		(R1_CURRENT_STATE(cmd->resp[0]) == R1_STATE_PRG);
}

static int mmc_test_wait_busy(struct mmc_card *card)
{
	int ret, busy;
	struct mmc_command cmd = {0};

	busy = 0;
	do {
		memset(&cmd, 0, sizeof(struct mmc_command));

		cmd.opcode = MMC_SEND_STATUS;
		cmd.arg = card->rca << 16;
		cmd.flags = MMC_RSP_R1 | MMC_CMD_AC;

		ret = mmc_wait_for_cmd(card->host, &cmd, 0);
		if (ret)
			break;

		if (!busy && mmc_test_busy(&cmd)) {
			busy = 1;
			if (card->host->caps & MMC_CAP_WAIT_WHILE_BUSY)
				MSDC_ERR_PRINT(MSDC_INFO,"Warning: Host not wait for busy state\n");
		}
	} while (mmc_test_busy(&cmd));

	return ret;
}

static int mmc_test_check_result(struct mmc_card *card,
				 struct mmc_request *mrq)
{
	int ret;

	WARN_ON(!mrq || !mrq->cmd || !mrq->data);

	ret = 0;

	if (!ret && mrq->cmd->error)
		ret = mrq->cmd->error;
	if (!ret && mrq->data->error)
		ret = mrq->data->error;
	if (!ret && mrq->stop && mrq->stop->error)
		ret = mrq->stop->error;
	if (!ret && mrq->data->bytes_xfered !=
		mrq->data->blocks * mrq->data->blksz)
		ret = RESULT_FAIL;

	if (ret == -EINVAL)
		ret = RESULT_UNSUP_HOST;

	return ret;
}

static int mmc_test_simple_transfer(struct mmc_card *card,
	struct scatterlist *sg, unsigned sg_len, unsigned dev_addr,
	unsigned blocks, unsigned blksz, int write)
{
	struct mmc_request mrq = {0};
	struct mmc_command cmd = {0};
	struct mmc_command stop = {0};
	struct mmc_data data = {0};

	mrq.cmd = &cmd;
	mrq.data = &data;
	mrq.stop = &stop;
	mmc_test_prepare_mrq(card, &mrq, sg, sg_len, dev_addr,
		blocks, blksz, write);

	mmc_wait_for_req(card->host, &mrq);

	mmc_test_wait_busy(card);

	return mmc_test_check_result(card, &mrq);
}

int mmc_test_hs400_tune(struct mmc_card *card)
{
	int ret = 0;
	struct scatterlist sg;
	struct msdc_host *host = mmc_priv(card->host);
	int i, j;
	u32 base = host->base;
	u32 result = 0;
	u64 cmd_result = 0;
	u32 final_cmd;
	u32 status;
	u32 final_dly1;
	u32 final_dly3;
	u8 *data_buf;
	int repeat = 3;

	host->cmd_tune_flag = true;
	card->hs400_tune_cmd_flag = true;
	for (i = 0; i < 63; i++) {
		msdc_adjust_paddly(host, i, TUNE_CMD);
		for (j = 0; j < repeat; j++) {
			ret = mmc_send_status(card, &status);
			if (!ret){
				cmd_result &= (u64)(~(1LL << i));
			}
			else{
				cmd_result |= (u64)(1LL << i);
				break;
			}
		}
	}
	card->hs400_tune_cmd_flag = false;
	host->cmd_tune_flag = false;
	final_cmd = find_best_dly_point(cmd_result);
	MSDC_ERR_PRINT(MSDC_ERROR,"Result of HS400 CMD Tune: %016llx,result=%d\n", cmd_result,final_cmd);
	if (final_cmd == 0xff) {
		MSDC_ERR_PRINT(MSDC_ERROR,"Failed to get CMD delay!\n");
		return 0;
	}
	msdc_adjust_paddly(host, final_cmd, TUNE_CMD);

	data_buf = kzalloc(512, GFP_KERNEL);
	if (!data_buf)
		return -ENOMEM;

	ret = mmc_set_blocklen(card, 512);
	if (ret)
	{
		kfree(data_buf);
		return ret;
	}

	sg_init_one(&sg, data_buf, 512);

	host->ds_tune_flag = true;
	result = 0;
	for (i = 0; i < 32; i++) {
		sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, i);
		ret = mmc_test_simple_transfer(card, &sg, 1, 0, 1, 512, 0);
		if (!ret)
			result |= (1 << i);
	}
	final_dly1 = get_final_delay(host, result);
	MSDC_ERR_PRINT(MSDC_ERROR,"Result of HS400 DS tune DLY1: %x,result=%d\n", result,final_dly1);
	if (final_dly1 == 0xff) {
		MSDC_ERR_PRINT(MSDC_ERROR,"Failed to get DLY1 delay!\n");
		goto done;
	}
	sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY1, final_dly1);
	result = 0;
	for (i = 0; i < 32; i++) {
		sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, i);
		ret = mmc_test_simple_transfer(card, &sg, 1, 0, 1, 512, 0);
		if (!ret)
			result |= (1 << i);
	}
	final_dly3 = get_final_delay(host, result);
	MSDC_ERR_PRINT(MSDC_ERROR,"Result of HS400 DS tune DLY3: %x,result=%d\n", result,final_dly3);
	if (final_dly3 == 0xff) {
		MSDC_ERR_PRINT(MSDC_ERROR,"Failed to get DLY3 delay!\n");
		goto done;
	}
	ret = 0;
	sdr_set_field(EMMC50_PAD_DS_TUNE, MSDC_EMMC50_PAD_DS_TUNE_DLY3, final_dly3);

done:
	kfree(data_buf);
	host->ds_tune_flag = false;
	return 0;
}
