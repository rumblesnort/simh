/* sparc_cpu.c: SPARC v9 / UltraSPARC-IIi CPU simulator

   Copyright (c) 2026, Richard Fogle
   SPDX-License-Identifier: BSD-3-Clause

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are met:

   1. Redistributions of source code must retain the above copyright notice,
      this list of conditions and the following disclaimer.
   2. Redistributions in binary form must reproduce the above copyright notice,
      this list of conditions and the following disclaimer in the documentation
      and/or other materials provided with the distribution.
   3. Neither the name of the copyright holder nor the names of its
      contributors may be used to endorse or promote products derived from
      this software without specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
   AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
   ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
   LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
   CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
   SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
   INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
   CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
   ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
   POSSIBILITY OF SUCH DAMAGE.

   Clean-Room Sources Cited:
     [SPARCV9] The SPARC Architecture Manual, Version 9 (SPARC International, 1994)
     [US2I]    UltraSPARC-IIi User's Manual (Sun Microsystems, Part No. 805-0087)
*/

#include "sparc_defs.h"
#include <stdlib.h>
#include <string.h>

SPARC_CPU sparc_cpu;
volatile t_bool sparc_halt_req = FALSE;
uint8 *sparc_mem = NULL;
t_uint64 sparc_mem_size = SPARC_INITMEMSIZE;

static t_bool trap_taken = FALSE;
static t_bool ctrl_transfer = FALSE;
static t_uint64 next_pc_val = 0;
static t_uint64 next_npc_val = 0;

static t_stat cpu_ex(t_value *vptr, t_addr addr, UNIT *uptr, int32 sw);
static t_stat cpu_dep(t_value val, t_addr addr, UNIT *uptr, int32 sw);
static t_stat cpu_reset(DEVICE *dptr);
static t_stat cpu_set_size(UNIT *uptr, int32 val, CONST char *cptr, void *desc);
static t_stat mmu_reset(DEVICE *dptr);

UNIT cpu_unit = { UDATA(NULL, UNIT_FIX | UNIT_BINK, SPARC_INITMEMSIZE) };

REG cpu_reg[] = {
    { HRDATAD(PC,       sparc_cpu.pc,         64, "Program counter") },
    { HRDATAD(NPC,      sparc_cpu.npc,        64, "Next program counter") },
    { HRDATAD(PSTATE,   sparc_cpu.pstate,     16, "Processor state") },
    { HRDATAD(CCR,      sparc_cpu.ccr,         8, "Condition codes") },
    { HRDATAD(ASI,      sparc_cpu.asi,         8, "Address space identifier") },
    { HRDATAD(Y,        sparc_cpu.y,          64, "Y register") },
    { HRDATAD(PIL,      sparc_cpu.pil,         4, "Processor interrupt level") },
    { HRDATAD(TL,       sparc_cpu.tl,          3, "Trap level") },
    { HRDATAD(TBA,      sparc_cpu.tba,        64, "Trap base address") },
    { HRDATAD(CWP,      sparc_cpu.cwp,         3, "Current window pointer") },
    { HRDATAD(CANSAVE,  sparc_cpu.cansave,     3, "Cansave windows") },
    { HRDATAD(CANREST,  sparc_cpu.canrestore,  3, "Canrestore windows") },
    { HRDATAD(OTHERWIN, sparc_cpu.otherwin,    3, "Other windows") },
    { HRDATAD(CLEANWIN, sparc_cpu.cleanwin,    3, "Clean windows") },
    { HRDATAD(WSTATE,   sparc_cpu.wstate,      6, "Window state") },
    { HRDATAD(FPRS,     sparc_cpu.fprs,        3, "FP registers state") },
    { HRDATAD(FSR,      sparc_cpu.fsr,        64, "FP state register") },
    { HRDATAD(TICK,     sparc_cpu.tick,       64, "Tick counter") },
    { HRDATAD(TICKCMPR, sparc_cpu.tick_cmpr,  64, "Tick compare") },
    { HRDATAD(SOFTINT,  sparc_cpu.softint,    17, "Soft interrupt") },
    { HRDATAD(LSU,      sparc_cpu.lsu_ctrl,   64, "LSU control register") },
    { HRDATAD(G1,       sparc_cpu.r_g_norm[1],64, "Global 1") },
    { HRDATAD(G2,       sparc_cpu.r_g_norm[2],64, "Global 2") },
    { HRDATAD(G3,       sparc_cpu.r_g_norm[3],64, "Global 3") },
    { HRDATAD(G4,       sparc_cpu.r_g_norm[4],64, "Global 4") },
    { HRDATAD(G5,       sparc_cpu.r_g_norm[5],64, "Global 5") },
    { HRDATAD(G6,       sparc_cpu.r_g_norm[6],64, "Global 6") },
    { HRDATAD(G7,       sparc_cpu.r_g_norm[7],64, "Global 7") },
    { NULL }
};

MTAB cpu_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, SPARC_MACH_CPU_DESC, NULL, NULL, NULL, NULL, "Display CPU configuration" },
    { MTAB_XTD | MTAB_VDV, 64u * 1024u * 1024u,  NULL, "64M",  &cpu_set_size },
    { MTAB_XTD | MTAB_VDV, 128u * 1024u * 1024u, NULL, "128M", &cpu_set_size },
    { MTAB_XTD | MTAB_VDV, 256u * 1024u * 1024u, NULL, "256M", &cpu_set_size },
    { MTAB_XTD | MTAB_VDV, 512u * 1024u * 1024u, NULL, "512M", &cpu_set_size },
    { 0 }
};

static const char *cpu_description(DEVICE *dptr)
{
    (void)dptr;
    return SPARC_MACH_CPU_DESC;
}

static const char *mmu_description(DEVICE *dptr)
{
    (void)dptr;
    return "UltraSPARC 64-entry iTLB / 64-entry dTLB MMU (ASI 0x45/0x50-0x5F)";
}

DEVICE cpu_dev = {
    "CPU", &cpu_unit, cpu_reg, cpu_mod,
    1, 16, 41, 4, 16, 32,
    &cpu_ex, &cpu_dep, &cpu_reset,
    NULL, NULL, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &cpu_description
};

static MTAB mmu_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, "UltraSPARC 64-entry iTLB / 64-entry dTLB MMU (ASI 0x45/0x50-0x5F)", NULL, NULL, NULL, NULL, "Display MMU configuration" },
    { 0 }
};

UNIT mmu_unit = { UDATA(NULL, 0, 0) };
DEVICE mmu_dev = {
    "MMU", &mmu_unit, NULL, mmu_mod,
    1, 16, 41, 4, 16, 64,
    NULL, NULL, &mmu_reset,
    NULL, NULL, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &mmu_description
};

