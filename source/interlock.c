#include "uam.h"
#include "abi.h"
#include <stdlib.h>
#include <string.h>

// Fragment shader interlock stuff

#define PT UINT64_C(0x70000)
#define RZ 0xFF

#define BEGIN_MARK UINT64_C(0xe26000fffff00040)
#define END_MARK   UINT64_C(0xe26000ffffe00040)
#define KIL        UINT64_C(0xe33000000000000f)
#define PRED_MASK  (UINT64_C(0xf) << 16)

#define CAL   UINT64_C(0xe260000000000040)
#define BRA   UINT64_C(0xe24000000000000f)
#define RET   UINT64_C(0xe32000000000000f)
#define NOP   UINT64_C(0x50b0000000070f00)
#define NOT_P0 (UINT64_C(8) << 16)
#define P0     UINT64_C(0)

enum
{
	AddrLo, AddrHi, Increment, Ticket, Temp0, Temp1, PredSave, NumRegs,
	// Only for shaders that discard before the end of the critical section
	KillPredSave = NumRegs, LaneMaskLo, LaneMaskHi, LaunchMask, NumDiscardRegs,
};

_Static_assert(!(AddrLo & 1) && !(LaneMaskLo & 1), "misaligned address registers");

enum
{
	SR_LANEID      = 0x00,
	SR_VIRTID      = 0x03,
	SR_TICKET      = 0x0f,
	SR_THREAD_KILL = 0x13,
	SR_AFFINITY    = 0x1c,
};

// A barrier must only be set by instructions that signal it or the next wait hangs.
#define SCHED_NO_BARRIER    UINT64_C(0x1ffef)
#define SCHED_WRITE_BARRIER UINT64_C(0x1f70f) // S2R, global loads, FLO
#define SCHED_READ_BARRIER  UINT64_C(0x1f8ef) // global atomics

typedef struct
{
	uint64_t* code;
	uint32_t num, cap;
	uint32_t base;
	unsigned slot;
	bool failed;
} Asm;

static void push(Asm* as, uint64_t word)
{
	if (as->num == as->cap)
	{
		uint32_t cap = 2*as->cap + 64;
		uint64_t* code = realloc(as->code, cap * sizeof(uint64_t));
		if (!code)
		{
			as->failed = true;
			return;
		}
		as->code = code;
		as->cap = cap;
	}
	as->code[as->num++] = word;
}

// Returns the byte position of the emitted instruction
static uint32_t emit_sched(Asm* as, uint64_t insn, uint64_t sched)
{
	if (as->slot == 3)
	{
		push(as, 0);
		as->slot = 0;
	}
	if (as->failed)
		return 0;
	as->code[as->num - 1 - as->slot] |= sched << (21*as->slot);
	push(as, insn);
	as->slot ++;
	return 8*(as->num - 1);
}

static uint32_t emit(Asm* as, uint64_t insn)
{
	return emit_sched(as, insn, SCHED_NO_BARRIER);
}

static uint32_t next_pos(const Asm* as)
{
	return 8*(as->num + (as->slot == 3 ? 1 : 0));
}

static void finish(Asm* as)
{
	while (as->slot != 3 && !as->failed)
		emit(as, NOP);
}

static void patch(Asm* as, uint32_t pos, uint32_t target)
{
	uint32_t offset = (target - (pos + 8)) & 0xffffff;
	if (!as->failed)
		as->code[pos/8] |= (uint64_t)offset << 20;
}

static void replace(Asm* as, uint32_t pos, uint64_t insn)
{
	if (as->failed)
		return;
	uint32_t i = pos/8, bundle = i &~ 3, shift = 21*((i & 3) - 1);
	as->code[bundle] &= ~(((UINT64_C(1) << 21) - 1) << shift);
	as->code[bundle] |= SCHED_NO_BARRIER << shift;
	as->code[i] = insn;
}

static uint64_t rd(const Asm* as, int reg) { return reg < 0 ? RZ : as->base + reg; }
static uint64_t ra(const Asm* as, int reg) { return rd(as, reg) << 8; }
static uint64_t rb(const Asm* as, int reg) { return rd(as, reg) << 20; }
static uint64_t rc(const Asm* as, int reg) { return rd(as, reg) << 39; }

static void s2r(Asm* as, int reg, unsigned sr)
{
	emit_sched(as, UINT64_C(0xf0c8000000000000) | PT | rd(as, reg) | ((uint64_t)sr << 20), SCHED_WRITE_BARRIER);
}

// The routines must keep every lane of the warp together

static void save_predicate(Asm* as, int reg)
{
	emit(as, NOP);                                                                             // lets P0 settle
	emit(as, UINT64_C(0x38a0000000100000) | PT | rd(as, reg) | ((uint64_t)RZ << 8));           // sel P0 ? RZ : 1
}

static void restore_predicate(Asm* as, int reg)
{
	emit(as, UINT64_C(0x5b64038000000007) | PT | ra(as, reg) | ((uint64_t)RZ << 20));          // isetp.eq P0
}

