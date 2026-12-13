#include "disp_osd_hw.h"

extern struct OSD_RGN_INFO rgn_info[RGN_NUM];


/************rgn***********************/
void _osd_rgn_set_next_osd_addr(u32 i, u32 val)
{
	rgn_info[i].p_rgn->next_osd_addr = (u32)(__pa(val)) >> 4;
}

void _osd_rgn_get_next_osd_addr(u32 i, u32 *val)
{
	*val = (u32)__va((rgn_info[i].p_rgn->next_osd_addr << 4));
}

void _osd_rgn_set_fifo(u32 i, u32 val)
{
	rgn_info[i].p_rgn->fifo = (val & 0x1);
}

void _osd_rgn_set_next_enable(u32 i, u32 val)
{
	rgn_info[i].p_rgn->next_osd_en = (val & 0x1);
}

void _osd_rgn_set_alpha(u32 i, u32 val)
{
	rgn_info[i].p_rgn->mix_weight = (val & 0xff);
}

void _osd_rgn_set_hclip(u32 i, u32 val)
{
	rgn_info[i].p_rgn->hclip = (val & 0x1fff);
}

void _osd_rgn_set_vclip(u32 i, u32 val)
{
	rgn_info[i].p_rgn->vclip = (val & 0xfff);
}

void _osd_rgn_set_linesize(u32 i, u32 val)
{
	rgn_info[i].p_rgn->line_size = ((val >> 4) & 0x7ff);
}

void _osd_rgn_set_vbsel(u32 i, u32 val)
{
	rgn_info[i].p_rgn->vbsel = (val & 0x3);
}

void _osd_rgn_set_ugsel(u32 i, u32 val)
{
	rgn_info[i].p_rgn->ugsel = (val & 0x3);
}

void _osd_rgn_set_yrsel(u32 i, u32 val)
{
	rgn_info[i].p_rgn->yrsel = (val & 0x3);
}

void _osd_rgn_set_alphasel(u32 i, u32 val)
{
	rgn_info[i].p_rgn->alphasel = (val & 0x3);
}

void _osd_rgn_set_in_width(u32 i, u32 val)
{
	rgn_info[i].p_rgn->ihw = (val & 0x1fff);
}

void _osd_rgn_set_in_height(u32 i, u32 val)
{
	rgn_info[i].p_rgn->ivw = (val & 0xfff);
}

void _osd_rgn_set_out_width(u32 i, u32 val)
{
	rgn_info[i].p_rgn->ohw = (val & 0x1fff);
}

void _osd_rgn_set_out_height(u32 i, u32 val)
{
	rgn_info[i].p_rgn->ovw = (val & 0xfff);
}

void _osd_rgn_set_out_vstart(u32 i, u32 val)
{
	rgn_info[i].p_rgn->ovs = (val & 0x1fff);
}

void _osd_rgn_set_out_hstart(u32 i, u32 val)
{
	rgn_info[i].p_rgn->ohs = (val & 0x1fff);
}

void _osd_rgn_set_vstep(u32 i, u32 val)
{
	rgn_info[i].p_rgn->vstep = (val & 0x1ffff);
}

void _osd_rgn_set_hstep(u32 i, u32 val)
{
	rgn_info[i].p_rgn->hstep = (val & 0x1ffff);
}

void _osd_rgn_set_data_addr(u32 i, u32 val)
{
	rgn_info[i].p_rgn->data_addr = ((val >> 4) & 0xffffff);
	rgn_info[i].p_rgn->data_addr_md = ((val >> 28) & 0x3);
	rgn_info[i].p_rgn->data_addr_hi = ((val >> 30) & 0x3);
}

void _osd_rgn_set_mixel(u32 i, u32 val)
{
	rgn_info[i].p_rgn->mixsel = (val & 0x3);
}

void _osd_rgn_set_auto_mode(u32 i, u32 val)
{
	rgn_info[i].p_rgn->acsauto = (val & 0x1);
}

void _osd_rgn_set_select_byte_en(u32 i, u32 val)
{
	rgn_info[i].p_rgn->select_byte_en = (val & 0x1);
}

void _osd_rgn_set_colormode(u32 i, u32 val)
{
	rgn_info[i].p_rgn->colormode = (val & 0xf);
}