static t_stat cpu_set_size(UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
    t_uint64 new_sz = (t_uint64)(uint32)val;
    uint8 *new_mem;
    if (new_sz < SPARC_MINMEMSIZE || new_sz > SPARC_MAXMEMSIZE)
        return SCPE_ARG;
    new_mem = (uint8 *)calloc(1, (size_t)new_sz);
    if (!new_mem)
        return SCPE_MEM;
    free(sparc_mem);
    sparc_mem = new_mem;
    sparc_mem_size = new_sz;
    uptr->capac = (uint32)new_sz;
    return SCPE_OK;
}

static t_stat cpu_ex(t_value *vptr, t_addr addr, UNIT *uptr, int32 sw)
{
    t_uint64 val = 0;
    if (!sparc_phys_read((t_uint64)addr, 4, &val))
        return SCPE_NXM;
    *vptr = val;
    return SCPE_OK;
}

static t_stat cpu_dep(t_value val, t_addr addr, UNIT *uptr, int32 sw)
{
    if (!sparc_phys_write((t_uint64)addr, 4, (t_uint64)val))
        return SCPE_NXM;
    return SCPE_OK;
}

static t_stat mmu_reset(DEVICE *dptr)
{
    memset(&sparc_cpu.immu, 0, sizeof(sparc_cpu.immu));
    memset(&sparc_cpu.dmmu, 0, sizeof(sparc_cpu.dmmu));
    memset(sparc_cpu.itlb, 0, sizeof(sparc_cpu.itlb));
    memset(sparc_cpu.dtlb, 0, sizeof(sparc_cpu.dtlb));
    sparc_cpu.itlb_rr = 0;
    sparc_cpu.dtlb_rr = 0;
    sparc_cpu.lsu_ctrl = 0;
    return SCPE_OK;
}

static t_stat cpu_reset(DEVICE *dptr)
{
    if (!sparc_mem) {
        sparc_mem = (uint8 *)calloc(1, (size_t)sparc_mem_size);
        if (!sparc_mem)
            return SCPE_MEM;
    }
    memset(&sparc_cpu, 0, sizeof(sparc_cpu));
    sparc_cpu.pc = 0x1FFF0000020ULL;
    sparc_cpu.npc = 0x1FFF0000024ULL;
    sparc_cpu.pstate = PSTATE_PRIV | PSTATE_RED | PSTATE_PEF;
    sparc_cpu.ver = SPARC_MACH_VER;
    sparc_cpu.cleanwin = SPARC_MAXWIN;
    sparc_cpu.cansave = SPARC_MAXWIN - 1;
    sparc_cpu.tick_cmpr = (1ULL << 63); /* disabled */
    mmu_reset(&mmu_dev);
    sim_brk_types = sim_brk_dflt = SWMASK('E');
    return SCPE_OK;
}

void sparc_trap(SPARC_CPU *cpu, uint32 tt)
{
    t_uint64 tstate;
    uint32 tl;

    if (cpu->tl >= SPARC_MAXTL) {
        /* RED_state */
        cpu->pstate |= PSTATE_RED | PSTATE_PRIV;
        cpu->pstate &= ~(PSTATE_IE | PSTATE_AM);
        cpu->tl = SPARC_MAXTL;
        cpu->pc = 0x1FFF0000000ULL + ((t_uint64)TT_RED_EX << 5);
        cpu->npc = cpu->pc + 4;
        trap_taken = TRUE;
        return;
    }

    tl = ++cpu->tl;
    tstate = ((t_uint64)(cpu->ccr & 0xFFu) << 32) |
             ((t_uint64)(cpu->asi & 0xFFu) << 24) |
             ((t_uint64)(cpu->pstate & PSTATE_MASK) << 8) |
             (t_uint64)(cpu->cwp & SPARC_MAXWIN);

    cpu->tpc[tl] = cpu->pc;
    cpu->tnpc[tl] = cpu->npc;
    cpu->tstate[tl] = tstate;
    cpu->tt[tl] = tt;

    cpu->pstate &= ~(PSTATE_IE | PSTATE_AM | PSTATE_AG | PSTATE_MG | PSTATE_IG);
    cpu->pstate |= PSTATE_PRIV;
    if (cpu->pstate & PSTATE_TLE)
        cpu->pstate |= PSTATE_CLE;
    else
        cpu->pstate &= ~PSTATE_CLE;

    if (tt == TT_INT_VEC)
        cpu->pstate |= PSTATE_IG;
    else if (tt == TT_FAST_IMMU_MISS || tt == TT_FAST_DMMU_MISS || tt == TT_FAST_DMMU_PROT)
        cpu->pstate |= PSTATE_MG;
    else
        cpu->pstate |= PSTATE_AG;

    /* Spill/fill traps advance/retreat CWP to the window being spilled/filled */
    if (tt >= TT_SPILL_0N && tt <= 0xBFu)
        cpu->cwp = (cpu->cwp + cpu->cansave + 2u) & SPARC_MAXWIN;
    else if (tt >= TT_FILL_0N && tt <= 0xFFu)
        cpu->cwp = (cpu->cwp - 1u) & SPARC_MAXWIN;

    if (cpu->pstate & PSTATE_RED)
        cpu->pc = 0x1FFF0000000ULL + ((t_uint64)tt << 5);
    else
        cpu->pc = (cpu->tba & ~0x7FFFULL) | ((tl > 1 ? 0x4000ULL : 0ULL)) | ((t_uint64)(tt & 0x1FFu) << 5);
    cpu->npc = cpu->pc + 4;
    trap_taken = TRUE;
}

t_bool sparc_eval_icc_xcc(uint32 ccr, uint32 cond, t_bool use_xcc)
{
    uint32 sh = use_xcc ? 4u : 0u;
    uint32 c = (ccr >> (sh + 0)) & 1u;
    uint32 v = (ccr >> (sh + 1)) & 1u;
    uint32 z = (ccr >> (sh + 2)) & 1u;
    uint32 n = (ccr >> (sh + 3)) & 1u;
    t_bool res = FALSE;

    switch (cond & 7u) {
    case 0: res = FALSE; break;                /* N */
    case 1: res = (z != 0); break;             /* E / Z */
    case 2: res = (z || (n ^ v)); break;       /* LE */
    case 3: res = ((n ^ v) != 0); break;       /* L */
    case 4: res = (c || z); break;             /* LEU */
    case 5: res = (c != 0); break;             /* CS / LU */
    case 6: res = (n != 0); break;             /* NEG */
    case 7: res = (v != 0); break;             /* VS */
    }
    return (cond & 8u) ? !res : res;
}