// Points LaneMask at the word of the current warp slot
static void lane_mask_address(Asm* as)
{
	uint64_t cbuf = UAM_GFX_INTERLOCK_COUNTERS_OFFSET / 4;
	s2r(as, Temp0, SR_VIRTID);
	emit(as, UINT64_C(0x3800000000000000) | PT | rd(as, LaneMaskLo) | ra(as, Temp0) | (UINT64_C(0x914) << 20));        // bfe SM
	emit(as, UINT64_C(0x3800000000000000) | PT | rd(as, Temp0) | ra(as, Temp0) | (UINT64_C(0x708) << 20));             // bfe warp
	emit(as, UINT64_C(0x5c18038000000000) | PT | rd(as, LaneMaskLo) | ra(as, LaneMaskLo) | rb(as, Temp0));             // iscadd 7
	emit(as, UINT64_C(0x1c00000000000000) | PT | rd(as, LaneMaskLo) | ra(as, LaneMaskLo) | (UINT64_C(0x10000) << 20)); // iadd32i
	emit(as, UINT64_C(0x4c18810000000000) | PT | rd(as, LaneMaskLo) | ra(as, LaneMaskLo) | (cbuf << 20));              // iscadd.cc
	emit(as, UINT64_C(0x4c10080000000000) | PT | rd(as, LaneMaskHi) | ((uint64_t)RZ << 8) | ((cbuf+1) << 20));         // iadd.x
}

static void prologue(Asm* as)
{
	emit(as, UINT64_C(0x50d9e38000000000) | PT | rd(as, LaunchMask));                                      // vote.any PT
	s2r(as, Temp0, SR_THREAD_KILL);
	emit(as, UINT64_C(0x5b6a038000000007) | PT | ra(as, Temp0) | ((uint64_t)RZ << 20));                    // isetp.ne P0
	emit(as, UINT64_C(0x50d9e00000000000) | PT | rd(as, Temp1));                                           // vote.any P0
	lane_mask_address(as);
	emit_sched(as, UINT64_C(0xeedc200000000000) | PT | ra(as, LaneMaskLo) | rd(as, Temp1), SCHED_READ_BARRIER); // stg
}

static void routine_begin(Asm* as)
{
	uint64_t cbuf = UAM_GFX_INTERLOCK_COUNTERS_OFFSET / 4;
	save_predicate(as, PredSave);
	s2r(as, Ticket, SR_TICKET);
	s2r(as, AddrHi, SR_AFFINITY);
	emit(as, UINT64_C(0x0400000000000000) | PT | rd(as, AddrLo) | ra(as, Ticket) | (UINT64_C(0x00ff) << 20));      // lop32i.and
	emit(as, UINT64_C(0x0400000000000000) | PT | rd(as, Increment) | ra(as, Ticket) | (UINT64_C(0xfe00) << 20));   // lop32i.and
	emit(as, UINT64_C(0x3828008001000000) | PT | rd(as, Ticket) | ra(as, Ticket));                                 // shr 16
	emit(as, UINT64_C(0x36f0000080800000) | PT | rd(as, AddrLo) | ra(as, AddrHi) | rc(as, AddrLo));                // bfi 8, 8
	emit(as, UINT64_C(0x1c00000000000000) | PT | rd(as, Increment) | ra(as, Increment) | (UINT64_C(0x200) << 20)); // iadd32i
	emit(as, UINT64_C(0x4c18810000000000) | PT | rd(as, AddrLo) | ra(as, AddrLo) | (cbuf << 20));                  // iscadd.cc
	emit(as, UINT64_C(0x4c10080000000000) | PT | rd(as, AddrHi) | ((uint64_t)RZ << 8) | ((cbuf+1) << 20));         // iadd.x
	s2r(as, Temp1, SR_THREAD_KILL);

	uint32_t loop = next_pos(as);
	emit(as, UINT64_C(0xef70000000000005) | PT | ra(as, AddrLo));                                                  // cctl.iv
	emit_sched(as, UINT64_C(0xeed4600000000000) | PT | rd(as, Temp0) | ra(as, AddrLo), SCHED_WRITE_BARRIER);       // ldg.cg
	emit(as, UINT64_C(0x3828008001000000) | PT | rd(as, Temp0) | ra(as, Temp0));                                   // shr 16
	emit(as, UINT64_C(0x5c47040000000000) | PT | rd(as, Temp0) | ra(as, Temp0) | rb(as, Ticket));                  // xor
	emit(as, UINT64_C(0x5c47010000000000) | PT | rd(as, Temp0) | ra(as, Temp0) | rb(as, Temp1));                   // and.inv
	emit(as, UINT64_C(0x5b64038000000007) | PT | ra(as, Temp0) | ((uint64_t)RZ << 20));                            // isetp.eq P0
	emit(as, UINT64_C(0x50d8000000000000) | PT | (uint64_t)RZ);                                                    // vote.all P0, P0
	patch(as, emit(as, BRA | NOT_P0), loop);
	restore_predicate(as, PredSave);
	emit(as, RET | PT);
}

