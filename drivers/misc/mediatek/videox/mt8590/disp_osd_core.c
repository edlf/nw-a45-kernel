#include <linux/vmalloc.h>
#include <linux/irq.h>
#include <linux/slab.h>
#include <linux/delay.h>

#include "mtkfb.h"
#include "disp_osd_hw.h"
#include "disp_osd_core.h"
#include <linux/semaphore.h>

struct OSD_RGN_INFO rgn_info[RGN_NUM];
static struct osd_drv_info *osd_drv;
struct semaphore osd_update_mutex;
static u32 cnt_flip;

struct resolution_info  resolution_info_table[HDMI_VIDEO_RESOLUTION_NUM] =  {
	{858,525, 720, 480, 60, true, false}, /*HDMI_VIDEO_720x480p_60Hz*/
	{1728, 625, 720, 576, 50, true, false}, /*HDMI_VIDEO_720x576p_50Hz*/
	{1650, 750, 1280, 720, 60, true, true}, /*HDMI_VIDEO_1280x720p_60Hz*/
	{1980, 750, 1280, 720, 50, true, true}, /*HDMI_VIDEO_1280x720p_50Hz*/
	{2200, 1125, 1920, 1080, 60, false, true}, /*HDMI_VIDEO_1920x1080i_60Hz*/
	{2640, 1125, 1920, 1080, 60, false, true}, /*HDMI_VIDEO_1920x1080i_50Hz*/
	{2200, 1125, 1920, 1080, 30, true, true}, /*HDMI_VIDEO_1920x1080p_30Hz*/
	{2640, 1125, 1920, 1080, 25, true, true}, /*HDMI_VIDEO_1920x1080p_25Hz*/
	{2750, 1125, 1920, 1080, 24, true, true}, /*HDMI_VIDEO_1920x1080p_24Hz*/
	{2750, 1125, 1920, 1080, 23, true, true}, /*HDMI_VIDEO_1920x1080p_23Hz*/
	{2200, 1125, 1920, 1080, 29, true, true}, /*HDMI_VIDEO_1920x1080p_29Hz*/
	{2200, 1125, 1920, 1080, 60, true, true}, /*HDMI_VIDEO_1920x1080p_60Hz*/
	{2640, 1125, 1920, 1080, 50, true, true}, /*HDMI_VIDEO_1920x1080p_50Hz*/
};


void vosd_drv_write(unsigned int u4Reg, unsigned int u4Data)
{
	*(volatile unsigned int*)(u4Reg) = (u4Data);
}

unsigned int vosd_drv_read(unsigned int u4Reg)
{
	return (*(volatile unsigned int*)(u4Reg));
}

void vWriteOsdMsk(unsigned int dAddr, unsigned int dVal, unsigned int dMsk)
{
	unsigned int val;

	/*DISP_OSD_MSG("b:0x%X=0x%X\n",(dAddr + OSD_BASE),vosd_drv_read(dAddr + OSD_BASE));*/
	val = vosd_drv_read(dAddr + OSD_BASE) & (~dMsk);
	vosd_drv_write((dAddr + OSD_BASE), val | (dVal & dMsk));
	/*DISP_OSD_MSG("a:0x%X=0x%X\n",(dAddr + OSD_BASE),vosd_drv_read(dAddr + OSD_BASE)); */
}

void osd_dgi_mix_init(u32 val)
{
	/*set osd mix with dgi*/
	vosd_drv_write((IO_BASE + 0x8018), (vosd_drv_read(IO_BASE + 0x8018) | val << 24 ));
	DISP_OSD_MSG("osd mix dgi=%x\n",vosd_drv_read(IO_BASE + 0x8018));
}

void osd_res_screen_start(HDMI_VIDEO_RESOLUTION res)
{
	switch (res) {
	case HDMI_VIDEO_720x480p_60Hz:
		_osd_base_set_scrn_hstart(0x6f);
		_osd_base_set_scrn_vstart_top(0x1f);
	case HDMI_VIDEO_720x576p_50Hz:
		_osd_base_set_scrn_hstart(0x61);
		_osd_base_set_scrn_vstart_top(0xf);
	case HDMI_VIDEO_1280x720p_60Hz:
		_osd_base_set_scrn_hstart(0x62);
		_osd_base_set_scrn_vstart_top(0xf);
	case HDMI_VIDEO_1920x1080p_60Hz:
		_osd_base_set_scrn_hstart(0x63);
		_osd_base_set_scrn_vstart_top(0xf);
	default:
		_osd_base_set_scrn_hstart(0x64);
		_osd_base_set_scrn_vstart_top(0xf);
	}

}