t_bool sparc_eval_fcc(t_uint64 fsr, uint32 cc, uint32 cond)
{
    static const uint32 shifts[4] = {
        FSR_FCC0_SHIFT, FSR_FCC1_SHIFT, FSR_FCC2_SHIFT, FSR_FCC3_SHIFT
    };
    uint32 fcc = (uint32)((fsr >> shifts[cc & 3u]) & 3u);
    t_bool eq = (fcc == 0), lt = (fcc == 1), gt = (fcc == 2), uo = (fcc == 3);
    t_bool res = FALSE;

    switch (cond & 7u) {
    case 0: res = FALSE; break;
    case 1: res = uo; break;
    case 2: res = gt; break;
    case 3: res = gt || uo; break;
    case 4: res = lt; break;
    case 5: res = lt || uo; break;
    case 6: res = lt || gt; break;
    case 7: res = lt || gt || uo; break;
    }
    return (cond & 8u) ? !res : res;
}

static uint32 compute_add_ccr(t_uint64 a, t_uint64 b, t_uint64 c_in, t_uint64 res)
{
    uint32 ccr = 0;
    uint32 a32 = (uint32)a, b32 = (uint32)b, r32 = (uint32)res;
    uint32 c32 = (((a32 & b32) | ((a32 | b32) & ~r32)) >> 31) & 1u;
    uint32 v32 = (((a32 ^ r32) & (b32 ^ r32)) >> 31) & 1u;
    uint32 c64 = (uint32)((((a & b) | ((a | b) & ~res)) >> 63) & 1ULL);
    uint32 v64 = (uint32)((((a ^ res) & (b ^ res)) >> 63) & 1ULL);
    (void)c_in;

    if (r32 >> 31) ccr |= CCR_ICC_N;
    if (r32 == 0)  ccr |= CCR_ICC_Z;
    if (v32)       ccr |= CCR_ICC_V;
    if (c32)       ccr |= CCR_ICC_C;
    if (res >> 63) ccr |= CCR_XCC_N;
    if (res == 0)  ccr |= CCR_XCC_Z;
    if (v64)       ccr |= CCR_XCC_V;
    if (c64)       ccr |= CCR_XCC_C;
    return ccr;
}

static uint32 compute_sub_ccr(t_uint64 a, t_uint64 b, t_uint64 res)
{
    uint32 ccr = 0;
    uint32 a32 = (uint32)a, b32 = (uint32)b, r32 = (uint32)res;
    uint32 c32 = (((~a32 & b32) | ((~a32 | b32) & r32)) >> 31) & 1u;
    uint32 v32 = (((a32 ^ b32) & (a32 ^ r32)) >> 31) & 1u;
    uint32 c64 = (uint32)((((~a & b) | ((~a | b) & res)) >> 63) & 1ULL);
    uint32 v64 = (uint32)((((a ^ b) & (a ^ res)) >> 63) & 1ULL);

    if (r32 >> 31) ccr |= CCR_ICC_N;
    if (r32 == 0)  ccr |= CCR_ICC_Z;
    if (v32)       ccr |= CCR_ICC_V;
    if (c32)       ccr |= CCR_ICC_C;
    if (res >> 63) ccr |= CCR_XCC_N;
    if (res == 0)  ccr |= CCR_XCC_Z;
    if (v64)       ccr |= CCR_XCC_V;
    if (c64)       ccr |= CCR_XCC_C;
    return ccr;
}

static uint32 compute_logic_ccr(t_uint64 res)
{
    uint32 ccr = 0;
    uint32 r32 = (uint32)res;
    if (r32 >> 31) ccr |= CCR_ICC_N;
    if (r32 == 0)  ccr |= CCR_ICC_Z;
    if (res >> 63) ccr |= CCR_XCC_N;
    if (res == 0)  ccr |= CCR_XCC_Z;
    return ccr;
}

static void exec_branch(SPARC_CPU *cpu, t_bool take, t_bool annul, t_uint64 target)
{
    if (cpu->pstate & PSTATE_AM)
        target &= 0xFFFFFFFFULL;
    if (take) {
        ctrl_transfer = TRUE;
        next_pc_val = cpu->npc;
        next_npc_val = target;
    } else if (annul) {
        ctrl_transfer = TRUE;
        next_pc_val = cpu->npc + 4;
        if (cpu->pstate & PSTATE_AM)
            next_pc_val &= 0xFFFFFFFFULL;
        next_npc_val = next_pc_val + 4;
        if (cpu->pstate & PSTATE_AM)
            next_npc_val &= 0xFFFFFFFFULL;
    }
}

