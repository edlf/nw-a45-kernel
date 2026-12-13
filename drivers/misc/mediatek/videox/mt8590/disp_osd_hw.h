#ifndef __DISP_OSD_HW__
#define __DISP_OSD_HW__
#include <generated/autoconf.h>
#include <linux/mm.h>
#include <linux/init.h>
#include <linux/fb.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/dma-mapping.h>
#include <linux/earlysuspend.h>
#include <linux/kthread.h>
#include <linux/rtpm_prio.h>
#include <linux/vmalloc.h>
#include <linux/disp_assert_layer.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/file.h>
#include <linux/cdev.h>
#include <linux/slab.h>
#include <linux/module.h>
#include <linux/list.h>
#include <linux/switch.h>
#include <asm/uaccess.h>
#include <asm/atomic.h>
#include <asm/mach-types.h>
#include <asm/cacheflush.h>
#include <asm/io.h>
#include <mach/dma.h>
#include <mach/irqs.h>
#include <asm/tlbflush.h>
#include <asm/page.h>

#include <mach/m4u.h>
#include <mach/m4u_port.h>
#include <mach/m4u_reg.h>
#include <mach/mt_typedefs.h>
#include <mach/mt_reg_base.h>
#include <mach/mt_clkmgr.h>
#include <mach/mt_boot.h>



/*************for osd register****************/
#define IO_BASE 	0xfc000000
#define OSD_BASE 	0x9000 + IO_BASE

#define OSD_FMT_00	0x0
#define OSD_SHADOW_UPDATE            (0x01 << 0)
#define OSD_SHADOW_UPDATE_OFST 		 0
#define OSD_ALWAYS_UPDATE            (0x01 << 1)
#define OSD_ALWAYS_UPDATE_OFST       1

#define OSD_FMT_04	0x4
#define OSD_ALL_RESET	0xffffffff

#define OSD_FMT_08	0x8
#define OSD_PRGS			(0x01 << 5)
#define OSD_PRGS_OFST		 5
#define OSD_AUTO_SW     	(0x1 << 10)
#define OSD_AUTO_SW_OFST 	10
#define OSD_HS_EDGE_DGI		(0x1 << 14)
#define OSD_HS_EDGE_DGI_OFST	14
#define OSD_VS_EDGE_DGI		(0x01 << 15)
#define OSD_VS_EDGE_DGI_OFST	15
#define OSD_FLD_POL_DGI		(0x01 << 16)
#define OSD_FLD_POL_DGI_OFST	16
#define OSD_DOTCTL			(0x3	 << 24)
#define OSD_DOTCTL_OFST			24

#define OSD_FMT_14	0x14
#define OSD_SCRN_HSTART	(0xff << 16)
#define OSD_SCRN_HSTART_OFST	16

#define OSD_FMT_28	0x28
#define OSD_HSTART	(0x7ff << 16)
#define OSD_HSTART_OFST	16
#define OSD_VSTART	(0x7ff << 0)
#define OSD_VSTART_OFST	0

#define OSD_FMT_2C	0x2C
#define OSD_HS_WIDTH_DGI	(0x1ff << 22)
#define OSD_HS_WIDTH_DGI_OFST	22
#define OSD_VS_WIDTH_DGI	(0x1ff << 12)
#define OSD_VS_WIDTH_DGI_OFST	12
#define OSD_OVT_DGI			(0xfff << 0)
#define OSD_OVT_DGI_OFST		0

#define OSD_FMT_38	0x38
#define OSD_SCRN_VSTART_TOP_DGI	(0x1ff << 16)
#define OSD_SCRN_VSTART_TOP_DGI_OFST	16
#define OSD_SCRN_VSTART_BOT_DGI	(0xfff << 0)
#define OSD_SCRN_VSTART_BOT_DGI_OFST	0

#define OSD_FMT_3C	0x3C
#define OSD_SCRN_VSIZE_DGI	(0x7ff << 0)
#define OSD_SCRN_VSIZE_DGI_OFST	0
#define OSD_SCRN_HSIZE_DGI	(0x7ff << 16)
#define OSD_SCRN_HSIZE_DGI_OFST	16