int osd_scaler_config(bool sc_enable, u32 src_w, u32 src_h, u32 dst_w, u32 dst_h)
{
	u32 prgs;
	u32 tmp;
	u32 vsc_top_ofst, vsc_bot_ofst;		

	DISP_OSD_MSG("osd sc en=%d, src(%d %d)->dst(%d %d)\n", sc_enable, src_w, src_h, dst_w, dst_h);

	if (src_w == 0 || src_h == 0 || dst_w == 0 ||dst_h == 0) {
		return OSD_INV_PARA;
	}

	if (sc_enable) {

		if (src_w == dst_w){
			_osd_sc_husc_en(false);
			_osd_sc_hdsc_en(false);
			_osd_sc_src_width(src_w);
			_osd_sc_vsc_hsize(src_w);
			_osd_sc_dst_width(src_w);

			_osd_sc_husc_ofst(0);
			_osd_sc_husc_step(0);
			_osd_sc_hdsc_ofst(0);
			_osd_sc_hdsc_step(0);

		} else if (src_w  < dst_w) {
			_osd_sc_husc_en(true);
			_osd_sc_hdsc_en(false);
			_osd_sc_husc_ofst(0);

			tmp = ((src_w -1) << OSD_SC_STEP_SHIFT) / (dst_w -1);
			_osd_sc_husc_step(tmp);
			
			_osd_sc_src_width(src_w);
			_osd_sc_vsc_hsize(src_w);
			_osd_sc_dst_width(dst_w);

		} else {
			_osd_sc_husc_en(false);
			_osd_sc_hdsc_en(true);

			tmp = ((dst_w << OSD_SC_STEP_SHIFT) / src_w) + 
				 (((dst_w << OSD_SC_STEP_SHIFT) % src_w) ? 1 : 0);

			_osd_sc_hdsc_ofst(tmp);
			_osd_sc_hdsc_step(tmp);

			_osd_sc_src_width(src_w);
			_osd_sc_vsc_hsize(dst_w);
			_osd_sc_dst_width(dst_w);

		}

		prgs = _osd_base_get_prgs();
		if (!prgs)
			dst_h = dst_h >> 1;

		if (src_h == dst_h) {
			_osd_sc_vdsc_en(false);
			_osd_sc_vusc_en(false);
			_osd_sc_src_height(src_h);
			_osd_sc_dst_height(dst_h);

			_osd_sc_vsc_top(0x2000);
			_osd_sc_vsc_bottom(0x2000);
			_osd_sc_vsc_step(0);

		} else if (src_h < dst_h) {
			_osd_sc_vdsc_en(false);
			_osd_sc_vusc_en(true);

			if (prgs) {
				tmp = ((src_h -1) << OSD_SC_STEP_SHIFT) / (dst_h - 1);
				_osd_sc_vsc_top(0x2000);
				_osd_sc_vsc_bottom(0x2000);
			} else {
				tmp = ((src_h -1) << OSD_SC_STEP_SHIFT) / (dst_h);
				if ((tmp % (1 << OSD_SC_STEP_SHIFT)) == 0)
					 tmp--;

				vsc_top_ofst = tmp >> 2;
				vsc_bot_ofst = ((3 * tmp) >> 2) & 0x3ffc;
				
				_osd_sc_vsc_top(vsc_top_ofst);
				_osd_sc_vsc_bottom(vsc_bot_ofst);

			}

			_osd_sc_vsc_step(tmp);
			_osd_sc_src_height(src_h);
			_osd_sc_dst_height(dst_h);

		} else {
			_osd_sc_vdsc_en(true);
			_osd_sc_vusc_en(false);

			if (prgs) {
				tmp = ((dst_h << OSD_SC_STEP_SHIFT) / src_h) +
					(((dst_h << OSD_SC_STEP_SHIFT) % src_h) ? 1 : 0);
				_osd_sc_vsc_top(0);
				_osd_sc_vsc_bottom(0);
			} else {
				tmp = ((dst_h  + 1) << OSD_SC_STEP_SHIFT) / (src_h);
				if (tmp == (1 << (OSD_SC_STEP_SHIFT -1))) {
					vsc_top_ofst = (1 << OSD_SC_STEP_SHIFT) -1;
					vsc_bot_ofst = (1 << (OSD_SC_STEP_SHIFT - 1)) - 1;
				} else if (tmp < (1 << (OSD_SC_STEP_SHIFT - 1))) {
                    vsc_top_ofst = tmp + (1 << (OSD_SC_STEP_SHIFT - 1));
                    vsc_bot_ofst = tmp;
				} else {
                    vsc_top_ofst = tmp;
                    vsc_bot_ofst = tmp - (1 << (OSD_SC_STEP_SHIFT - 1));
                }

				_osd_sc_vsc_top(vsc_top_ofst);
				_osd_sc_vsc_bottom(vsc_bot_ofst);
				
				_osd_sc_vsc_step(tmp);
				_osd_sc_src_height(src_h);
				_osd_sc_dst_height(dst_h);
			}
		}

		_osd_sc_enable(true);

	} else {
		_osd_sc_enable(false);
		
		_osd_sc_husc_en(false);
		_osd_sc_hdsc_en(false);
		_osd_sc_src_width(src_w);
		_osd_sc_vsc_hsize(src_w);
		_osd_sc_dst_width(src_w);
		
		_osd_sc_husc_ofst(0);
		_osd_sc_husc_step(0);
		_osd_sc_hdsc_ofst(0);
		_osd_sc_hdsc_step(0);

		_osd_sc_vdsc_en(false);
		_osd_sc_vusc_en(false);
		_osd_sc_src_height(src_h);
		_osd_sc_dst_height(dst_h);

		_osd_sc_vsc_top(0);
		_osd_sc_vsc_bottom(0);
		_osd_sc_vsc_step(0);
	}
	
}