static void exec_format2(SPARC_CPU *cpu, uint32 insn)
{
    uint32 op2 = SPARC_OP2(insn);
    uint32 rd  = SPARC_RD(insn);

    switch (op2) {
    case 0: /* ILLTRAP */
        sparc_trap(cpu, TT_ILL_INSN);
        break;
    case 1: { /* BPcc */
        uint32 cond = SPARC_COND(insn);
        t_bool take = sparc_eval_icc_xcc(cpu->ccr, cond, SPARC_CC1(insn) != 0);
        t_uint64 target = cpu->pc + (SEXT19(insn) << 2);
        if (cond == 8 && SPARC_A(insn)) {
            ctrl_transfer = TRUE;
            next_pc_val = (cpu->pstate & PSTATE_AM) ? (target & 0xFFFFFFFFULL) : target;
            next_npc_val = next_pc_val + 4;
        } else {
            exec_branch(cpu, take, SPARC_A(insn) != 0, target);
        }
        break;
    }
    case 2: { /* Bicc */
        uint32 cond = SPARC_COND(insn);
        t_bool take = sparc_eval_icc_xcc(cpu->ccr, cond, FALSE);
        t_uint64 target = cpu->pc + (SEXT22(insn) << 2);
        if (cond == 8 && SPARC_A(insn)) { /* BA,a annuls delay slot */
            ctrl_transfer = TRUE;
            next_pc_val = (cpu->pstate & PSTATE_AM) ? (target & 0xFFFFFFFFULL) : target;
            next_npc_val = next_pc_val + 4;
        } else {
            exec_branch(cpu, take, SPARC_A(insn) != 0, target);
        }
        break;
    }
    case 3: { /* BPr */
        t_int64 v = (t_int64)sparc_get_reg(cpu, SPARC_RS1(insn));
        uint32 rcond = SPARC_RCOND(insn);
        t_bool take = FALSE;
        t_int64 disp16 = (t_int64)SEXT16((((insn >> 20) & 3u) << 14) | (insn & 0x3FFFu));
        switch (rcond) {
        case 1: take = (v == 0); break;
        case 2: take = (v <= 0); break;
        case 3: take = (v < 0);  break;
        case 5: take = (v != 0); break;
        case 6: take = (v > 0);  break;
        case 7: take = (v >= 0); break;
        default: sparc_trap(cpu, TT_ILL_INSN); return;
        }
        exec_branch(cpu, take, SPARC_A(insn) != 0, cpu->pc + ((t_uint64)disp16 << 2));
        break;
    }
    case 4: /* SETHI / NOP */
        if (rd != 0)
            sparc_set_reg(cpu, rd, (t_uint64)(insn & 0x3FFFFFu) << 10);
        break;
    case 5: { /* FBPfcc */
        uint32 cond = SPARC_COND(insn);
        uint32 cc = (insn >> 20) & 3u;
        t_bool take = sparc_eval_fcc(cpu->fsr, cc, cond);
        t_uint64 target = cpu->pc + (SEXT19(insn) << 2);
        if (cond == 8 && SPARC_A(insn)) {
            ctrl_transfer = TRUE;
            next_pc_val = (cpu->pstate & PSTATE_AM) ? (target & 0xFFFFFFFFULL) : target;
            next_npc_val = next_pc_val + 4;
        } else {
            exec_branch(cpu, take, SPARC_A(insn) != 0, target);
        }
        break;
    }
    case 6: { /* FBfcc */
        uint32 cond = SPARC_COND(insn);
        t_bool take = sparc_eval_fcc(cpu->fsr, 0, cond);
        t_uint64 target = cpu->pc + (SEXT22(insn) << 2);
        if (cond == 8 && SPARC_A(insn)) {
            ctrl_transfer = TRUE;
            next_pc_val = (cpu->pstate & PSTATE_AM) ? (target & 0xFFFFFFFFULL) : target;
            next_npc_val = next_pc_val + 4;
        } else {
            exec_branch(cpu, take, SPARC_A(insn) != 0, target);
        }
        break;
    }
    default:
        sparc_trap(cpu, TT_ILL_INSN);
        break;
    }
}

static t_uint64 read_pr(SPARC_CPU *cpu, uint32 pr)
{
    switch (pr) {
    case 0:  return cpu->tpc[cpu->tl];
    case 1:  return cpu->tnpc[cpu->tl];
    case 2:  return cpu->tstate[cpu->tl];
    case 3:  return cpu->tt[cpu->tl];
    case 4:  return cpu->tick;
    case 5:  return cpu->tba;
    case 6:  return cpu->pstate;
    case 7:  return cpu->tl;
    case 8:  return cpu->pil;
    case 9:  return cpu->cwp;
    case 10: return cpu->cansave;
    case 11: return cpu->canrestore;
    case 12: return cpu->cleanwin;
    case 13: return cpu->otherwin;
    case 14: return cpu->wstate;
    case 31: return cpu->ver;
    default: return 0;
    }
}

static void write_pr(SPARC_CPU *cpu, uint32 pr, t_uint64 val)
{
    switch (pr) {
    case 0:  cpu->tpc[cpu->tl] = val; break;
    case 1:  cpu->tnpc[cpu->tl] = val; break;
    case 2:  cpu->tstate[cpu->tl] = val; break;
    case 3:  cpu->tt[cpu->tl] = (uint32)(val & 0x1FFu); break;
    case 4:  cpu->tick = val; break;
    case 5:  cpu->tba = val & ~0x7FFFULL; break;
    case 6:  cpu->pstate = (uint32)(val & PSTATE_MASK); break;
    case 7:  cpu->tl = (uint32)(val & 7u); if (cpu->tl > SPARC_MAXTL) cpu->tl = SPARC_MAXTL; break;
    case 8:  cpu->pil = (uint32)(val & 0xFu); break;
    case 9:  cpu->cwp = (uint32)(val & SPARC_MAXWIN); break;
    case 10: cpu->cansave = (uint32)(val & SPARC_MAXWIN); break;
    case 11: cpu->canrestore = (uint32)(val & SPARC_MAXWIN); break;
    case 12: cpu->cleanwin = (uint32)(val & SPARC_MAXWIN); break;
    case 13: cpu->otherwin = (uint32)(val & SPARC_MAXWIN); break;
    case 14: cpu->wstate = (uint32)(val & 0x3Fu); break;
    default: break;
    }
}