/***************************plane***************************************/
void _osd_plane_enable(bool en)
{
	if (en)
		vWriteOsdMsk(OSD_PLANE_00, 1 << OSD_PLANE_EN_OFST, OSD_PLANE_EN);
 	else
		vWriteOsdMsk(OSD_PLANE_00, 0 << OSD_PLANE_EN_OFST, OSD_PLANE_EN);
}

u32 _osd_plane_get_status(void)
{
	return (vReadOsdMsk(OSD_PLANE_00, OSD_PLANE_EN) >> OSD_PLANE_EN_OFST);
}


void _osd_plane_set_rgn_addr(u32 addr)
{	
	u32 pa_addr = 0;

	if (addr != 0) {
		if (m4u_alloc_mva(BDP_OSD,
					addr,
					OSD_RGN_SIZE,
					0,
					0,
					&pa_addr)) {
			printk("m4u_alloc_mva for _osd_plane_set_rgn_addr fail\n");
		}
	}

	vWriteOsdMsk(OSD_PLANE_04, (pa_addr >> 4) << OSD_PTR_OFST, OSD_PTR);
}

u32 _osd_plane_get_rgn_addr(void)
{	
	u32 va_addr;

	return va_addr;
}


void _osd_plane_set_ycbcr790_en(bool en)
{
	if (en)
		vWriteOsdMsk(OSD_PLANE_08, 1 << OSD_PLANE_YCBCR709_EN_OFST, OSD_PLANE_YCBCR709_EN);
	else
		vWriteOsdMsk(OSD_PLANE_08, 0 << OSD_PLANE_YCBCR709_EN_OFST, OSD_PLANE_YCBCR709_EN);
}

void _osd_plane_set_ycbcr_to_rgn_en(bool en)
{
	if (en)
		vWriteOsdMsk(OSD_PLANE_08, 1 << OSD_PLANE_RGB2YCBCR_EN_OFST, OSD_PLANE_RGB2YCBCR_EN);
	else
		vWriteOsdMsk(OSD_PLANE_08, 0 << OSD_PLANE_RGB2YCBCR_EN_OFST, OSD_PLANE_RGB2YCBCR_EN);
}

void _osd_plane_set_hint_en(bool en)
{
	if (en)
		vWriteOsdMsk(OSD_PLANE_08, 1 << OSD_PLANE_HINT_EN_OFST, OSD_PLANE_HINT_EN);
	else
		vWriteOsdMsk(OSD_PLANE_08, 0 << OSD_PLANE_HINT_EN_OFST, OSD_PLANE_HINT_EN);
		
}

void _osd_plane_set_sync_thresh_hold(u32 val)
{
		vWriteOsdMsk(OSD_PLANE_E4, val << OSD_PLANE_SYNC_THRESH_HOLD_OFST,
				OSD_PLANE_SYNC_THRESH_HOLD);
}


/************************scaler***********************************/

void _osd_sc_enable(bool en)
{
	if (en)
		vWriteOsdMsk(OSD_SCALER_00, 1 << OSD_SCALER_EN_OFST, OSD_SCALER_EN);
	else
		vWriteOsdMsk(OSD_SCALER_00, 0 << OSD_SCALER_EN_OFST, OSD_SCALER_EN);
}
void _osd_sc_vusc_en(bool en)
{
	if (en)
		vWriteOsdMsk(OSD_SCALER_00, 1 << OSD_SCALER_VUSC_EN_OFST, OSD_SCALER_VUSC_EN);
	else
		vWriteOsdMsk(OSD_SCALER_00, 0 << OSD_SCALER_VUSC_EN_OFST, OSD_SCALER_VUSC_EN);
}