static int osd_get_free_region(void)
{
	uint32_t i = 0;

	for (i = 0; i < RGN_NUM; i++) {
		if (rgn_info[i].b_free == true) {
			rgn_info[i].b_free = false;
			return i;
		}
	}

	DISP_OSD_MSG("no free region\n");
	return -OSD_FLOW_ERR;
}


static int osd_create_rgn(u32 src_x, u32 src_y,u32 src_w, u32 src_h,
	void *p_src, OSD_COLOR_MODE_T clr_mod,u32 pitch, u32 dst_x,
	u32 dst_y, u32 dst_w, u32 dst_h)
{
	int rgn_index;
	u32 rgn_h_step, rgn_v_step;
	void *p_rgn;


	if (src_w <= 0 || src_h <= 0 || (p_src == NULL) || (pitch & 0xf)
		|| dst_w <= 0 || dst_h <= 0) {

		DISP_OSD_ERR("osd_create_rgn: error parameter %d,%d,0x%x,%d,%d,%d\n",
			src_w,src_h,(u32)p_src,pitch,dst_w,dst_h);
		return -OSD_INV_PARA;
	}

	rgn_index = osd_get_free_region();
	if (rgn_index < 0 || rgn_index >= RGN_NUM)
		return -OSD_FLOW_ERR;

	todo: /*clr map*/

	clr_mod = OSD_CM_ARGB8888_DIRECT32;

	if (pitch == 0) {
		if (clr_mod == OSD_CM_ARGB8888_DIRECT32)
			pitch = src_w << 4;
	} else {
		pitch = src_w << 2; /*for special setting*/
	}


	DISP_OSD_MSG("src(%d %d %d %d %d %p) dst(%d %d %d %d),cm(%d)",
		src_x, src_y, src_w, src_h, pitch, p_src, dst_x, dst_y, dst_w, dst_h, clr_mod);


	_osd_rgn_set_next_enable(rgn_index, 0);
	_osd_rgn_set_colormode(rgn_index, clr_mod);

	_osd_rgn_set_alpha(rgn_index, 0xff);
	_osd_rgn_set_in_width(rgn_index, src_w);
	_osd_rgn_set_in_height(rgn_index, src_h);
	
	_osd_rgn_set_out_width(rgn_index, dst_w);
	_osd_rgn_set_out_height(rgn_index, dst_h);
	_osd_rgn_set_out_vstart(rgn_index, dst_y);
	_osd_rgn_set_out_hstart(rgn_index, dst_x);

	_osd_rgn_set_mixel(rgn_index, 1);
	_osd_rgn_set_auto_mode(rgn_index, 1);

	_osd_rgn_set_linesize(rgn_index, pitch);

	rgn_h_step = (src_w == dst_w) ? 0x1000 : ((src_w << 12) / dst_w);
	_osd_rgn_set_hstep(rgn_index, rgn_h_step);

	rgn_v_step = (src_h == dst_h) ? 0x1000 : ((src_h << 12) / dst_h);
	_osd_rgn_set_vstep(rgn_index, rgn_v_step);

	_osd_rgn_set_alphasel(rgn_index, 3);
	_osd_rgn_set_yrsel(rgn_index, 2);
	_osd_rgn_set_ugsel(rgn_index, 1);
	_osd_rgn_set_vbsel(rgn_index, 0);

	_osd_rgn_set_data_addr(rgn_index, (u32)p_src); /*p_src must be pa*/

	/*cache flush*/

	p_rgn= (void *)rgn_info[rgn_index].p_rgn;

	DISP_OSD_MSG("rgn:%x,%x,%x,%x \r %x,%x,%x,%x,\r %x,%x,%x,%x\n",
		*(u32 *)(p_rgn), *(u32 *)(p_rgn+4),*(u32 *)(p_rgn+8), *(u32 *)(p_rgn+0xc), 
		*(u32 *)(p_rgn+0x10), *(u32 *)(p_rgn+0x14),*(u32 *)(p_rgn+0x18), *(u32 *)(p_rgn+0x1c),
		*(u32 *)(p_rgn+0x20), *(u32 *)(p_rgn+0x24),*(u32 *)(p_rgn+0x28), *(u32 *)(p_rgn+0x2c));
	
	return rgn_index;

}