static void exec_format3_alu(SPARC_CPU *cpu, uint32 insn)
{
    uint32 op3 = SPARC_OP3(insn);
    uint32 rd  = SPARC_RD(insn);
    uint32 rs1 = SPARC_RS1(insn);
    t_uint64 a = sparc_get_reg(cpu, rs1);
    t_uint64 b = SPARC_I(insn) ? SEXT13(insn) : sparc_get_reg(cpu, SPARC_RS2(insn));
    t_uint64 res = 0;

    switch (op3) {
    case 0x00: res = a + b; sparc_set_reg(cpu, rd, res); break; /* ADD */
    case 0x01: res = a & b; sparc_set_reg(cpu, rd, res); break; /* AND */
    case 0x02: res = a | b; sparc_set_reg(cpu, rd, res); break; /* OR */
    case 0x03: res = a ^ b; sparc_set_reg(cpu, rd, res); break; /* XOR */
    case 0x04: res = a - b; sparc_set_reg(cpu, rd, res); break; /* SUB */
    case 0x05: res = a & ~b; sparc_set_reg(cpu, rd, res); break; /* ANDN */
    case 0x06: res = a | ~b; sparc_set_reg(cpu, rd, res); break; /* ORN */
    case 0x07: res = ~(a ^ b); sparc_set_reg(cpu, rd, res); break; /* XNOR */
    case 0x08: res = a + b + (cpu->ccr & 1u); sparc_set_reg(cpu, rd, res); break; /* ADDC */
    case 0x09: { /* MULX */
        res = a * b;
        sparc_set_reg(cpu, rd, res);
        break;
    }
    case 0x0A: { /* UMUL */
        t_uint64 p = (t_uint64)(uint32)a * (t_uint64)(uint32)b;
        cpu->y = (uint32)(p >> 32);
        sparc_set_reg(cpu, rd, p);
        break;
    }
    case 0x0B: { /* SMUL */
        t_int64 p = (t_int64)(int32)a * (t_int64)(int32)b;
        cpu->y = (uint32)((t_uint64)p >> 32);
        sparc_set_reg(cpu, rd, (t_uint64)p);
        break;
    }
    case 0x0C: res = a - b - (cpu->ccr & 1u); sparc_set_reg(cpu, rd, res); break; /* SUBC */
    case 0x0D: /* UDIVX */
        if (b == 0) { sparc_trap(cpu, TT_DIV_ZERO); return; }
        sparc_set_reg(cpu, rd, a / b);
        break;
    case 0x0E: { /* UDIV */
        t_uint64 num = ((t_uint64)(uint32)cpu->y << 32) | (uint32)a;
        uint32 den = (uint32)b;
        if (den == 0) { sparc_trap(cpu, TT_DIV_ZERO); return; }
        t_uint64 q = num / den;
        if (q > 0xFFFFFFFFULL) q = 0xFFFFFFFFULL;
        sparc_set_reg(cpu, rd, q);
        break;
    }
    case 0x0F: { /* SDIV */
        t_int64 num = ((t_int64)(int32)cpu->y << 32) | (uint32)a;
        int32 den = (int32)b;
        if (den == 0) { sparc_trap(cpu, TT_DIV_ZERO); return; }
        t_int64 q = num / den;
        if (q > 0x7FFFFFFFLL) q = 0x7FFFFFFFLL;
        if (q < -0x80000000LL) q = -0x80000000LL;
        sparc_set_reg(cpu, rd, (t_uint64)q);
        break;
    }
    case 0x10: res = a + b; cpu->ccr = compute_add_ccr(a, b, 0, res); sparc_set_reg(cpu, rd, res); break; /* ADDcc */
    case 0x11: res = a & b; cpu->ccr = compute_logic_ccr(res); sparc_set_reg(cpu, rd, res); break; /* ANDcc */
    case 0x12: res = a | b; cpu->ccr = compute_logic_ccr(res); sparc_set_reg(cpu, rd, res); break; /* ORcc */
    case 0x13: res = a ^ b; cpu->ccr = compute_logic_ccr(res); sparc_set_reg(cpu, rd, res); break; /* XORcc */
    case 0x14: res = a - b; cpu->ccr = compute_sub_ccr(a, b, res); sparc_set_reg(cpu, rd, res); break; /* SUBcc */
    case 0x15: res = a & ~b; cpu->ccr = compute_logic_ccr(res); sparc_set_reg(cpu, rd, res); break; /* ANDNcc */
    case 0x16: res = a | ~b; cpu->ccr = compute_logic_ccr(res); sparc_set_reg(cpu, rd, res); break; /* ORNcc */
    case 0x17: res = ~(a ^ b); cpu->ccr = compute_logic_ccr(res); sparc_set_reg(cpu, rd, res); break; /* XNORcc */
    case 0x18: { t_uint64 c = cpu->ccr & 1u; res = a + b + c; cpu->ccr = compute_add_ccr(a, b, c, res); sparc_set_reg(cpu, rd, res); break; } /* ADDCcc */
    case 0x1C: res = a - b - (cpu->ccr & 1u); cpu->ccr = compute_sub_ccr(a, b + (cpu->ccr & 1u), res); sparc_set_reg(cpu, rd, res); break; /* SUBCcc */
    case 0x1D: /* SDIVX */
        if (b == 0) { sparc_trap(cpu, TT_DIV_ZERO); return; }
        sparc_set_reg(cpu, rd, (t_uint64)((t_int64)a / (t_int64)b));
        break;
    case 0x25: /* SLL / SLLX */
        if ((insn >> 12) & 1u)
            sparc_set_reg(cpu, rd, a << (b & 0x3Fu));
        else
            sparc_set_reg(cpu, rd, (t_uint64)(uint32)((uint32)a << (b & 0x1Fu)));
        break;
    case 0x26: /* SRL / SRLX */
        if ((insn >> 12) & 1u)
            sparc_set_reg(cpu, rd, a >> (b & 0x3Fu));
        else
            sparc_set_reg(cpu, rd, (t_uint64)((uint32)a >> (b & 0x1Fu)));
        break;
    case 0x27: /* SRA / SRAX */
        if ((insn >> 12) & 1u)
            sparc_set_reg(cpu, rd, (t_uint64)((t_int64)a >> (b & 0x3Fu)));
        else
            sparc_set_reg(cpu, rd, (t_uint64)(t_int64)((int32)a >> (b & 0x1Fu)));
        break;
    case 0x28: /* RD */
        switch (rs1) {
        case 0:  sparc_set_reg(cpu, rd, cpu->y); break;
        case 2:  sparc_set_reg(cpu, rd, cpu->ccr); break;
        case 3:  sparc_set_reg(cpu, rd, cpu->asi); break;
        case 4:  sparc_set_reg(cpu, rd, cpu->tick); break;
        case 5:  sparc_set_reg(cpu, rd, cpu->pc); break;
        case 6:  sparc_set_reg(cpu, rd, cpu->fprs); break;
        case 15: break; /* MEMBAR / STBAR */
        case 19: sparc_set_reg(cpu, rd, cpu->gsr); break;
        case 22: sparc_set_reg(cpu, rd, cpu->softint); break;
        case 23: sparc_set_reg(cpu, rd, cpu->tick_cmpr); break;
        default: sparc_set_reg(cpu, rd, 0); break;
        }
        break;
    case 0x2A: /* RDPR */
        if (!(cpu->pstate & PSTATE_PRIV)) { sparc_trap(cpu, TT_PRIV_OP); return; }
        sparc_set_reg(cpu, rd, read_pr(cpu, rs1));
        break;
    case 0x2B: /* FLUSHW */
        if (cpu->cansave < SPARC_MAXWIN - 1) {
            sparc_trap(cpu, cpu->otherwin ? (TT_SPILL_0O + (((cpu->wstate >> 3) & 7u) << 2))
                                           : (TT_SPILL_0N + ((cpu->wstate & 7u) << 2)));
            return;
        }
        break;
    case 0x2C: { /* MOVcc */
        uint32 cc2 = SPARC_CC2(insn), cc1 = SPARC_CC1(insn), cc0 = SPARC_CC0(insn);
        uint32 cond = SPARC_MCOND(insn);
        t_bool take = FALSE;
        t_uint64 mv = SPARC_I(insn) ? SEXT11(insn) : sparc_get_reg(cpu, SPARC_RS2(insn));
        if (cc2) {
            if (cc1 == 1 && cc0 == 0) take = sparc_eval_icc_xcc(cpu->ccr, cond, TRUE);
            else if (cc1 == 0 && cc0 == 0) take = sparc_eval_icc_xcc(cpu->ccr, cond, FALSE);
        } else {
            take = sparc_eval_fcc(cpu->fsr, (cc1 << 1) | cc0, cond);
        }
        if (take) sparc_set_reg(cpu, rd, mv);
        break;
    }
    case 0x2E: { /* POPC */
        t_uint64 v = SPARC_I(insn) ? SEXT13(insn) : sparc_get_reg(cpu, SPARC_RS2(insn));
        uint32 cnt = 0;
        while (v) { cnt += (uint32)(v & 1ULL); v >>= 1; }
        sparc_set_reg(cpu, rd, cnt);
        break;
    }
    case 0x2F: { /* MOVr */
        t_int64 v = (t_int64)a;
        uint32 rcond = SPARC_RCOND(insn);
        t_uint64 mv = SPARC_I(insn) ? SEXT10(insn) : sparc_get_reg(cpu, SPARC_RS2(insn));
        t_bool take = FALSE;
        switch (rcond) {
        case 1: take = (v == 0); break;
        case 2: take = (v <= 0); break;
        case 3: take = (v < 0);  break;
        case 5: take = (v != 0); break;
        case 6: take = (v > 0);  break;
        case 7: take = (v >= 0); break;
        default: break;
        }
        if (take) sparc_set_reg(cpu, rd, mv);
        break;
    }
    case 0x30: { /* WR */
        t_uint64 v = a ^ b;
        switch (rd) {
        case 0:  cpu->y = v; break;
        case 2:  cpu->ccr = (uint32)(v & 0xFFu); break;
        case 3:  cpu->asi = (uint32)(v & 0xFFu); break;
        case 6:  cpu->fprs = (uint32)(v & 7u); break;
        case 19: cpu->gsr = v; break;
        case 20: cpu->softint |= (uint32)(v & 0x1FFFFu); break;
        case 21: cpu->softint &= ~(uint32)(v & 0x1FFFFu); break;
        case 22: cpu->softint = (uint32)(v & 0x1FFFFu); break;
        case 23: cpu->tick_cmpr = v; break;
        default: break;
        }
        break;
    }
    case 0x31: /* SAVED / RESTORED */
        if (!(cpu->pstate & PSTATE_PRIV)) { sparc_trap(cpu, TT_PRIV_OP); return; }
        if (rd == 0) { /* SAVED */
            cpu->cansave++;
            if (cpu->otherwin == 0) cpu->canrestore--;
            else cpu->otherwin--;
        } else if (rd == 1) { /* RESTORED */
            cpu->canrestore++;
            if (cpu->otherwin == 0) cpu->cansave--;
            else cpu->otherwin--;
        }
        break;
    case 0x32: /* WRPR */
        if (!(cpu->pstate & PSTATE_PRIV)) { sparc_trap(cpu, TT_PRIV_OP); return; }
        write_pr(cpu, rd, a ^ b);
        break;
    case 0x34: sparc_exec_fpop1(cpu, insn); break;
    case 0x35: sparc_exec_fpop2(cpu, insn); break;
    case 0x36: sparc_exec_vis(cpu, insn); break;
    case 0x37: /* IMPDEP2: clean-room PROM hypercall */
        sparc_prom_hypercall(cpu, insn & 0x1FFFu);
        break;
    case 0x38: { /* JMPL */
        t_uint64 target = a + b;
        if (cpu->pstate & PSTATE_AM) target &= 0xFFFFFFFFULL;
        if (target & 3ULL) { sparc_trap(cpu, TT_MEM_ALIGN); return; }
        sparc_set_reg(cpu, rd, cpu->pc);
        ctrl_transfer = TRUE;
        next_pc_val = cpu->npc;
        next_npc_val = target;
        break;
    }
    case 0x39: { /* RETURN */
        t_uint64 target = a + b;
        if (cpu->canrestore == 0) {
            sparc_trap(cpu, cpu->otherwin ? (TT_FILL_0O + (((cpu->wstate >> 3) & 7u) << 2))
                                          : (TT_FILL_0N + ((cpu->wstate & 7u) << 2)));
            return;
        }
        if (cpu->pstate & PSTATE_AM) target &= 0xFFFFFFFFULL;
        if (target & 3ULL) { sparc_trap(cpu, TT_MEM_ALIGN); return; }
        cpu->cwp = (cpu->cwp - 1u) & SPARC_MAXWIN;
        cpu->canrestore--;
        cpu->cansave++;
        ctrl_transfer = TRUE;
        next_pc_val = cpu->npc;
        next_npc_val = target;
        break;
    }
    case 0x3A: { /* Tcc */
        t_bool take = sparc_eval_icc_xcc(cpu->ccr, SPARC_COND(insn), SPARC_CC1(insn) != 0);
        if (take) {
            uint32 sw_tt = (uint32)((a + b) & 0x7Fu);
            sparc_trap(cpu, TT_SW_TRAP + sw_tt);
        }
        break;
    }
    case 0x3B: /* FLUSH */
        break;
    case 0x3C: { /* SAVE */
        t_uint64 sum = a + b;
        if (cpu->cansave == 0) {
            sparc_trap(cpu, cpu->otherwin ? (TT_SPILL_0O + (((cpu->wstate >> 3) & 7u) << 2))
                                          : (TT_SPILL_0N + ((cpu->wstate & 7u) << 2)));
            return;
        }
        if (cpu->cleanwin - cpu->canrestore == 0) {
            sparc_trap(cpu, TT_CLEAN_WIN);
            return;
        }
        cpu->cwp = (cpu->cwp + 1u) & SPARC_MAXWIN;
        cpu->cansave--;
        cpu->canrestore++;
        sparc_set_reg(cpu, rd, sum);
        break;
    }
    case 0x3D: { /* RESTORE */
        t_uint64 sum = a + b;
        if (cpu->canrestore == 0) {
            sparc_trap(cpu, cpu->otherwin ? (TT_FILL_0O + (((cpu->wstate >> 3) & 7u) << 2))
                                          : (TT_FILL_0N + ((cpu->wstate & 7u) << 2)));
            return;
        }
        cpu->cwp = (cpu->cwp - 1u) & SPARC_MAXWIN;
        cpu->canrestore--;
        cpu->cansave++;
        sparc_set_reg(cpu, rd, sum);
        break;
    }
    case 0x3E: { /* DONE / RETRY */
        uint32 tl = cpu->tl;
        t_uint64 ts;
        if (!(cpu->pstate & PSTATE_PRIV)) { sparc_trap(cpu, TT_PRIV_OP); return; }
        if (tl == 0) { sparc_trap(cpu, TT_ILL_INSN); return; }
        ts = cpu->tstate[tl];
        cpu->ccr = (uint32)((ts >> 32) & 0xFFu);
        cpu->asi = (uint32)((ts >> 24) & 0xFFu);
        cpu->pstate = (uint32)((ts >> 8) & PSTATE_MASK);
        cpu->cwp = (uint32)(ts & SPARC_MAXWIN);
        ctrl_transfer = TRUE;
        if (SPARC_RD(insn) == 0) { /* DONE */
            next_pc_val = cpu->tnpc[tl];
            next_npc_val = cpu->tnpc[tl] + 4;
        } else { /* RETRY */
            next_pc_val = cpu->tpc[tl];
            next_npc_val = cpu->tnpc[tl];
        }
        cpu->tl = tl - 1u;
        break;
    }
    default:
        sparc_trap(cpu, TT_ILL_INSN);
        break;
    }
}