void _osd_sc_vdsc_en(bool en)
{
	if (en)
		vWriteOsdMsk(OSD_SCALER_00, 1 << OSD_SCALER_VDSC_EN_OFST, OSD_SCALER_VDSC_EN);
	else
		vWriteOsdMsk(OSD_SCALER_00, 0 << OSD_SCALER_VDSC_EN_OFST, OSD_SCALER_VDSC_EN);
}
void _osd_sc_husc_en(bool en)
{
	if (en)
		vWriteOsdMsk(OSD_SCALER_00, 1 << OSD_SCALER_HUSC_EN_OFST, OSD_SCALER_HUSC_EN);
	else
		vWriteOsdMsk(OSD_SCALER_00, 0 << OSD_SCALER_HUSC_EN_OFST, OSD_SCALER_HUSC_EN);
}
void _osd_sc_hdsc_en(bool en)
{
	if (en)
		vWriteOsdMsk(OSD_SCALER_00, 1 << OSD_SCALER_HDSC_EN_OFST, OSD_SCALER_HDSC_EN);
	else
		vWriteOsdMsk(OSD_SCALER_00, 0 << OSD_SCALER_HDSC_EN_OFST, OSD_SCALER_HDSC_EN);
}

void _osd_sc_src_width(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_04, val << OSD_SCALER_SRC_HSIZE_OFST, OSD_SCALER_SRC_HSIZE);
}

void _osd_sc_src_height(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_04, val << OSD_SCALER_SRC_VSIZE_OFST, OSD_SCALER_SRC_VSIZE);
}

void _osd_sc_dst_width(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_08, val << OSD_SCALER_DST_HSIZE_OFST, OSD_SCALER_DST_HSIZE);
}

void _osd_sc_dst_height(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_08, val << OSD_SCALER_DST_VSIZE_OFST, OSD_SCALER_DST_VSIZE);
}

void _osd_sc_vsc_hsize(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_0C, val << OSD_SCALER_VSC_HSIZE_OFST, OSD_SCALER_VSC_HSIZE);
}

void _osd_sc_hdsc_step(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_14, val << OSD_SCALER_HDSC_STEP_OFST, OSD_SCALER_HDSC_STEP);
}

void _osd_sc_hdsc_ofst(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_14, val << OSD_SCALER_HDSC_OFST_OFST, OSD_SCALER_HDSC_OFST);
}

void _osd_sc_husc_step(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_14, val << OSD_SCALER_HUSC_STEP_OFST, OSD_SCALER_HUSC_STEP);
}

void _osd_sc_husc_ofst(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_14, val << OSD_SCALER_HUSC_OFST_OFST, OSD_SCALER_HUSC_OFST);
}

void _osd_sc_vsc_top(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_18, val << OSD_SCALER_VSC_OFST_TOP_OFST, OSD_SCALER_VSC_OFST_TOP);
}

void _osd_sc_vsc_bottom(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_18, val << OSD_SCALER_VSC_OFST_BOT_OFST, OSD_SCALER_VSC_OFST_BOT);
}

void _osd_sc_vsc_step(u32 val)
{
	vWriteOsdMsk(OSD_SCALER_1C, val << OSD_SCALER_VSC_STEP_OFST, OSD_SCALER_VSC_STEP);
}

/******************base fmt*************************/
void _osd_base_update(u32 val)
{
	vWriteOsdMsk(OSD_FMT_00, val << OSD_SHADOW_UPDATE_OFST, OSD_SHADOW_UPDATE);
}

void _osd_base_plane_update(u32 val)
{
}

void _osd_base_scaler_update(u32 val)
{
}

void _osd_base_plane_reflip(u32 val)
{
}

void _osd_base_scaler_reconfig(u32 val)
{
}

void _osd_base_always_update(u32 val)
{
	vWriteOsdMsk(OSD_FMT_00, val << OSD_ALWAYS_UPDATE_OFST, OSD_ALWAYS_UPDATE);
}

void _osd_base_push_reset(void)
{
	vWriteOsdMsk(OSD_FMT_04, 0xffffffff, OSD_ALL_RESET);
}

void _osd_base_release_reset(void)
{
	vWriteOsdMsk(OSD_FMT_04, 0x0, OSD_ALL_RESET);
}

void _osd_base_set_hs_edge(u32 val)
{
	vWriteOsdMsk(OSD_FMT_08, val << OSD_HS_EDGE_DGI_OFST, OSD_HS_EDGE_DGI);
}

void _osd_base_set_vs_edge(u32 val)
{
	vWriteOsdMsk(OSD_FMT_08, val << OSD_VS_EDGE_DGI_OFST, OSD_VS_EDGE_DGI);
}