#define OSD_FMT_68	0x68
#define OSD_OHT_DGI	(0xfff << 16)
#define OSD_OHT_DGI_OFST	16

#define OSD_FMT_A4	0xa4
#define OSD_IO_MON_SEL	(0x3f << 26)
#define OSD_IO_MON_SEL_OFST	26
#define OSD_ALPHA_SEL	(0x1f << 20)
#define OSD_ALPHA_SEL_OFST	20
#define OSD_SRAM_TYPE	(0x3f << 14)
#define OSD_SRAM_TYPE_OFST	14

#define OSD_FMT_AC	0xac
#define OSD_PATH_SEL	(0xf << 8)
#define OSD_PATH_SEL_OFST	8

/******************plane osd3*************************************/
#define OSD_PLANE_00 0x300
#define OSD_PLANE_EN	(0x1 << 0)
#define OSD_PLANE_EN_OFST	0

#define OSD_PLANE_3D_EN	(0x1 << 13)
#define OSD_PLANE_3D_EN_OFST	13

#define OSD_PLANE_04 0x304
#define OSD_PTR		(0xfffffff << 0)
#define OSD_PTR_OFST		(0)

#define OSD_PLANE_08 0x308
#define OSD_PLANE_GLOBAL_RATIO	(0xff << 0)
#define OSD_PLANE_GLOBAL_RATIO_OFST	0
#define OSD_PLANE_FADING_RATIO	(0xff << 8)
#define OSD_PLANE_FADING_RATIO_OFST	8
#define OSD_PLANE_HINT_EN	(0x1 << 16)
#define OSD_PLANE_HINT_EN_OFST	16
#define OSD_PLANE_RGB2YCBCR_EN	(0x1 << 25)
#define OSD_PLANE_RGB2YCBCR_EN_OFST	25
#define OSD_PLANE_XVYCC_EN	(0x1 << 26)
#define OSD_PLANE_XVYCC_EN_OFST	26
#define OSD_PLANE_YCBCR709_EN	(0x1 << 27)
#define OSD_PLANE_YCBCR709_EN_OFST	27

#define OSD_PLANE_0C 0x30c
#define OSD_PLANE_CONT_REQ_LMT	(0xf << 0)
#define OSD_PLANE_CONT_REQ_LMT_OFST	0
#define OSD_PLANE_FIFO_SIZE	(0xf << 6)
#define OSD_PLANE_FIFO_SIZE_OFST	6
#define OSD_PLANE_PAUSE_CNT	(0xf << 12)
#define OSD_PLANE_PAUSE_CNT_OFST	12
#define OSD_PLANE_CONT_REQ_LMT0	(0xf << 16)
#define OSD_PLANE_CONT_REQ_LMT0_OFST	16
#define OSD_PLANE_BURST_DIS	(0x1 << 22)
#define OSD_PLANE_BURST_DIS_OFST	22
#define OSD_PLANE_RGB_MODE	(0x1 << 23)
#define OSD_PLANE_RGB_MODE_OFST	23
#define OSD_PLANE_VAC_TH	(0xf << 24)
#define OSD_PLANE_VAC_TH_OFST	24

#define OSD_PLANE_E4 0x3e4
#define OSD_PLANE_SYNC_THRESH_HOLD (0xffff << 0)
#define OSD_PLANE_SYNC_THRESH_HOLD_OFST (0)

/********************scaler***********************************/
#define OSD_SCALER_00 0x500
#define OSD_SCALER_VUSC_EN	(0x1 << 2)
#define OSD_SCALER_VUSC_EN_OFST	(2)
#define OSD_SCALER_VDSC_EN	(0x1 << 3)
#define OSD_SCALER_VDSC_EN_OFST	(3)
#define OSD_SCALER_HUSC_EN	(0x1 << 4)
#define OSD_SCALER_HUSC_EN_OFST	(4)
#define OSD_SCALER_HDSC_EN	(0x1 << 5)
#define OSD_SCALER_HDSC_EN_OFST	(5)
#define OSD_SCALER_SCLPF_EN	(0x1 << 6)
#define OSD_SCALER_SCLPF_EN_OFST	(6)
#define OSD_SCALER_EN	(0x1 << 7)
#define OSD_SCALER_EN_OFST	(7)