static int osd_rgn_init(void)
{
	u32 i;
	void *rgn_addr;
	u32 rgn_size;

	/*memory allocate*/
	rgn_size = sizeof(struct OSD_RGN_FIELD_T) * RGN_NUM;
	rgn_addr = kmalloc(rgn_size,16);
	if (rgn_addr == NULL) {
		DISP_OSD_ERR("region alloc fail\n");
		return -OSD_SYS_ERR;
	} else {
		DISP_OSD_MSG("rgn addr:0x%x,size:0x%x", (u32)rgn_addr, rgn_size);
	}
	memset(rgn_addr, 0x0, rgn_size);

	for (i = 0; i < RGN_NUM; i++) {
		rgn_info[i].p_rgn = rgn_addr;
		rgn_info[i].b_free = true;
		rgn_addr += sizeof(struct OSD_RGN_FIELD_T);
	}
}

void osd_rgn_uninit(void)
{
	uint32_t i;

	kfree((void *)rgn_info[0].p_rgn);

	for (i = 0; i < RGN_NUM; i++ ) {
		rgn_info[i].p_rgn = NULL;
		rgn_info[i].b_free = true;
	}
}

void osd_close_plane_before_res_change(void)
{
	u32 osd_en;

	/*if osd enable,close osd first*/
	osd_en = _osd_plane_get_status();

	if (osd_en) {
		_osd_plane_enable(0);
		osd_dgi_mix_init(0);
	}
}