void _osd_base_set_fld_pol(u32 val)
{
	vWriteOsdMsk(OSD_FMT_08, val << OSD_FLD_POL_DGI_OFST, OSD_FLD_POL_DGI);
}

void _osd_base_set_prgs(u32 val)
{
	vWriteOsdMsk(OSD_FMT_08, val << OSD_PRGS_OFST, OSD_PRGS);
}

u32 _osd_base_get_prgs(void)
{
	 return (vReadOsdMsk(OSD_FMT_08, OSD_PRGS) >> OSD_PRGS_OFST);
}

void _osd_base_set_dot_ctl(u32 val)
{
	vWriteOsdMsk(OSD_FMT_08, val << OSD_DOTCTL_OFST, OSD_DOTCTL);
}

void _osd_base_set_auto_sw_en(u32 val)
{
	vWriteOsdMsk(OSD_FMT_08, 1 << OSD_AUTO_SW_OFST, OSD_AUTO_SW);
}

void _osd_base_set_scrn_hstart(u32 val)
{
	vWriteOsdMsk(OSD_FMT_14, val << OSD_SCRN_HSTART_OFST, OSD_SCRN_HSTART);
}

void _osd_base_set_plane_vstart(u32 val)
{
	vWriteOsdMsk(OSD_FMT_28, val << OSD_VSTART_OFST, OSD_VSTART);
}

void _osd_base_set_plane_hstart(u32 val)
{
	vWriteOsdMsk(OSD_FMT_28, val << OSD_HSTART_OFST, OSD_HSTART);
}

void _osd_base_set_ovt(u32 val)
{
	vWriteOsdMsk(OSD_FMT_2C, val << OSD_OVT_DGI_OFST, OSD_OVT_DGI);
}

void _osd_base_set_vs_width(u32 val)
{
	vWriteOsdMsk(OSD_FMT_2C, val << OSD_VS_WIDTH_DGI_OFST, OSD_VS_WIDTH_DGI);
}

void _osd_base_set_hs_width(u32 val)
{
	vWriteOsdMsk(OSD_FMT_2C, val << OSD_HS_WIDTH_DGI_OFST, OSD_HS_WIDTH_DGI);
}

void _osd_base_set_scrn_vstart_top(u32 val)
{
	vWriteOsdMsk(OSD_FMT_38, val << OSD_SCRN_VSTART_TOP_DGI_OFST, OSD_SCRN_VSTART_TOP_DGI);
}

void _osd_base_set_scrn_vstart_bot(u32 val)
{
	vWriteOsdMsk(OSD_FMT_38, val << OSD_SCRN_VSTART_BOT_DGI_OFST, OSD_SCRN_VSTART_BOT_DGI);
}

void _osd_base_set_scrn_vsize(u32 val)
{
	vWriteOsdMsk(OSD_FMT_3C, val << OSD_SCRN_VSIZE_DGI_OFST, OSD_SCRN_VSIZE_DGI);
}

void _osd_base_set_scrn_hsize(u32 val)
{
	vWriteOsdMsk(OSD_FMT_3C, val << OSD_SCRN_HSIZE_DGI_OFST, OSD_SCRN_HSIZE_DGI);
}

void _osd_base_set_oht(u32 val)
{
	vWriteOsdMsk(OSD_FMT_68, val << OSD_OHT_DGI_OFST, OSD_OHT_DGI);
}
void _osd_base_set_alpha_sel(u32 val)
{
	vWriteOsdMsk(OSD_FMT_A4, val << OSD_ALPHA_SEL_OFST, OSD_ALPHA_SEL);
}

void _osd_base_set_sram_type(u32 val)
{
	vWriteOsdMsk(OSD_FMT_A4, val << OSD_SRAM_TYPE_OFST, OSD_SRAM_TYPE);
}

void _osd_base_set_io_monitor_sel(u32 val)
{
	vWriteOsdMsk(OSD_FMT_A4, val << OSD_IO_MON_SEL_OFST, OSD_IO_MON_SEL);
}

void _osd_base_set_path(u32 val)
{
	vWriteOsdMsk(OSD_FMT_AC, 4 << OSD_PATH_SEL_OFST, OSD_PATH_SEL);
}