#define OSD_SCALER_04 0x504
#define OSD_SCALER_SRC_VSIZE	(0x7ff << 0)
#define OSD_SCALER_SRC_VSIZE_OFST	0
#define OSD_SCALER_SRC_HSIZE	(0x7ff << 16)
#define OSD_SCALER_SRC_HSIZE_OFST	16

#define OSD_SCALER_08 0x508
#define OSD_SCALER_DST_VSIZE	(0x7ff << 0)
#define OSD_SCALER_DST_VSIZE_OFST	(0)
#define OSD_SCALER_DST_HSIZE	(0x7ff << 16)
#define OSD_SCALER_DST_HSIZE_OFST	(16)

#define OSD_SCALER_0C 0x50C
#define OSD_SCALER_VSC_HSIZE	(0x7ff << 0)
#define OSD_SCALER_VSC_HSIZE_OFST	(0)

#define OSD_SCALER_14 0x510
#define OSD_SCALER_HDSC_STEP	(0x3fff << 0)
#define OSD_SCALER_HDSC_STEP_OFST	(0)
#define OSD_SCALER_HDSC_OFST	(0x3fff << 16)
#define OSD_SCALER_HDSC_OFST_OFST	(16)


#define OSD_SCALER_14 0x514
#define OSD_SCALER_HUSC_STEP	(0x3fff << 0)
#define OSD_SCALER_HUSC_STEP_OFST	(0)
#define OSD_SCALER_HUSC_OFST	(0x3fff << 16)
#define OSD_SCALER_HUSC_OFST_OFST	(16)

#define OSD_SCALER_18 0x518
#define OSD_SCALER_VSC_OFST_BOT	(0x3fff << 0)
#define OSD_SCALER_VSC_OFST_BOT_OFST	(0)
#define OSD_SCALER_VSC_OFST_TOP	(0x3fff << 16)
#define OSD_SCALER_VSC_OFST_TOP_OFST	(16)

#define OSD_SCALER_1C 0x51C
#define OSD_SCALER_VSC_STEP	(0x7fff << 0)
#define OSD_SCALER_VSC_STEP_OFST	(0)

#define OSD_SCALER_20 0x520
#define OSD_SCALER_SCLPF_C5	(0x7f << 0)
#define OSD_SCALER_SCLPF_C4	(0x7f << 8)
#define OSD_SCALER_SCLPF_C3	(0x3f << 16)
#define OSD_SCALER_SCLPF_C5_OFST	(0)
#define OSD_SCALER_SCLPF_C4_OFST	(8)
#define OSD_SCALER_SCLPF_C3_OFST	(16)


#define OSD_SC_STEP_SHIFT               14

void vosd_drv_write(unsigned int u4Reg, unsigned int u4Data);
unsigned int vosd_drv_read(unsigned int u4Reg);

/*********************rgn************************************/
#define	 RGN_NUM	 2
#define  OSD_RGN_SIZE 0x30

struct OSD_RGN_FIELD_T
{
	/* DWORD - 000 */
	unsigned int      next_osd_addr     : 	28;
	unsigned int      colormode         : 	 4;

	/* DWORD - 004 */
	unsigned int      data_addr          : 	24;
	unsigned int      mix_weight         : 	 8;

	/* DWORD - 008 */
	unsigned int      line_size         :  	11;
	unsigned int                        :  	13;
	unsigned int      vbsel             : 	 2;
	unsigned int      ugsel             :  	 2;
	unsigned int      yrsel             :  	 2;
	unsigned int      alphasel          :  	 2;