int osd_open_plane_after_res_change(void)
{
	u32 rgn_output_w = 0, rgn_output_h = 0;
	struct OSD_RGN_FIELD_T *rgn_addr;

	if (osd_drv->osd_cur_rgn_index < RGN_NUM)
	{
	rgn_addr = rgn_info[osd_drv->osd_cur_rgn_index].p_rgn;

	if (rgn_addr != NULL) {
		rgn_output_w = rgn_addr->ohw;
		rgn_output_h =  rgn_addr->ovw;
		
		DISP_OSD_MSG("cur rgn size after res chg is %d %d\n", 
			rgn_output_w, rgn_output_h);

	if (rgn_output_w == 0 || rgn_output_h == 0)
		return -OSD_FLOW_ERR;
		}
	
	osd_scaler_config(true, rgn_output_w, rgn_output_h,
		osd_drv->osd_resolution.width, osd_drv->osd_resolution.height);
	}

	if (osd_drv->osd_en) {
		osd_dgi_mix_init(1);
		_osd_plane_enable(true);
	} else {
		_osd_plane_enable(false);
		osd_dgi_mix_init(0);
	}
	
}

void osd_fmt_config(struct osd_res_info *res)
{
	udelay(5);

	DISP_OSD_MSG("osd fmt config vtotal:%x htotal:%x\n",res->vtotal,res->htotal);
	_osd_base_set_hs_edge(1);
	
	_osd_base_set_vs_width(3);
	_osd_base_set_hs_width(1);
	
	_osd_base_set_ovt(res->vtotal);
	_osd_base_set_oht(res->htotal);

	_osd_base_set_scrn_hsize(res->width);
	_osd_base_set_scrn_vsize(res->height);

	_osd_base_set_path(4);

	_osd_base_set_prgs(res->is_progressive);
	_osd_base_set_auto_sw_en(1);
	
	osd_res_screen_start(res->res_mode);

	_osd_base_set_alpha_sel(0x1f);
	_osd_base_set_sram_type(0x6);

	_osd_plane_set_sync_thresh_hold(1);

	_osd_base_update(1);
	
}

void osd_fmt_init(struct osd_res_info *res)
{
	osd_fmt_config(res);
}


void osd_flip_in_vsync(struct osd_info *osd)
{

	int index;
	u32 rgn_addr =0;

	if (osd->dirty) {
			if (osd->layer_enable == true) {
				/*get new region*/
				index = osd_create_rgn(osd->src_x,osd->src_y,osd->src_w,osd->src_h,
					osd->src_addr,osd->clr_fmt,osd->src_pitch,
					osd->dst_x,osd->dst_y,osd->src_w,osd->src_h);
		
				if (index < 0) {
					DISP_OSD_ERR("create rgn fail\n");
					goto err;
				} else {
					rgn_addr = rgn_info[index].p_rgn;
				}
		
				_osd_plane_set_rgn_addr(rgn_addr);
		
				osd_scaler_config(true, osd->src_w,osd->src_h, osd->dst_w,osd->dst_h);
				
				/*if 3D, need to flip by left vsync*/
		
				if (osd_drv->res_change_status == OSD_RES_CHANGE_END) {
					osd_dgi_mix_init(1);
					_osd_plane_enable(true);
				} else {
					_osd_plane_enable(false);
					osd_dgi_mix_init(0);
				}
		
				osd_drv->osd_cur_rgn_index = index;

			} else {
				_osd_plane_enable(false);
				_osd_plane_set_rgn_addr(0);
				osd_scaler_config(false, osd->src_w,osd->src_h, osd->dst_w,osd->dst_h);
				
				osd_dgi_mix_init(0);
			}
			osd_drv->osd_en = osd->layer_enable;
	err:
		
			vosd_drv_write(0xfc009070, 0x40);
		
			mdelay(1);
		
			DISP_OSD_MSG("checksum :0x%x,0x%x\n",vosd_drv_read(0xfc009088),vosd_drv_read(0xfc00908c));
			DISP_OSD_MSG("rgn :0x%x,0x%x\n",vosd_drv_read(0xfc009324),vosd_drv_read(0xfc009328));
	}

}

