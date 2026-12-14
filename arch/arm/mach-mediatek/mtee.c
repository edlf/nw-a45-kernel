// SPDX-License-Identifier: GPL-2.0
/*
 * Minimal client for MediaTek's in-house TEE (MTEE), as on the MT8590
 * (Sony NW-A45), after the vendor's drivers/misc/mediatek/trustzone.
 *
 * A call is an SMC with r0 = session, r1 = command, r2 = parameter types,
 * r3 = parameters and r4 = a buffer for the TEE's requests. While r1 comes
 * back non-zero, the TEE wants a service from Linux: r0 names it, and its
 * arguments and results are in the buffer. The call resumes with r0 = ~0
 * and r1 = the service's result. The TEE reaches the parameters and the
 * buffer through the linear map, so they must not live on a vmalloc'd
 * stack.
 *
 * Only what powering CPU0 down in sleep needs is here: the system calls,
 * the services the TEE may request, and the power-management session,
 * whose dormant call saves the secure state and executes the WFI.
 */

#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/semaphore.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "mediatek.h"

#define MTEE_SESSION_SYSTEM	0xffff1234
#define TZCMD_SYS_INIT		0
#define TZCMD_SYS_SESSION_CREATE 1
#define TZCMD_SYS_THREAD_CREATE	4

#define TZ_TA_PM_UUID		"387389fa-b2cf-11e2-856d-d485645c4310"
#define TZCMD_PM_CPU_DORMANT	1
#define TZCMD_PM_CPU_ERRATA_802022_WA 3

#define TZPT_VALUE_INPUT	1
#define TZPT_VALUE_OUTPUT	2
#define TZPT_MEM_INPUT		4
#define TZ_TYPES(a, b)		((a) | ((b) << 8))

#define TZ_SUCCESS		0
#define TZ_ERROR_NOT_SUPPORTED	0xffff000a
#define TZ_ERROR_OUT_OF_MEMORY	0xffff000c

#define REE_BUF_SIZE		128

enum ree_service {
	REE_PUTS = 1, REE_USLEEP,
	REE_MUTEX_CREATE, REE_MUTEX_DESTROY, REE_MUTEX_LOCK, REE_MUTEX_UNLOCK,
	REE_MUTEX_TRYLOCK, REE_MUTEX_ISLOCK,
	REE_SEM_CREATE, REE_SEM_DESTROY, REE_SEM_DOWN, REE_SEM_DOWN_TIMEOUT,
	REE_SEM_TRYDOWN, REE_SEM_UP,
	REE_REQUEST_IRQ, REE_ENABLE_IRQ, REE_ENABLE_CLOCK, REE_DISABLE_CLOCK,
	REE_THREAD_CREATE,
};

/* 12 bytes, as the vendor's MTEEC_PARAM: memref sets the size */
union mtee_param {
	struct { u32 buffer, size; } mem;
	struct { u32 handle, offset, size; } memref;
	struct { u32 a, b; } value;
};

/* all one call hands the TEE */
struct mtee_call {
	union mtee_param param[4];
	u32 buf[REE_BUF_SIZE / sizeof(u32)];
};

#define MTEE_THREAD_NAME	32
struct mtee_thread_info {
	u32 handle;
	char name[MTEE_THREAD_NAME];
};

static u32 pm_session;
static struct mtee_call *dormant_call;	/* made with the caches off */

static u32 mtee_call_tee(u32 session, u32 cmd, u32 types,
			 struct mtee_call *c, bool atomic);

static int mtee_thread(void *arg)
{
	struct mtee_thread_info *info = arg;
	struct mtee_call *c = kzalloc(sizeof(*c), GFP_KERNEL);
	u32 ret;

	if (!c) {
		kfree(info);
		return -ENOMEM;
	}
	/* a TEE thread: runs in the TEE for as long as the thread lives */
	c->param[0].value.a = info->handle;
	kfree(info);
	ret = mtee_call_tee(MTEE_SESSION_SYSTEM, TZCMD_SYS_THREAD_CREATE,
			    TZ_TYPES(TZPT_VALUE_INPUT, TZPT_VALUE_OUTPUT), c,
			    false);
	kfree(c);
	return ret;
}