	/* DWORD - 00C */
	unsigned int      palette_addr       :   	26;
	unsigned int      palette_len        :  	 2;
	unsigned int      new_palette        :  	 1;
	unsigned int               		     :  	 1;
	unsigned int       				     :       1;
	unsigned int      select_byte_en     :  	 1;

	/* DWORD - 010 */
	unsigned int      vstep           	  :  	17;
	unsigned int                          :  	15;

	/* DWORD - 014 */
	unsigned int      hstep               : 	17;
	unsigned int                          : 	15;

	/* DWORD - 018 */
	unsigned int      fifo                :  	 1;
	unsigned int      next_osd_en         :  	 1;
	unsigned int      data_addr_hi        :      2;
	unsigned int      palette_addr_hi     :	     2;
	unsigned int                          :	    17;
	unsigned int      color_key_en        : 	 1;
	unsigned int      color_key           :  	 8;


	/*DWORD-01C */
	unsigned int                          :	   11;
	unsigned int      	            	  :     1;
	unsigned int                          :    11;
	unsigned int      data_addr_md        :     2;
	unsigned int      			          :     2;
	unsigned int      acsframe            :     1;
	unsigned int      acsauto             :     1;
	unsigned int      acstop              :     1;
	unsigned int      mixsel              :     2;


	/*DWORD-020 */
	unsigned int      hclip               : 	13;
	unsigned int                          :		 3;
	unsigned int      vclip               : 	12;
	unsigned int                          :	 	 4;

	/*DWORD-024 */
	unsigned int      ihw                 : 	13;
	unsigned int                          : 	 3;
	unsigned int      ivw                 : 	12;
	unsigned int                          : 	 4;


	/*DWORD-028 */
	unsigned int      ovw                 : 	12;
	unsigned int                          : 	 4;
	unsigned int      ovs                 :		12;
	unsigned int                          : 	 4;

	/*DWORD-02C */
	unsigned int      ohw                 :		13;
	unsigned int                          :  	 3;
	unsigned int      ohs                 : 	13;
	unsigned int                          : 	 3;
	unsigned int                          : 	32;
	unsigned int                          : 	32;
	unsigned int                          :		32;
	unsigned int                          : 	32;
};

struct OSD_RGN_INFO
{
	struct OSD_RGN_FIELD_T *p_rgn;
	bool  b_free;
};

#define OSD_ENGINE_CLK_BASE	0xf00000B0
#define OSD_ENGINE_CLK	(0x7 << 24)
#define OSD_ENGINE_CLK_OFFSET 24


extern void vosd_drv_write(unsigned int u4Reg, unsigned int u4Data);
extern unsigned int vosd_drv_read(unsigned int u4Reg);

#define vWriteOsdSetting(dAddr, dVal) (vosd_drv_write((dAddr + OSD_BASE), dVal))
#define dReadOsdSetting(dAddr)	(vosd_drv_read(dAddr + OSD_BASE))
#define vReadOsdMsk(dAddr, dMsk) (vosd_drv_read(dAddr + OSD_BASE) & dMsk)
/*#define vWriteOsdMsk(dAddr, dVal, dMsk) (vWriteOsdSetting(dAddr, (dReadOsdSetting(dAddr) & ~dMsk) | (dVal & dMsk)))*/

void vWriteOsdMsk(unsigned int dAddr, unsigned int dVal, unsigned int dMsk);