static void exec_format3_mem(SPARC_CPU *cpu, uint32 insn)
{
    uint32 op3 = SPARC_OP3(insn);
    uint32 rd  = SPARC_RD(insn);
    t_uint64 addr = sparc_get_reg(cpu, SPARC_RS1(insn)) +
                    (SPARC_I(insn) ? SEXT13(insn) : sparc_get_reg(cpu, SPARC_RS2(insn)));
    t_bool use_asi = (op3 & 0x10u) != 0;
    uint32 asi = use_asi ? (SPARC_I(insn) ? cpu->asi : SPARC_ASI(insn)) : ((cpu->tl > 0) ? ASI_N : ASI_P);
    t_uint64 val = 0;

    if (cpu->pstate & PSTATE_AM)
        addr &= 0xFFFFFFFFULL;

    switch (op3) {
    case 0x00: case 0x10: /* LDUW / LDUWA */
        if (sparc_asi_load(cpu, addr, asi, 4, &val)) sparc_set_reg(cpu, rd, (uint32)val);
        break;
    case 0x01: case 0x11: /* LDUB / LDUBA */
        if (sparc_asi_load(cpu, addr, asi, 1, &val)) sparc_set_reg(cpu, rd, (uint8)val);
        break;
    case 0x02: case 0x12: /* LDUH / LDUHA */
        if (sparc_asi_load(cpu, addr, asi, 2, &val)) sparc_set_reg(cpu, rd, (uint16)val);
        break;
    case 0x03: case 0x13: /* LDD / LDDA */
        if (sparc_asi_load(cpu, addr, asi, 8, &val)) {
            sparc_set_reg(cpu, rd & ~1u, val >> 32);
            sparc_set_reg(cpu, rd | 1u, (uint32)val);
        }
        break;
    case 0x04: case 0x14: /* STW / STWA */
        sparc_asi_store(cpu, addr, asi, 4, (uint32)sparc_get_reg(cpu, rd));
        break;
    case 0x05: case 0x15: /* STB / STBA */
        sparc_asi_store(cpu, addr, asi, 1, (uint8)sparc_get_reg(cpu, rd));
        break;
    case 0x06: case 0x16: /* STH / STHA */
        sparc_asi_store(cpu, addr, asi, 2, (uint16)sparc_get_reg(cpu, rd));
        break;
    case 0x07: case 0x17: /* STD / STDA */
        val = ((t_uint64)(uint32)sparc_get_reg(cpu, rd & ~1u) << 32) | (uint32)sparc_get_reg(cpu, rd | 1u);
        sparc_asi_store(cpu, addr, asi, 8, val);
        break;
    case 0x08: case 0x18: /* LDSW / LDSWA */
        if (sparc_asi_load(cpu, addr, asi, 4, &val)) sparc_set_reg(cpu, rd, SEXT32(val));
        break;
    case 0x09: case 0x19: /* LDSB / LDSBA */
        if (sparc_asi_load(cpu, addr, asi, 1, &val)) sparc_set_reg(cpu, rd, (t_uint64)(t_int64)(int8)val);
        break;
    case 0x0A: case 0x1A: /* LDSH / LDSHA */
        if (sparc_asi_load(cpu, addr, asi, 2, &val)) sparc_set_reg(cpu, rd, (t_uint64)(t_int64)(int16)val);
        break;
    case 0x0B: case 0x1B: /* LDX / LDXA */
        if (sparc_asi_load(cpu, addr, asi, 8, &val)) sparc_set_reg(cpu, rd, val);
        break;
    case 0x0D: case 0x1D: /* LDSTUB / LDSTUBA */
        if (sparc_asi_load(cpu, addr, asi, 1, &val)) {
            if (sparc_asi_store(cpu, addr, asi, 1, 0xFFu))
                sparc_set_reg(cpu, rd, (uint8)val);
        }
        break;
    case 0x0E: case 0x1E: /* STX / STXA */
        sparc_asi_store(cpu, addr, asi, 8, sparc_get_reg(cpu, rd));
        break;
    case 0x0F: case 0x1F: /* SWAP / SWAPA */
        if (sparc_asi_load(cpu, addr, asi, 4, &val)) {
            t_uint64 nval = (uint32)sparc_get_reg(cpu, rd);
            if (sparc_asi_store(cpu, addr, asi, 4, nval))
                sparc_set_reg(cpu, rd, (uint32)val);
        }
        break;
    case 0x20: case 0x30: /* LDF / LDFA */
        if (sparc_asi_load(cpu, addr, asi, 4, &val)) {
            cpu->f[rd & 0x1Fu] = (uint32)val;
            cpu->fprs |= FPRS_DL;
        }
        break;
    case 0x21: /* LDFSR / LDXFSR */
        if (rd == 0) {
            if (sparc_asi_load(cpu, addr, asi, 4, &val))
                cpu->fsr = (cpu->fsr & ~0xFFFFFFFFULL) | (uint32)val;
        } else if (rd == 1) {
            if (sparc_asi_load(cpu, addr, asi, 8, &val))
                cpu->fsr = val;
        }
        break;
    case 0x23: case 0x33: { /* LDDF / LDDFA (including 64-byte VIS block load) */
        if (use_asi && (asi == ASI_BLK_P || asi == ASI_BLK_S || asi == ASI_BLK_AIUP || asi == ASI_BLK_AIUS)) {
            uint32 base_idx = SPARC_DFREG(rd);
            uint32 i;
            for (i = 0; i < 8; i++) {
                if (!sparc_asi_load(cpu, addr + i * 8u, asi, 8, &val))
                    break;
                cpu->f[(base_idx + i * 2u) & 63u] = (uint32)(val >> 32);
                cpu->f[(base_idx + i * 2u + 1u) & 63u] = (uint32)val;
            }
            cpu->fprs |= (base_idx < 32) ? FPRS_DL : FPRS_DU;
        } else if (sparc_asi_load(cpu, addr, asi, 8, &val)) {
            uint32 idx = SPARC_DFREG(rd);
            cpu->f[idx] = (uint32)(val >> 32);
            cpu->f[idx + 1] = (uint32)val;
            cpu->fprs |= (idx < 32) ? FPRS_DL : FPRS_DU;
        }
        break;
    }
    case 0x24: case 0x34: /* STF / STFA */
        sparc_asi_store(cpu, addr, asi, 4, cpu->f[rd & 0x1Fu]);
        break;
    case 0x25: /* STFSR / STXFSR */
        if (rd == 0)
            sparc_asi_store(cpu, addr, asi, 4, (uint32)cpu->fsr);
        else if (rd == 1)
            sparc_asi_store(cpu, addr, asi, 8, cpu->fsr);
        break;
    case 0x27: case 0x37: { /* STDF / STDFA (including 64-byte VIS block store) */
        if (use_asi && (asi == ASI_BLK_P || asi == ASI_BLK_S || asi == ASI_BLK_AIUP || asi == ASI_BLK_AIUS ||
                        asi == ASI_BLK_COMMIT_P || asi == ASI_BLK_COMMIT_S)) {
            uint32 base_idx = SPARC_DFREG(rd);
            uint32 i;
            for (i = 0; i < 8; i++) {
                val = ((t_uint64)cpu->f[(base_idx + i * 2u) & 63u] << 32) |
                      (t_uint64)cpu->f[(base_idx + i * 2u + 1u) & 63u];
                if (!sparc_asi_store(cpu, addr + i * 8u, asi, 8, val))
                    break;
            }
        } else {
            uint32 idx = SPARC_DFREG(rd);
            val = ((t_uint64)cpu->f[idx] << 32) | (t_uint64)cpu->f[idx + 1];
            sparc_asi_store(cpu, addr, asi, 8, val);
        }
        break;
    }
    case 0x2D: /* PREFETCH / PREFETCHA */
    case 0x3D:
        break;
    case 0x3C: { /* CASA */
        t_uint64 cmp = (uint32)sparc_get_reg(cpu, SPARC_RS2(insn));
        t_uint64 swp = (uint32)sparc_get_reg(cpu, rd);
        if (sparc_asi_load(cpu, addr, asi, 4, &val)) {
            if ((uint32)val == (uint32)cmp)
                sparc_asi_store(cpu, addr, asi, 4, swp);
            sparc_set_reg(cpu, rd, (uint32)val);
        }
        break;
    }
    case 0x3E: { /* CASXA */
        t_uint64 cmp = sparc_get_reg(cpu, SPARC_RS2(insn));
        t_uint64 swp = sparc_get_reg(cpu, rd);
        if (sparc_asi_load(cpu, addr, asi, 8, &val)) {
            if (val == cmp)
                sparc_asi_store(cpu, addr, asi, 8, swp);
            sparc_set_reg(cpu, rd, val);
        }
        break;
    }
    default:
        sparc_trap(cpu, TT_ILL_INSN);
        break;
    }
}