void osd_flip(struct osd_info *osd)
{

	cnt_flip++;

	osd_fmt_init(&(osd_drv->osd_resolution));
	
	osd_drv->osd_info.layer_enable =  osd->layer_enable;
	osd_drv->osd_info.src_x = osd->src_x;
	osd_drv->osd_info.src_y = osd->src_y;
	osd_drv->osd_info.src_w = osd->src_w;
	osd_drv->osd_info.src_h = osd->src_h;
	osd_drv->osd_info.src_pitch = osd->src_pitch;
	osd_drv->osd_info.clr_fmt = osd->clr_fmt;
	osd_drv->osd_info.src_addr = osd->src_addr;

	osd_drv->osd_info.dst_x = osd->dst_x;
	osd_drv->osd_info.dst_y = osd->dst_y;
	osd_drv->osd_info.dst_w = osd->dst_w;
	osd_drv->osd_info.dst_h = osd->dst_h;
	osd_drv->osd_info.dirty = true;

	DISP_OSD_MSG("OSD-FLIP cnt=%d\n",cnt_flip);
	
	if(down_interruptible(&osd_update_mutex)) {
		DISP_OSD_ERR("down error");
	}

	osd_flip_in_vsync(&(osd_drv->osd_info));
	
	osd_drv->osd_info.dirty = false;

	
}


void vosd_set_mode(HDMI_VIDEO_RESOLUTION res)
{
	if (osd_drv->osd_resolution.res_mode != res) {
		
		osd_drv->osd_resolution.res_mode = res;
		
		osd_drv->osd_resolution.htotal = resolution_info_table[res].htotal;
		osd_drv->osd_resolution.vtotal = resolution_info_table[res].vtotal;
		osd_drv->osd_resolution.width = resolution_info_table[res].scrn_width;
		osd_drv->osd_resolution.height = resolution_info_table[res].scrn_height;
		osd_drv->osd_resolution.is_progressive = resolution_info_table[res].is_progressive;
		osd_drv->osd_resolution.is_hd = resolution_info_table[res].is_hd;
		
		osd_drv->res_change_status = OSD_RES_CHANGE_ENABLE;
	}
}

EXPORT_SYMBOL(vosd_set_mode);


void osd_rgn_status_change(void)
{
	u32 i;
	for (i = 0; i < RGN_NUM; i++) {
		if(i != osd_drv->osd_cur_rgn_index)
			rgn_info[i].b_free = true;
	}	
}

void clear_osd_irq(void) 
{
	/*0x1c000000, bit7 osd vsync interrupt*/
	vosd_drv_write(0xfc000004, (vosd_drv_read(0xfc000004) & (~(0x1 << 7))));
}

/*irqreturn_t osd_irq_handle(void)*/
void osd_irq_handle(void)
{
    DISP_OSD_MSG("osd irq handle\n");

	/*clear_osd_irq();*/

	/*resolution change*/
	if (osd_drv->res_change_status < OSD_RES_CHANGE_END) {
		if (osd_drv->res_change_status == OSD_RES_CHANGE_START)
			osd_drv->res_change_status = OSD_RES_PLANE_CLOSED;
		else if (osd_drv->res_change_status == OSD_RES_FMT_MODIFY_START)
			osd_drv->res_change_status = OSD_RES_FMT_MODIFIED;
		else if (osd_drv->res_change_status == OSD_RES_PLANE_REOPEN)
			osd_drv->res_change_status = OSD_RES_CHANGE_END;
		
		
		if (osd_drv->res_change_status == OSD_RES_CHANGE_ENABLE) {
			osd_close_plane_before_res_change();
			osd_drv->res_change_status = OSD_RES_CHANGE_START;
		} else if (osd_drv->res_change_status == OSD_RES_PLANE_CLOSED) {
			osd_fmt_config(&(osd_drv->osd_resolution));
			osd_drv->res_change_status = OSD_RES_FMT_MODIFY_START;
		} else if (osd_drv->res_change_status == OSD_RES_FMT_MODIFIED) {
			osd_open_plane_after_res_change();
			osd_drv->res_change_status = OSD_RES_PLANE_REOPEN;
		}
	}
	
	/*update shadow*/
	_osd_base_update(1);
	_osd_base_always_update(0);


	osd_rgn_status_change();
	up(&osd_update_mutex);
	
}
EXPORT_SYMBOL(osd_irq_handle);

void osd_clk_init(void)
{
	u32 val, osd_engine_clk_sel;

	val = vosd_drv_read(OSD_ENGINE_CLK_BASE);
	osd_engine_clk_sel = 2; /*syspll */
	vosd_drv_write(OSD_ENGINE_CLK_BASE, ((val & ~OSD_ENGINE_CLK) | (osd_engine_clk_sel << OSD_ENGINE_CLK_OFFSET) & OSD_ENGINE_CLK));
}

