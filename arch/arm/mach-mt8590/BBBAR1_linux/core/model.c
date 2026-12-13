/*
 * model.c - Initialize model dependent kernel driver settings
 *
 * Copyright 2017 Sony Coporation
*/

#include <linux/spi/spi.h>
#include <mach/mt_spi.h>
#include <linux/spi/lc89075wa_dir.h>

static struct mt_chip_conf spi1_board_chip_conf = {
	.setuptime = 50,
	.holdtime = 50,
	.high_time = 25,
	.low_time = 25,
	.cs_idletime = 50,
	.ulthgh_thrsh = 50,

	.cpol = 1,
	.cpha = 1,

	.rx_mlsb = 1,
	.tx_mlsb = 1,

	.tx_endian = 0,
	.rx_endian = 0,

	.com_mod = FIFO_TRANSFER,
	.pause = 0,
	.finish_intr = 1,
	.deassert = 0,
	.ulthigh = 0,
	.tckdly = 0,
};

static uint8_t lc89075wa_dir_register_initial_values[] = {
	0x30,   /* ADC power down */
	0x00,   /* activate sound detection, output pin polality */
	0x82,   /* enable NPCMF pin, ADC clock=48kHz  ADC Master clk=512fs*/
	0x0C,   /* set MPIO[4:1] pins = 0 */
	0x02,   /* MUTEB pin output H when active */
	0x00,   /* activate I2S pin outputs */
	0x08,   /* keeps ERRF=0 (disable mute from ERRF) */
	0x00,   /* threshold level of sound detection=-60dBFS */

	0x00,   /* set ADC analog gain=0dB */
	0x00,   /* set ADC output digital attenuator=0.00dB */
	0x00,   /* set PLL clock multiplying rate to create master clock
		   (source,rate)=(48kHz,512fs),96kHz,265fs),(192kHz,128fs) */
	0x1F,   /* choose RXIN2(SPDIF opt), set RXOUT pin = L */
	0x0F,   /* set MPOUT pin = L */
	0x00,   /* set error flag properties(activate error flag, activate
		   non PCM flag, activate Fs changes) */
	0x3F    /* aseert INTB pin when EMPHA,PCRNW,UNPCM,CSRNW,FSCHG,ERROR */
};

static struct lc89075wa_dir_platform_data lc89075wa_dir_pfdata = {
	.reg_init_value = lc89075wa_dir_register_initial_values,
};

static struct spi_board_info spi1_board_info[] __initdata = {
	{
		.modalias        = "spi_lc89075wa_dir",
		.max_speed_hz    = 1000 * 1000,
		.bus_num         = 1,
		.chip_select     = 0,
		.mode            = SPI_MODE_3,
		.controller_data = &spi1_board_chip_conf,
		.platform_data   = &lc89075wa_dir_pfdata,
	}
};


static int __init model_init(void)
{
	spi_register_board_info(spi1_board_info, ARRAY_SIZE(spi1_board_info));
	return 0;
}

arch_initcall(model_init);
