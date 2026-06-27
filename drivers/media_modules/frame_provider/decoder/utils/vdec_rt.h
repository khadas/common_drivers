/*
 * Copyright (C) 2024 Amlogic, Inc. All rights reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 * Description:
 *   PREEMPT_RT spinlock compatibility wrappers for video decoder drivers.
 */
#ifndef _VDEC_RT_H_
#define _VDEC_RT_H_

#include <linux/spinlock.h>

#ifdef CONFIG_PREEMPT_RT
typedef raw_spinlock_t vdec_spinlock_t;
#define VDEC_DEFINE_SPINLOCK(lock)        DEFINE_RAW_SPINLOCK(lock)
#define vdec_spin_lock_init(lock)         raw_spin_lock_init(lock)
#define vdec_spin_lock_irqsave(lock, flags)    raw_spin_lock_irqsave(lock, flags)
#define vdec_spin_unlock_irqrestore(lock, flags) raw_spin_unlock_irqrestore(lock, flags)
#define vdec_spin_lock_irq(lock)          raw_spin_lock_irq(lock)
#define vdec_spin_unlock_irq(lock)        raw_spin_unlock_irq(lock)
#define vdec_spin_lock(lock)              raw_spin_lock(lock)
#define vdec_spin_unlock(lock)            raw_spin_unlock(lock)
#define vdec_spin_lock_bh(lock)           raw_spin_lock_bh(lock)
#define vdec_spin_unlock_bh(lock)         raw_spin_unlock_bh(lock)
#define vdec_spin_trylock(lock)           raw_spin_trylock(lock)
#define vdec_spin_is_locked(lock)         raw_spin_is_locked(lock)
#else
typedef spinlock_t vdec_spinlock_t;
#define VDEC_DEFINE_SPINLOCK(lock)        DEFINE_SPINLOCK(lock)
#define vdec_spin_lock_init(lock)         spin_lock_init(lock)
#define vdec_spin_lock_irqsave(lock, flags)    spin_lock_irqsave(lock, flags)
#define vdec_spin_unlock_irqrestore(lock, flags) spin_unlock_irqrestore(lock, flags)
#define vdec_spin_lock_irq(lock)          spin_lock_irq(lock)
#define vdec_spin_unlock_irq(lock)        spin_unlock_irq(lock)
#define vdec_spin_lock(lock)              spin_lock(lock)
#define vdec_spin_unlock(lock)            spin_unlock(lock)
#define vdec_spin_lock_bh(lock)           spin_lock_bh(lock)
#define vdec_spin_unlock_bh(lock)         spin_unlock_bh(lock)
#define vdec_spin_trylock(lock)           spin_trylock(lock)
#define vdec_spin_is_locked(lock)         spin_is_locked(lock)
#endif

#endif /* _VDEC_RT_H_ */