void osd_plane_init()
{
	_osd_plane_set_ycbcr790_en(true);
	
	_osd_plane_set_ycbcr_to_rgn_en(true);
	
	_osd_plane_set_hint_en(true);

	_osd_base_update(1);
	_osd_base_always_update(1);
	

}

void osd_scaler_init()
{
	
}

int osd_init(void)
{
	int ret;
	M4U_PORT_STRUCT portStruct;

	struct osd_res_info res;

	
	DISP_OSD_MSG("osd init start\n");
	/*osd irq registe: use hdmi rx vsync irq */
	#if 0
    if (request_irq(MT_OSD_IRQ_ID, osd_irq_handle, IRQF_TRIGGER_LOW, "mtkosd", NULL) < 0)
    {
    	DISP_OSD_ERR("register osd irq fail\n");
		return -OSD_IRQ_FAIL;
    }
	#endif

	/*clk*/
	osd_clk_init();

	/*var*/
	osd_drv = (struct osd_drv_info *)vmalloc(sizeof(struct osd_drv_info));
	osd_drv->osd_resolution.res_mode = HDMI_VIDEO_720x480p_60Hz;
	osd_drv->osd_resolution.htotal = resolution_info_table[osd_drv->osd_resolution.res_mode].htotal;
	osd_drv->osd_resolution.vtotal = resolution_info_table[osd_drv->osd_resolution.res_mode].vtotal;
	osd_drv->osd_resolution.height = resolution_info_table[osd_drv->osd_resolution.res_mode].scrn_height;
	osd_drv->osd_resolution.width = resolution_info_table[osd_drv->osd_resolution.res_mode].scrn_width;
	osd_drv->osd_resolution.is_progressive = resolution_info_table[osd_drv->osd_resolution.res_mode].is_progressive;
	osd_drv->osd_resolution.is_hd = resolution_info_table[osd_drv->osd_resolution.res_mode].is_hd;
	osd_drv->osd_info.dirty = false;
	osd_drv->osd_info.layer_enable = false;
	osd_drv->res_change_status = OSD_RES_CHANGE_END;
	osd_drv->osd_cur_rgn_index = 0xffff;
	osd_drv->osd_en = 0;

	/*maybe need a thread for resolution change*/

	/*osd rgn init*/
	ret = osd_rgn_init();
	/*osd fmt init*/
	osd_fmt_init(&(osd_drv->osd_resolution));

	/*osd scaler init*/
	osd_scaler_init();

	/*osd plane init*/
	osd_plane_init();


	/*m4u port config*/
	sema_init(&osd_update_mutex, 1);
	
	enable_clock(MT_CG_DISP0_SMI_COMMON , "OSD");
	enable_clock(MT_CG_OSD_BCLK, "OSD");
	enable_clock(MT_CG_OSD_DRAM, "OSD");
	enable_clock(MT_CG_OSD_AGENT, "OSD");
	enable_clock(MT_CG_OSD_PXL, "OSD");

	
	DISP_OSD_MSG("osd init end\n");

	return OSD_OK;
	

}

void osd_deinit(void)
{
	int ret;
	if (osd_drv != NULL) {
		vfree((void const *)osd_drv);
		DISP_OSD_ERR("free osd_drv\n");
		osd_drv = NULL;
	}

	if(down_interruptible(&osd_update_mutex)) {
		DISP_OSD_ERR("down error");
	}

	up(&osd_update_mutex); /*make sure all the cmd be done*/

	/*free region buf*/
	osd_rgn_uninit();

	disable_clock(MT_CG_OSD_PXL, "OSD");
	disable_clock(MT_CG_OSD_AGENT, "OSD");
	disable_clock(MT_CG_OSD_DRAM, "OSD");
	disable_clock(MT_CG_OSD_BCLK, "OSD");
	disable_clock(MT_CG_DISP0_SMI_COMMON , "OSD");
	
	DISP_OSD_MSG("osd deinit end\n");
}

