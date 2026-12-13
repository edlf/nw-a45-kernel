/*
 * icx_nvp_wrapper.c -- ICX NVP driver wrapper
 *
 * Copyright 2016,2017 Sony Corporation.
 *
 */

#ifdef CONFIG_ICX_NVP_WRAPPER

#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/icx_nvp_wrapper.h>

static struct icx_nvp_func_table icx_nvp_func = {
	.icx_nvp_write = NULL,
	.icx_nvp_read = NULL,
};

int register_icx_nvp_func(struct icx_nvp_func_table *regi_func)
{
    if (!regi_func) {
        return -1;
    }
	icx_nvp_func.icx_nvp_write = regi_func->icx_nvp_write;
	icx_nvp_func.icx_nvp_read  = regi_func->icx_nvp_read;
	return 0;
}
EXPORT_SYMBOL(register_icx_nvp_func);

int icx_nvp_write_data_wrapper(int zn, unsigned char *buf, int size)
{
	if (icx_nvp_func.icx_nvp_write) {
		return icx_nvp_func.icx_nvp_write(zn, buf, size);
	}
	return -1;
}

int icx_nvp_read_data_wrapper(int zn, unsigned char *buf, int size)
{
	if (icx_nvp_func.icx_nvp_read) {
		return icx_nvp_func.icx_nvp_read(zn, buf, size);
	}
	return -1;
}
#endif /* CONFIG_ICX_NVP_WRAPPER */