static u32 mtee_service(u32 op, u32 *buf, bool atomic)
{
	u8 *b = (u8 *)buf;
	void *obj = (void *)buf[0];
	struct mtee_thread_info *info;

	if (atomic) {
		/* with interrupts and caches off: nothing that sleeps */
		return op == REE_PUTS ? TZ_SUCCESS : TZ_ERROR_NOT_SUPPORTED;
	}

	switch (op) {
	case REE_PUTS:
		b[REE_BUF_SIZE - 1] = 0;
		pr_info("mtee: %s", b);
		return TZ_SUCCESS;
	case REE_USLEEP:
		usleep_range(buf[0], buf[0] + 1);
		return TZ_SUCCESS;
	case REE_MUTEX_CREATE:
		obj = kmalloc(sizeof(struct mutex), GFP_KERNEL);
		if (!obj)
			return TZ_ERROR_OUT_OF_MEMORY;
		mutex_init(obj);
		buf[0] = (u32)obj;
		return TZ_SUCCESS;
	case REE_SEM_CREATE:
		obj = kmalloc(sizeof(struct semaphore), GFP_KERNEL);
		if (!obj)
			return TZ_ERROR_OUT_OF_MEMORY;
		sema_init(obj, buf[0]);
		buf[0] = (u32)obj;
		return TZ_SUCCESS;
	case REE_MUTEX_DESTROY:
	case REE_SEM_DESTROY:
		kfree(obj);
		return TZ_SUCCESS;
	case REE_MUTEX_LOCK:
		mutex_lock(obj);
		return TZ_SUCCESS;
	case REE_MUTEX_UNLOCK:
		mutex_unlock(obj);
		return TZ_SUCCESS;
	case REE_MUTEX_TRYLOCK:
		buf[0] = mutex_trylock(obj);
		return TZ_SUCCESS;
	case REE_MUTEX_ISLOCK:
		buf[0] = mutex_is_locked(obj);
		return TZ_SUCCESS;
	case REE_SEM_DOWN:
		/*
		 * TEE threads idle here for good: wait in slices, so the
		 * hung task detector does not take them for stuck.
		 */
		while (down_timeout(obj, 30 * HZ))
			;
		return TZ_SUCCESS;
	case REE_SEM_DOWN_TIMEOUT:
		buf[0] = down_timeout(obj, buf[1]);
		return TZ_SUCCESS;
	case REE_SEM_TRYDOWN:
		buf[0] = down_trylock(obj);
		return TZ_SUCCESS;
	case REE_SEM_UP:
		up(obj);
		return TZ_SUCCESS;
	case REE_THREAD_CREATE:
		info = kmemdup(buf, sizeof(*info), GFP_KERNEL);
		if (!info)
			return TZ_ERROR_OUT_OF_MEMORY;
		info->name[MTEE_THREAD_NAME - 1] = 0;
		if (IS_ERR(kthread_run(mtee_thread, info, "mtee-%s",
				       info->name))) {
			kfree(info);
			return TZ_ERROR_OUT_OF_MEMORY;
		}
		return TZ_SUCCESS;
	default:
		/* IRQs and clocks for secure drivers: none are needed here */
		pr_warn("mtee: service %u not provided\n", op);
		return TZ_ERROR_NOT_SUPPORTED;
	}
}

static u32 mtee_call_tee(u32 session, u32 cmd, u32 types,
			 struct mtee_call *c, bool atomic)
{
	register u32 r0 asm("r0") = session;
	register u32 r1 asm("r1") = cmd;
	register u32 r2 asm("r2") = types;
	register u32 r3 asm("r3") = (u32)c->param;
	register u32 r4 asm("r4") = (u32)c->buf;

	asm volatile(".arch_extension sec\n"
		     "smc	#0"
		     : "+r" (r0), "+r" (r1), "+r" (r2), "+r" (r3)
		     : "r" (r4)
		     : "memory");

	while (r1) {
		r1 = mtee_service(r0, c->buf, atomic);
		r0 = 0xffffffff;
		asm volatile(".arch_extension sec\n"
			     "smc	#0"
			     : "+r" (r0), "+r" (r1), "+r" (r2), "+r" (r3)
			     : "r" (r4)
			     : "memory");
	}

	return r0;
}

/* CPU0's last call before a power-down: interrupts and caches are off */
static int mtee_cpu_dormant(int mode)
{
	dormant_call->param[0].value.a = mode;
	return mtee_call_tee(pm_session, TZCMD_PM_CPU_DORMANT,
			     TZPT_VALUE_INPUT, dormant_call, true);
}

/* Cortex-A7 erratum 802022: park cores powered on while this is set */
static int mtee_cpu_errata_wake(int on)
{
	dormant_call->param[0].value.a = on;
	return mtee_call_tee(pm_session, TZCMD_PM_CPU_ERRATA_802022_WA,
			     TZPT_VALUE_INPUT, dormant_call, true);
}

static int __init mtee_init(void)
{
	struct mtee_call *c;
	char *uuid;
	u32 ret;

	c = kzalloc(sizeof(*c), GFP_KERNEL);
	dormant_call = kzalloc(sizeof(*dormant_call), GFP_KERNEL);
	uuid = kstrdup(TZ_TA_PM_UUID, GFP_KERNEL);
	if (!c || !dormant_call || !uuid) {
		ret = -ENOMEM;
		goto out;
	}

	ret = mtee_call_tee(MTEE_SESSION_SYSTEM, TZCMD_SYS_INIT, 0, c, false);
	pr_info("mtee: init: 0x%x\n", ret);
	if (ret) {
		ret = -EIO;
		goto out;
	}

	memset(c, 0, sizeof(*c));
	c->param[0].mem.buffer = (u32)uuid;
	c->param[0].mem.size = strlen(uuid) + 1;
	ret = mtee_call_tee(MTEE_SESSION_SYSTEM, TZCMD_SYS_SESSION_CREATE,
			    TZ_TYPES(TZPT_MEM_INPUT, TZPT_VALUE_OUTPUT), c,
			    false);
	pr_info("mtee: pm session: 0x%x, handle 0x%x\n", ret,
		c->param[1].value.a);
	if (ret) {
		ret = -EIO;
		goto out;
	}
	pm_session = c->param[1].value.a;

	mt8590_pm_set_tee(mtee_cpu_dormant, mtee_cpu_errata_wake);
	ret = 0;
out:
	kfree(uuid);
	kfree(c);
	if (ret) {
		kfree(dormant_call);
		dormant_call = NULL;
	}
	return ret;
}
module_init(mtee_init);

/* no exit: the TEE's threads run this module's code for good */

MODULE_DESCRIPTION("MediaTek in-house TEE client, for CPU power-down");
MODULE_LICENSE("GPL");
