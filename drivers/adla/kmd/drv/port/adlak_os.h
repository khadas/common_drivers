/*******************************************************************************
 * Copyright (C) 2022 Amlogic, Inc. All rights reserved.
 ******************************************************************************/

/*****************************************************************************/
/**
 *
 * @file adlak_os.h
 * @brief
 *
 * <pre>
 * MODIFICATION HISTORY:
 *
 * Ver   	Who				Date				Changes
 * ----------------------------------------------------------------------------
 * 1.00a shiwei.sun@amlogic.com	2022/04/06	Initial release
 * </pre>
 *
 ******************************************************************************/

#ifndef __ADLAK_OS_H__
#define __ADLAK_OS_H__

/***************************** Include Files *********************************/

#include "adlak_log.h"
#include "adlak_os_base.h"
#include "adlak_typedef.h"
#ifdef __cplusplus
extern "C" {
#endif

#define ADLAK_GFP_KERNEL GFP_KERNEL
#define ADLAK_IS_ALIGNED(x, a) IS_ALIGNED((x), (a))
#define ADLAK_ALIGN(a, b) ALIGN((a), (b))
#define ADLAK_ARRAY_SIZE(x) ARRAY_SIZE((x))
#define ADLAK_PAGE_SIZE PAGE_SIZE
#define ADLAK_PAGE_ALIGN(addr) PAGE_ALIGN((addr))
#define ADLAK_DIV_ROUND_UP(n, d) DIV_ROUND_UP((n), (d))
#define adlak_cant_sleep cant_sleep
#define adlak_might_sleep might_sleep

#ifndef CONFIG_ADLA_FREERTOS
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 0, 0)
#define adlak_access_ok(addr, size) access_ok(addr, size)
#else
#define adlak_access_ok(type, addr, size) access_ok(type, addr, size)
#endif
#endif

void *adlak_os_malloc(size_t size, uint32_t flag);
void *adlak_os_zalloc(size_t size, uint32_t flag);
void *adlak_os_calloc(size_t num, size_t size, uint32_t flag);
void  adlak_os_free(void *ptr);
void *adlak_os_vmalloc(size_t size, uint32_t flag);
void *adlak_os_vzalloc(size_t size, uint32_t flag);
void  adlak_os_vfree(void *ptr);
void *adlak_os_memset(void *dest, int ch, size_t count);
void *adlak_os_memcpy(void *dest, const void *src, size_t count);
int   adlak_os_memcmp(const void *lhs, const void *rhs, size_t count);
int   adlak_os_printf(const char *format, ...);
int   adlak_os_snprintf(char *buffer, ssize_t buf_size, const char *format, ...);
char *adlak_os_asprintf(gfp_t gfp, const char *fmt, ...);
void  adlak_os_msleep(unsigned int ms);
void  adlak_os_udelay(unsigned int us);

uintptr_t     adlak_os_msecs_to_jiffies(uintptr_t ms);
typedef void *adlak_os_mutex_t;
int           adlak_os_mutex_init(adlak_os_mutex_t *pmutex);
int           adlak_os_mutex_destroy(adlak_os_mutex_t *pmutex);
int           adlak_os_mutex_lock(adlak_os_mutex_t *pmutex);
int           adlak_os_mutex_unlock(adlak_os_mutex_t *pmutex);

typedef void *adlak_os_spinlock_t;
int           adlak_os_spinlock_init(adlak_os_spinlock_t *spinlock);
int           adlak_os_spinlock_destroy(adlak_os_spinlock_t *spinlock);
int           adlak_os_spinlock_lock(adlak_os_spinlock_t *spinlock);
int           adlak_os_spinlock_unlock(adlak_os_spinlock_t *spinlock);

typedef void *adlak_os_sema_t;
int adlak_os_sema_init(adlak_os_sema_t *psem, unsigned int max_count, unsigned int init_count);
int adlak_os_sema_destroy(adlak_os_sema_t *psem);
int adlak_os_sema_take(adlak_os_sema_t sem);
int adlak_os_sema_take_timeout(adlak_os_sema_t sem, unsigned int time_ms);
int adlak_os_sema_give(adlak_os_sema_t sem);
int adlak_os_sema_give_from_isr(adlak_os_sema_t sem);

// avoid CFI security check fail
#ifndef CONFIG_ADLA_FREERTOS
typedef struct timer_list *adlak_os_timer_cb_t;
typedef int (*adlak_thread_cb_func_t)(void *);
typedef void (*adlak_timer_cb_func_t)(adlak_os_timer_cb_t);
#else
typedef TimerHandle_t *adlak_os_timer_cb_t;
typedef void *(*adlak_thread_cb_func_t)(void *);
typedef void (*adlak_timer_cb_func_t)(adlak_os_timer_cb_t);
#endif
#ifndef CONFIG_ADLA_FREERTOS
typedef struct adlak_os_timer_inner {
    void *            param;  // the callback param must be after the struct timer_list timer
    struct timer_list timer;
    unsigned long     flags;
} adlak_os_timer_inner_t;
#else
typedef struct adlak_os_timer_inner {
    // struct timer_list timer;
    // unsigned long flags;

    TimerHandle_t timer;
    /*!< handle of timer*/
    unsigned int ms;
    /*!< Reserve */
    unsigned int autoreload;
    /*!< If uxAutoReload is set to pdTRUE, then the timer will expire repeatedly with a frequency
     * set by the xTimerPeriod parameter*/
    TimerCallbackFunction_t entry;
    /*!< callback*/
    void *param;
    /*!< callback param*/
} adlak_os_timer_inner_t;

#endif
typedef struct {
    void *       handle;
    unsigned int thrd_should_stop;
} adlak_os_thread_t;

int  adlak_os_thread_create(adlak_os_thread_t *pthrd, adlak_thread_cb_func_t, void *arg);
int  adlak_os_thread_join(adlak_os_thread_t *pthrd);
int  adlak_os_thread_detach(adlak_os_thread_t *pthrd, void (*thread_finalize)(void *), void *arg);
void adlak_os_thread_yield(void);

typedef void *adlak_os_timer_t;
int           adlak_os_timer_init(adlak_os_timer_t *ptim, adlak_timer_cb_func_t, void *param);
int           adlak_os_timer_destroy(adlak_os_timer_t *ptim);
int           adlak_os_timer_del(adlak_os_timer_t *ptim);

int adlak_os_timer_add(adlak_os_timer_t *ptim, unsigned int timeout_ms);
int adlak_os_timer_modify(adlak_os_timer_t *ptim, unsigned int timeout_ms);

int adlak_to_umd_sinal_init(uintptr_t *hd);
int adlak_to_umd_sinal_deinit(uintptr_t *hd);
int adlak_to_umd_sinal_wait(uintptr_t hd, unsigned int timeout_ms);
int adlak_to_umd_sinal_give(uintptr_t hd);

typedef ktime_t  adlak_os_ktime_t;
adlak_os_ktime_t adlak_os_ktime_get(void);
uintptr_t adlak_os_ktime_us_delta(const adlak_os_ktime_t later, const adlak_os_ktime_t earlier);
int64_t   adlak_os_get_mem_available(void);

void adlak_os_wmb(void);

#ifdef __cplusplus
}
#endif

#endif /* __ADLAK_OS_H__ end define*/