t_stat sim_instr(void)
{
    t_stat reason = SCPE_OK;
    int32 step_cnt = 0;
    sparc_halt_req = FALSE;

    while (reason == SCPE_OK) {
        t_uint64 pa = 0;
        t_uint64 insn64 = 0;
        uint32 insn;

        if (sim_interval <= 0) {
            reason = sim_process_event();
            if (reason != SCPE_OK)
                break;
        }

        if (sim_brk_summ && sim_brk_test(sparc_cpu.pc, SWMASK('E'))) {
            reason = STOP_IBKPT;
            break;
        }

        /* Check pending interrupts when IE=1 and TL==0 */
        if ((sparc_cpu.pstate & PSTATE_IE) && sparc_cpu.tl == 0) {
            sparc_check_irqs(&sparc_cpu);
            if (sparc_cpu.intr_rx_reg & (1ULL << 5)) {
                sparc_trap(&sparc_cpu, TT_INT_VEC);
                trap_taken = FALSE;
                continue;
            }
            {
                uint32 pending = sparc_cpu.softint & 0xFFFEu;
                if (pending) {
                    int lvl;
                    for (lvl = 15; lvl > (int)sparc_cpu.pil; lvl--) {
                        if (pending & (1u << lvl)) {
                            sparc_trap(&sparc_cpu, TT_INT_LVL1 + (uint32)(lvl - 1));
                            trap_taken = FALSE;
                            goto next_iter;
                        }
                    }
                }
            }
        }

        if (!sparc_immu_translate(&sparc_cpu, sparc_cpu.pc, &pa)) {
            trap_taken = FALSE;
            goto tick_advance;
        }
        if (!sparc_phys_read(pa, 4, &insn64)) {
            sparc_trap(&sparc_cpu, TT_IAEX);
            trap_taken = FALSE;
            goto tick_advance;
        }

        insn = (uint32)insn64;
        trap_taken = FALSE;
        ctrl_transfer = FALSE;

        switch (SPARC_OP(insn)) {
        case 0: exec_format2(&sparc_cpu, insn); break;
        case 1: { /* CALL */
            t_int64 disp30 = (t_int64)(int32)(insn << 2);
            t_uint64 target = sparc_cpu.pc + (t_uint64)disp30;
            if (sparc_cpu.pstate & PSTATE_AM) target &= 0xFFFFFFFFULL;
            sparc_set_reg(&sparc_cpu, 15, sparc_cpu.pc);
            ctrl_transfer = TRUE;
            next_pc_val = sparc_cpu.npc;
            next_npc_val = target;
            break;
        }
        case 2: exec_format3_alu(&sparc_cpu, insn); break;
        case 3: exec_format3_mem(&sparc_cpu, insn); break;
        }

        if (!trap_taken) {
            if (ctrl_transfer) {
                sparc_cpu.pc = next_pc_val;
                sparc_cpu.npc = next_npc_val;
            } else {
                sparc_cpu.pc = sparc_cpu.npc;
                sparc_cpu.npc = sparc_cpu.npc + 4;
                if (sparc_cpu.pstate & PSTATE_AM)
                    sparc_cpu.npc &= 0xFFFFFFFFULL;
            }
        }
        trap_taken = FALSE;

tick_advance:
        sparc_cpu.tick++;
        if (!(sparc_cpu.tick_cmpr & (1ULL << 63)) &&
            ((sparc_cpu.tick & 0x7FFFFFFFFFFFFFFFULL) == (sparc_cpu.tick_cmpr & 0x7FFFFFFFFFFFFFFFULL)))
            sparc_cpu.softint |= 1u; /* TICK_INT */
        sim_interval--;
        if (sparc_halt_req) {
            reason = STOP_HALT;
            break;
        }
        if (stop_cpu) {
            reason = SCPE_STOP;
            break;
        }
        (void)step_cnt;
next_iter:
        ;
    }

    return reason;
}
