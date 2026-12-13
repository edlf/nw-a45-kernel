#ifndef __DISP_OSD_CORE__
#define __DISP_OSD_CORE__
#include "disp_osd_hw.h"
#include "linux/hdmitx.h"
#include "smi_common.h"

#define DISP_OSD_LOG_EN 0
#define DISP_OSD_ERR(string, args...) pr_err("[OSD] mt8590 "string,##args)
#define DISP_OSD_MSG(string, args...)  if(DISP_OSD_LOG_EN >= 1) pr_err("[OSD] mt8590 "string,##args)

struct resolution_info {
	u32 htotal;
	u32 vtotal;
	u32 scrn_width;
	u32 scrn_height;
	u32 frequency;
	bool is_progressive;
	bool is_hd;
};

typedef enum {
   OSD_OK = 0,
   OSD_INV_PARA,
   OSD_SYS_ERR,
   OSD_FLOW_ERR,
   OSD_IRQ_FAIL,
} SYNC_STATUS;


typedef enum
{
	OSD_CM_YCBCR_CLUT2,
	OSD_CM_YCBCR_CLUT4,
	OSD_CM_YCBCR_CLUT8,
	OSD_CM_RESERVED_0,
	OSD_CM_CBYCR565_DIRECT16 = OSD_CM_RESERVED_0,
	OSD_CM_CBYCRY422_DIRECT16,
	OSD_CM_AYCBCR1555_DIRECT16 = OSD_CM_CBYCRY422_DIRECT16,
	OSD_CM_YCBYCR422_DIRECT16,
	OSD_CM_AYCBCR4444_DIRECT16 = OSD_CM_YCBYCR422_DIRECT16,
	OSD_CM_AYCBCR8888_DIRECT32,
	OSD_CM_RESERVED_1,
	OSD_CM_RGB_CLUT2,
	OSD_CM_RGB_CLUT4,
	OSD_CM_RGB_CLUT8,
	OSD_CM_RGB565_DIRECT16,
	OSD_CM_ARGB1555_DIRECT16,
	OSD_CM_ARGB4444_DIRECT16,
	OSD_CM_ARGB8888_DIRECT32,
	OSD_CM_RESERVED_2
}OSD_COLOR_MODE_T;


struct osd_info {
	bool layer_enable;
	bool dirty;
	
	u32 src_x;
	u32 src_y;
	u32 src_w;
	u32 src_h;
	u32 src_pitch;
	u32 clr_fmt;
	u32 src_addr;

	u32 dst_x;
	u32 dst_y;
	u32 dst_w;
	u32 dst_h;
};

struct osd_res_info {
	uint16_t htotal;
	uint16_t vtotal;
	uint16_t width;
	uint16_t height;
	uint16_t frequency;
	bool is_progressive;
	bool is_hd;
	HDMI_VIDEO_RESOLUTION res_mode;
};

enum osd_res_change_status {
	OSD_RES_CHANGE_ENABLE,
	OSD_RES_CHANGE_START,
	OSD_RES_PLANE_CLOSED,
	OSD_RES_FMT_MODIFY_START,
	OSD_RES_FMT_MODIFIED,
	OSD_RES_PLANE_REOPEN,
	OSD_RES_CHANGE_END,
};

struct osd_drv_info {
	struct osd_info osd_info;
	struct osd_res_info osd_resolution;
	enum osd_res_change_status res_change_status;
	u32 osd_en;
	u32 osd_cur_rgn_index;
};

extern void osd_flip(struct osd_info *osd);
extern int osd_init(void);
extern void osd_deinit(void);
extern void osd_irq_handle(void);
extern void vosd_set_mode(HDMI_VIDEO_RESOLUTION res);




#endif
