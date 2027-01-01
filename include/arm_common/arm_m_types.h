/*
 * The M profile's exception model: its exception numbers, register bits
 * and state (ArmMStateType). A target's arm_target_profile.h includes this
 * to hold the state in its core; the model is in arm_m_exception.h.
 *
 * These structures are part of the target's core, which Athrill's C and
 * C++ files share: their flags are std_bool (int in both languages), not
 * bool, which Athrill's std_types.h makes an int in C while C++'s bool is
 * one byte; with bool the two languages would lay the core out
 * differently.
 */
#ifndef ARM_COMMON_ARM_M_TYPES_H
#define ARM_COMMON_ARM_M_TYPES_H

#include "arm_types.h"

/* Exception numbers */
#define ARM_M_EXC_RESET		1U
#define ARM_M_EXC_NMI		2U
#define ARM_M_EXC_HARDFAULT	3U
#define ARM_M_EXC_MEMMANAGE	4U
#define ARM_M_EXC_BUSFAULT	5U
#define ARM_M_EXC_USAGEFAULT	6U
#define ARM_M_EXC_SVCALL	11U
#define ARM_M_EXC_DEBUGMON	12U
#define ARM_M_EXC_PENDSV	14U
#define ARM_M_EXC_SYSTICK	15U
#define ARM_M_EXC_IRQ0		16U
#define ARM_M_EXC_NUM		512U	/* the architecture's limit (16 + 496 interrupts) */
#define ARM_M_NO_PENDING	512	/* pending_group: no pending exception (below any priority) */

/* CONTROL */
#define ARM_M_CONTROL_NPRIV	(1U << 0)
#define ARM_M_CONTROL_SPSEL	(1U << 1)
#define ARM_M_CONTROL_FPCA	(1U << 2)

/* MMFSR (CFSR<7:0>) */
#define ARM_M_MMFSR_IACCVIOL	(1U << 0)
#define ARM_M_MMFSR_DACCVIOL	(1U << 1)
#define ARM_M_MMFSR_MUNSTKERR	(1U << 3)
#define ARM_M_MMFSR_MSTKERR	(1U << 4)
#define ARM_M_MMFSR_MLSPERR	(1U << 5)
#define ARM_M_MMFSR_MMARVALID	(1U << 7)
#define ARM_M_MPU_MAX_REGIONS	16U

/* BFSR (CFSR<15:8>), in the combined CFSR bit positions */
#define ARM_M_BFSR_PRECISERR	(1U << 9)
#define ARM_M_BFSR_BFARVALID	(1U << 15)

/* UFSR (CFSR<31:16>), before shifting into the combined CFSR */
#define ARM_M_UFSR_UNDEFINSTR	(1U << 0)
#define ARM_M_UFSR_INVSTATE	(1U << 1)
#define ARM_M_UFSR_INVPC	(1U << 2)
#define ARM_M_UFSR_NOCP		(1U << 3)
#define ARM_M_UFSR_UNALIGNED	(1U << 8)
#define ARM_M_UFSR_DIVBYZERO	(1U << 9)
#define ARM_M_HFSR_FORCED	(1U << 30)

/* FPCCR */
#define ARM_M_FPCCR_LSPACT	(1U << 0)
#define ARM_M_FPCCR_USER	(1U << 1)
#define ARM_M_FPCCR_THREAD	(1U << 3)
#define ARM_M_FPCCR_HFRDY	(1U << 4)
#define ARM_M_FPCCR_MMRDY	(1U << 5)
#define ARM_M_FPCCR_BFRDY	(1U << 6)
#define ARM_M_FPCCR_MONRDY	(1U << 8)
#define ARM_M_FPCCR_LSPEN	(1U << 30)
#define ARM_M_FPCCR_ASPEN	(1U << 31)

/* CCR */
#define ARM_M_CCR_NONBASETHRDENA	(1U << 0)
#define ARM_M_CCR_DIV_0_TRP		(1U << 4)
#define ARM_M_CCR_STKALIGN		(1U << 9)

typedef struct {
	/* configuration of the implementation */
	uint32 num_irq;		/* external interrupts */
	uint32 priority_bits;	/* implemented priority bits (the top ones of 8) */
	std_bool have_fp;		/* the FP extension */
	/* execution state */
	std_bool handler_mode;	/* CurrentMode == Mode_Handler */
	uint32 sp_other;	/* the stack pointer that is not R[13] */
	uint32 control;
	uint32 primask;
	uint32 faultmask;
	uint32 basepri;
	uint32 ipsr;		/* IPSR<8:0>: the exception number */
	std_bool epsr_t;		/* EPSR.T: 0 makes the next instruction an INVSTATE UsageFault */
	std_bool event;		/* the event register (WFE, SEV) */
	std_bool lockup;
	std_bool pending_check;	/* the exception to take may have changed: set by a change of pending,
				 * enabled, priority or active state; cleared once none is to take */
	std_bool priority_check;	/* only the execution priority may have changed (MSR, CPS): the
				 * pending exception of the last check is compared with it */
	sint32 pending_group;	/* the group priority of the enabled pending exception of the highest
				 * priority at the last check; ARM_M_NO_PENDING: none */
	/* exceptions */
	uint8 active[ARM_M_EXC_NUM];
	uint8 pending[ARM_M_EXC_NUM];
	uint8 enabled[ARM_M_EXC_NUM];	/* NVIC_ISER for interrupts; SHCSR for MemManage, BusFault, UsageFault */
	uint8 priority[ARM_M_EXC_NUM];	/* the priority as written (unimplemented bits zero); fixed for 1..3 */
	/* system control */
	uint32 vtor;
	uint32 aircr_prigroup;
	uint32 ccr;
	uint32 scr;
	uint32 cfsr;
	uint32 hfsr;
	uint32 bfar;	/* BusFault Address Register; valid only with CFSR.BFARVALID */
	uint32 mmfar;
	uint32 mpu_regions;	/* implemented data regions */
	uint32 mpu_ctrl;
	uint32 mpu_rnr;
	uint32 mpu_rbar[ARM_M_MPU_MAX_REGIONS];
	uint32 mpu_rasr[ARM_M_MPU_MAX_REGIONS];
	uint32 cpacr;
	uint32 fpccr;
	uint32 fpcar;
	uint32 fpdscr;
} ArmMStateType;

/* SysTick, part of the SCS but kept apart from the exception model. */
typedef struct {
	uint32 csr;
	uint32 rvr;
	uint32 cvr;
	uint32 calib;
} ArmMSysTickType;

/* The CPUID base register, the writable bits of CCR, the identification of the implementation. */
typedef struct {
	uint32 cpuid;
	uint32 ccr_writable;
	std_bool reset_requested;	/* AIRCR.SYSRESETREQ written */
} ArmMScsConfigType;

#endif /* ARM_COMMON_ARM_M_TYPES_H */