static void routine_end(Asm* as)
{
	save_predicate(as, PredSave);
	// Elect the lowest lane that isn't a helper
	s2r(as, Temp0, SR_THREAD_KILL);
	s2r(as, Temp1, SR_LANEID);
	emit(as, UINT64_C(0x5c47070000000000) | PT | rd(as, Temp0) | ((uint64_t)RZ << 8) | rb(as, Temp0));          // not
	emit(as, UINT64_C(0x5b6a038000000007) | PT | ra(as, Temp0) | ((uint64_t)RZ << 20));                         // isetp.ne P0
	emit(as, UINT64_C(0x50d9e00000000000) | PT | rd(as, Temp0));                                                // vote.any P0
	emit_sched(as, UINT64_C(0x5c30000000000000) | PT | rd(as, Temp0) | rb(as, Temp0), SCHED_WRITE_BARRIER);     // flo
	emit(as, UINT64_C(0x5b64038000000007) | PT | ra(as, Temp0) | rb(as, Temp1));                                // isetp.eq P0
	emit(as, UINT64_C(0xef98000000070300));                                                                     // membar.vc
	emit_sched(as, UINT64_C(0xebf9000000000000) | P0 | ra(as, AddrLo) | rd(as, Increment), SCHED_READ_BARRIER); // red.add
	restore_predicate(as, PredSave);
	emit(as, RET | PT);
}

static void routine_discard(Asm* as, unsigned pred, uint32_t begin, uint32_t end)
{
	save_predicate(as, KillPredSave);
	emit(as, UINT64_C(0x50d9e00000000000) | PT | rd(as, Temp1) | ((uint64_t)pred << 39));                        // vote.any
	lane_mask_address(as);
	emit_sched(as, UINT64_C(0xeed4200000000000) | PT | rd(as, Temp0) | ra(as, LaneMaskLo), SCHED_WRITE_BARRIER); // ldg
	emit(as, UINT64_C(0x5c47020000000000) | PT | rd(as, Temp0) | ra(as, Temp0) | rb(as, Temp1));                 // or
	emit_sched(as, UINT64_C(0xeedc200000000000) | PT | ra(as, LaneMaskLo) | rd(as, Temp0), SCHED_READ_BARRIER);  // stg
	emit(as, UINT64_C(0x5b64038000000007) | PT | ra(as, Temp0) | rb(as, LaunchMask));                            // isetp.eq P0
	uint32_t skip = emit(as, BRA | NOT_P0);                                                                      // every lane agrees
	patch(as, emit(as, CAL), begin);
	patch(as, emit(as, CAL), end);
	patch(as, skip, next_pos(as));
	restore_predicate(as, KillPredSave);
	emit(as, UINT64_C(0xe33000000000000f) | ((uint64_t)pred << 16));                                             // KIL
	emit(as, RET | PT);
}

static bool is_insn(uint64_t insn, uint64_t op)
{
	return (insn &~ PRED_MASK) == (op &~ PRED_MASK);
}

bool uam_link_interlock(struct uam_program* prog)
{
	uint32_t num = prog->code_size / 8;
	const uint64_t* code = prog->code;

	bool found = false, ended = false, kills = false;
	for (uint32_t i = 0; i < num; i ++)
	{
		if ((i & 3) == 0)
			continue; // scheduling information
		if (is_insn(code[i], BEGIN_MARK))
			found = true;
		else if (is_insn(code[i], END_MARK))
			found = ended = true;
		else if (is_insn(code[i], KIL) && !ended)
			kills = true;
	}
	if (!found)
		return true;

	Asm as = { .base = (prog->num_gprs + 1) &~ 1u, .slot = 3 };
	if (kills)
	{
		prologue(&as);
		finish(&as);
	}
	uint32_t start = as.num;
	for (uint32_t i = 0; i < num && !as.failed; i ++)
		push(&as, code[i]);

	uint32_t begin = next_pos(&as);
	routine_begin(&as);
	finish(&as);
	uint32_t end = next_pos(&as);
	routine_end(&as);
	finish(&as);

	ended = false;
	for (uint32_t i = start; i < start + num && !as.failed; i ++)
	{
		if ((i & 3) == 0)
			continue;
		uint64_t insn = as.code[i];
		if (is_insn(insn, BEGIN_MARK) || is_insn(insn, END_MARK))
		{
			bool is_end = is_insn(insn, END_MARK);
			ended |= is_end;
			replace(&as, 8*i, CAL);
			patch(&as, 8*i, is_end ? end : begin);
		}
		else if (kills && !ended && is_insn(insn, KIL))
		{
			unsigned pred = (insn & PRED_MASK) >> 16;
			uint32_t stub = next_pos(&as);
			routine_discard(&as, pred, begin, end);
			finish(&as);
			replace(&as, 8*i, CAL);
			patch(&as, 8*i, stub);
		}
	}

	if (as.failed)
	{
		free(as.code);
		return false;
	}

	free(prog->code);
	prog->code = as.code;
	prog->code_size = 8*as.num;
	prog->num_gprs = as.base + (kills ? NumDiscardRegs : NumRegs);
	return true;
}