void _osd_rgn_set_next_osd_addr(u32 i, u32 val);
void _osd_rgn_get_next_osd_addr(u32 i, u32 *val);
void _osd_rgn_set_fifo(u32 i, u32 val);
void _osd_rgn_set_next_enable(u32 i, u32 val);
void _osd_rgn_set_alpha(u32 i, u32 val);
void _osd_rgn_set_hclip(u32 i, u32 val);
void _osd_rgn_set_vclip(u32 i, u32 val);
void _osd_rgn_set_linesize(u32 i, u32 val);
void _osd_rgn_set_vbsel(u32 i, u32 val);
void _osd_rgn_set_ugsel(u32 i, u32 val);
void _osd_rgn_set_yrsel(u32 i, u32 val);
void _osd_rgn_set_alphasel(u32 i, u32 val);
void _osd_rgn_set_in_width(u32 i, u32 val);
void _osd_rgn_set_in_height(u32 i, u32 val);
void _osd_rgn_set_out_width(u32 i, u32 val);
void _osd_rgn_set_out_height(u32 i, u32 val);
void _osd_rgn_set_out_vstart(u32 i, u32 val);
void _osd_rgn_set_out_hstart(u32 i, u32 val);
void _osd_rgn_set_vstep(u32 i, u32 val);
void _osd_rgn_set_hstep(u32 i, u32 val);
void _osd_rgn_set_data_addr(u32 i, u32 val);
void _osd_rgn_set_mixel(u32 i, u32 val);
void _osd_rgn_set_auto_mode(u32 i, u32 val);
void _osd_rgn_set_select_byte_en(u32 i, u32 val);
void _osd_rgn_set_colormode(u32 i, u32 val);

/***************************plane***************************************/
void _osd_plane_enable(bool en);
u32 _osd_plane_get_status(void);
void _osd_plane_set_rgn_addr(u32 addr);
u32 _osd_plane_get_rgn_addr(void);
void _osd_plane_set_ycbcr790_en(bool en);
void _osd_plane_set_ycbcr_to_rgn_en(bool en);
void _osd_plane_set_hint_en(bool en);
void _osd_plane_set_sync_thresh_hold(u32 val);

/************************scaler***********************************/
void _osd_sc_enable(bool en);
void _osd_sc_vusc_en(bool en);
void _osd_sc_vdsc_en(bool en);
void _osd_sc_husc_en(bool en);
void _osd_sc_hdsc_en(bool en);
void _osd_sc_src_width(u32 val);
void _osd_sc_src_height(u32 val);
void _osd_sc_dst_width(u32 val);
void _osd_sc_dst_height(u32 val);
void _osd_sc_vsc_hsize(u32 val);
void _osd_sc_hdsc_step(u32 val);
void _osd_sc_hdsc_ofst(u32 val);
void _osd_sc_husc_step(u32 val);
void _osd_sc_husc_ofst(u32 val);
void _osd_sc_vsc_top(u32 val);
void _osd_sc_vsc_bottom(u32 val);
void _osd_sc_vsc_step(u32 val);
/******************base fmt*************************/
void _osd_base_update(u32 val);
void _osd_base_plane_update(u32 val);
void _osd_base_scaler_update(u32 val);
void _osd_base_plane_reflip(u32 val);
void _osd_base_scaler_reconfig(u32 val);
void _osd_base_always_update(u32 val);
void _osd_base_push_reset(void);
void _osd_base_release_reset(void);
void _osd_base_set_hs_edge(u32 val);
void _osd_base_set_vs_edge(u32 val);
void _osd_base_set_fld_pol(u32 val);
void _osd_base_set_prgs(u32 val);
u32 _osd_base_get_prgs(void);
void _osd_base_set_dot_ctl(u32 val);
void _osd_base_set_auto_sw_en(u32 val);
void _osd_base_set_scrn_hstart(u32 val);
void _osd_base_set_plane_vstart(u32 val);
void _osd_base_set_plane_hstart(u32 val);
void _osd_base_set_ovt(u32 val);
void _osd_base_set_vs_width(u32 val);
void _osd_base_set_hs_width(u32 val);
void _osd_base_set_scrn_vstart_top(u32 val);
void _osd_base_set_scrn_vstart_bot(u32 val);
void _osd_base_set_scrn_vsize(u32 val);
void _osd_base_set_scrn_hsize(u32 val);
void _osd_base_set_oht(u32 val);
void _osd_base_set_alpha_sel(u32 val);
void _osd_base_set_sram_type(u32 val);
void _osd_base_set_io_monitor_sel(u32 val);
void _osd_base_set_path(u32 val);

#endif
