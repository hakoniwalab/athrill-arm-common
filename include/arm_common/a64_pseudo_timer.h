/*
 * Pseudo-code of the Generic Timer's registers: the counters and the
 * physical, the virtual and the EL2 timer. Whether an access is allowed is
 * the access rules' part.
 */
#ifndef ARM_COMMON_A64_PSEUDO_TIMER_H
#define ARM_COMMON_A64_PSEUDO_TIMER_H

#include "a64_profile.h"

#define A64_TIMER_ENABLE 1U
#define A64_TIMER_IMASK 2U
#define A64_TIMER_ISTATUS 4U

typedef enum {
	A64Timer_PHYSICAL = 0,		/* CNTP */
	A64Timer_VIRTUAL,		/* CNTV */
	A64Timer_HYPERVISOR,		/* CNTHP */
	A64Timer_NUM
} A64TimerType;

typedef enum {
	A64TimerRegister_NONE = 0,	/* not a register of a timer */
	A64TimerRegister_TVAL,
	A64TimerRegister_CTL,
	A64TimerRegister_CVAL,
} A64TimerRegisterType;

static inline A64TimerRegisterType a64_timer_register(uint32 id, A64TimerType *timer)
{
	switch (id) {
	case A64_SYSREG_CNTP_TVAL_EL0:
		*timer = A64Timer_PHYSICAL;
		return A64TimerRegister_TVAL;
	case A64_SYSREG_CNTP_CTL_EL0:
		*timer = A64Timer_PHYSICAL;
		return A64TimerRegister_CTL;
	case A64_SYSREG_CNTP_CVAL_EL0:
		*timer = A64Timer_PHYSICAL;
		return A64TimerRegister_CVAL;
	case A64_SYSREG_CNTV_TVAL_EL0:
		*timer = A64Timer_VIRTUAL;
		return A64TimerRegister_TVAL;
	case A64_SYSREG_CNTV_CTL_EL0:
		*timer = A64Timer_VIRTUAL;
		return A64TimerRegister_CTL;
	case A64_SYSREG_CNTV_CVAL_EL0:
		*timer = A64Timer_VIRTUAL;
		return A64TimerRegister_CVAL;
	case A64_SYSREG_CNTHP_TVAL_EL2:
		*timer = A64Timer_HYPERVISOR;
		return A64TimerRegister_TVAL;
	case A64_SYSREG_CNTHP_CTL_EL2:
		*timer = A64Timer_HYPERVISOR;
		return A64TimerRegister_CTL;
	case A64_SYSREG_CNTHP_CVAL_EL2:
		*timer = A64Timer_HYPERVISOR;
		return A64TimerRegister_CVAL;
	default:
		return A64TimerRegister_NONE;
	}
}

static inline uint32 a64_timer_ctl_id(A64TimerType timer)
{
	if (timer == A64Timer_PHYSICAL) {
		return A64_SYSREG_CNTP_CTL_EL0;
	}
	return (timer == A64Timer_VIRTUAL) ? A64_SYSREG_CNTV_CTL_EL0 : A64_SYSREG_CNTHP_CTL_EL2;
}

static inline uint32 a64_timer_cval_id(A64TimerType timer)
{
	if (timer == A64Timer_PHYSICAL) {
		return A64_SYSREG_CNTP_CVAL_EL0;
	}
	return (timer == A64Timer_VIRTUAL) ? A64_SYSREG_CNTV_CVAL_EL0 : A64_SYSREG_CNTHP_CVAL_EL2;
}

/* CNTVCT_EL0 = PhysicalCountInt() - CNTVOFF_EL2 */
static inline uint64 a64_virtual_counter(const TargetCoreType *core)
{
	return A64PhysicalCounter(core) - A64SysReg(core, A64_SYSREG_CNTVOFF_EL2);
}

/* The counter a timer compares with */
static inline uint64 a64_timer_counter(const TargetCoreType *core, A64TimerType timer)
{
	return (timer == A64Timer_VIRTUAL) ? a64_virtual_counter(core) : A64PhysicalCounter(core);
}

/* CTL.ISTATUS: enabled, and the counter has reached CVAL; it reads as 0 when disabled (UNKNOWN) */
static inline std_bool a64_timer_condition_met(const TargetCoreType *core, A64TimerType timer)
{
	if ((A64SysReg(core, a64_timer_ctl_id(timer)) & A64_TIMER_ENABLE) == 0U) {
		return FALSE;
	}
	return a64_timer_counter(core, timer) >= A64SysReg(core, a64_timer_cval_id(timer));
}

/* The timer's interrupt, a level */
static inline std_bool a64_timer_interrupt(const TargetCoreType *core, A64TimerType timer)
{
	if ((A64SysReg(core, a64_timer_ctl_id(timer)) & A64_TIMER_IMASK) != 0U) {
		return FALSE;
	}
	return a64_timer_condition_met(core, timer);
}

/*
 * How many counts are left until the timer's interrupt changes by itself:
 * the counter reaches CVAL or, after that, starts again at 0. 0: never.
 */
static inline uint64 a64_timer_counts_to_change(const TargetCoreType *core, A64TimerType timer)
{
	uint64 counter = a64_timer_counter(core, timer);

	if ((A64SysReg(core, a64_timer_ctl_id(timer)) & (A64_TIMER_ENABLE | A64_TIMER_IMASK)) != A64_TIMER_ENABLE) {
		return 0U;
	}
	if (a64_timer_condition_met(core, timer)) {
		return 0U - counter;
	}
	return A64SysReg(core, a64_timer_cval_id(timer)) - counter;
}

/*
 * TVAL reads as (CVAL - counter)<31:0>
 */
static inline uint64 a64_timer_read(const TargetCoreType *core, A64TimerType timer, A64TimerRegisterType reg)
{
	uint64 ctl;

	switch (reg) {
	case A64TimerRegister_TVAL:
		return (A64SysReg(core, a64_timer_cval_id(timer)) - a64_timer_counter(core, timer)) & 0xFFFFFFFFU;
	case A64TimerRegister_CTL:
		ctl = A64SysReg(core, a64_timer_ctl_id(timer));
		return a64_timer_condition_met(core, timer) ? (ctl | A64_TIMER_ISTATUS) : ctl;
	default:
		return A64SysReg(core, a64_timer_cval_id(timer));
	}
}

/*
 * A write of TVAL: CVAL = SignExtend(value<31:0>, 64) + counter
 */
static inline void a64_timer_write(TargetCoreType *core, A64TimerType timer, A64TimerRegisterType reg, uint64 value)
{
	switch (reg) {
	case A64TimerRegister_TVAL:
		A64SysRegWrite(core, a64_timer_cval_id(timer),
			(uint64)(sint64)(sint32)(uint32)value + a64_timer_counter(core, timer));
		break;
	case A64TimerRegister_CTL:
		A64SysRegWrite(core, a64_timer_ctl_id(timer), value & (A64_TIMER_ENABLE | A64_TIMER_IMASK));
		break;
	default:
		A64SysRegWrite(core, a64_timer_cval_id(timer), value);
		break;
	}
}

#endif /* ARM_COMMON_A64_PSEUDO_TIMER_H */
