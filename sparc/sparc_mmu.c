/* sparc_mmu.c: UltraSPARC-IIi MMU, 64-entry iTLB/dTLB, and ASI dispatch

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
     [US2I] UltraSPARC-IIi User's Manual (MMU, TLB, TSB, ASI 0x45..0x5F)
*/

#include "sparc_defs.h"

#define TTE_VALID       (1ULL << 63)
#define TTE_SIZE_SHIFT  61
#define TTE_NFO         (1ULL << 60)
#define TTE_IE          (1ULL << 59)
#define TTE_PA_MASK     0x000001FFFFFFE000ULL /* PA[40:13] */
#define TTE_PRIV        (1ULL << 2)
#define TTE_WRITE       (1ULL << 1)
#define TTE_GLOBAL      (1ULL << 0)

static t_uint64 bswap_val(t_uint64 val, uint32 size)
{
    switch (size) {
    case 2: return ((val & 0xFFu) << 8) | ((val >> 8) & 0xFFu);
    case 4: return ((val & 0xFFu) << 24) | ((val & 0xFF00u) << 8) |
                   ((val >> 8) & 0xFF00u) | ((val >> 24) & 0xFFu);
    case 8: return ((val & 0xFFULL) << 56) | ((val & 0xFF00ULL) << 40) |
                   ((val & 0xFF0000ULL) << 24) | ((val & 0xFF000000ULL) << 8) |
                   ((val >> 8) & 0xFF000000ULL) | ((val >> 24) & 0xFF0000ULL) |
                   ((val >> 40) & 0xFF00ULL) | ((val >> 56) & 0xFFULL);
    default: return val;
    }
}

static t_uint64 tte_page_mask(t_uint64 tte)
{
    uint32 sz = (uint32)((tte >> TTE_SIZE_SHIFT) & 3u);
    switch (sz) {
    case 0: return 0x1FFFULL;      /* 8 KB */
    case 1: return 0xFFFFULL;      /* 64 KB */
    case 2: return 0x7FFFFULL;     /* 512 KB */
    case 3: return 0x3FFFFFULL;    /* 4 MB */
    default: return 0x1FFFULL;
    }
}

static int tlb_lookup(const SPARC_TLB_ENTRY *tlb, t_uint64 va, uint32 ctx)
{
    int i;
    for (i = 0; i < SPARC_TLB_ENTRIES; i++) {
        t_uint64 tag, mask, va_tag;
        if (!tlb[i].valid || !(tlb[i].data & TTE_VALID))
            continue;
        tag = tlb[i].tag;
        if (!(tlb[i].data & TTE_GLOBAL) && ((tag & 0x1FFFULL) != (ctx & 0x1FFFu)))
            continue;
        mask = tte_page_mask(tlb[i].data);
        va_tag = va & ~mask;
        if ((tag & ~mask) == va_tag)
            return i;
    }
    return -1;
}

static void tlb_insert(SPARC_TLB_ENTRY *tlb, uint32 *rr, t_uint64 tag, t_uint64 data)
{
    int i;
    /* Replace matching entry if present */
    t_uint64 mask = tte_page_mask(data);
    for (i = 0; i < SPARC_TLB_ENTRIES; i++) {
        if (tlb[i].valid &&
            ((tlb[i].tag & ~mask) == (tag & ~mask)) &&
            ((tlb[i].tag & 0x1FFFULL) == (tag & 0x1FFFULL))) {
            tlb[i].tag = tag;
            tlb[i].data = data;
            return;
        }
    }
    /* Otherwise find a free slot or round-robin */
    for (i = 0; i < SPARC_TLB_ENTRIES; i++) {
        if (!tlb[i].valid) {
            tlb[i].tag = tag;
            tlb[i].data = data;
            tlb[i].valid = 1;
            return;
        }
    }
    i = (int)(*rr % SPARC_TLB_ENTRIES);
    *rr = (*rr + 1) % SPARC_TLB_ENTRIES;
    tlb[i].tag = tag;
    tlb[i].data = data;
    tlb[i].valid = 1;
}

static void tlb_demap(SPARC_TLB_ENTRY *tlb, const SPARC_MMU_REGS *regs, t_uint64 va)
{
    uint32 type = (uint32)((va >> 6) & 3u);
    uint32 ctx_sel = (uint32)((va >> 4) & 3u);
    uint32 ctx = (ctx_sel == 0) ? (uint32)regs->primary_ctx :
                 (ctx_sel == 1) ? (uint32)regs->secondary_ctx : 0u;
    t_uint64 page_va = va & ~0x1FFFULL;
    int i;

    for (i = 0; i < SPARC_TLB_ENTRIES; i++) {
        if (!tlb[i].valid)
            continue;
        if (type == 2) {
            /* Demap All (non-locked, or all for simplicity) */
            if (!(tlb[i].data & (1ULL << 6)))
                tlb[i].valid = 0;
        } else if (type == 1) {
            /* Demap Context */
            if ((tlb[i].tag & 0x1FFFULL) == (ctx & 0x1FFFu) && !(tlb[i].data & TTE_GLOBAL))
                tlb[i].valid = 0;
        } else {
            /* Demap Page */
            t_uint64 mask = tte_page_mask(tlb[i].data);
            if ((tlb[i].tag & ~mask) == (page_va & ~mask)) {
                if ((tlb[i].data & TTE_GLOBAL) || ((tlb[i].tag & 0x1FFFULL) == (ctx & 0x1FFFu)))
                    tlb[i].valid = 0;
            }
        }
    }
}

static t_uint64 compute_tsb_ptr(const SPARC_MMU_REGS *regs, t_uint64 va, t_bool is_64k)
{
    t_uint64 tsb = regs->tsb;
    uint32 sz = (uint32)(tsb & 7u);
    t_uint64 base = tsb & ~0x1FFFULL;
    uint32 shift = is_64k ? 16u : 13u;
    t_uint64 mask = ((512ULL << sz) - 1ULL);
    t_uint64 idx = (va >> shift) & mask;
    return base + (idx << 4);
}

static void record_mmu_fault(SPARC_MMU_REGS *regs, t_uint64 va, uint32 ctx, uint32 ft, t_bool write, t_bool priv)
{
    regs->tag_access = (va & ~0x1FFFULL) | (ctx & 0x1FFFu);
    regs->tag_target = ((t_uint64)(ctx & 0x1FFFu) << 48) | ((va >> 22) & 0x3FFFFFFFFFFULL);
    regs->sfar = va;
    regs->sfsr = ((regs->sfsr & 1u) ? 2ULL : 0ULL) | /* OW */
                 ((t_uint64)(ft & 0x7Fu) << 7) |
                 (priv ? (1ULL << 3) : 0ULL) |
                 (write ? (1ULL << 2) : 0ULL) |
                 1ULL; /* FV */
}

t_bool sparc_immu_translate(SPARC_CPU *cpu, t_uint64 va, t_uint64 *pa)
{
    uint32 ctx;
    int idx;

    if ((cpu->pstate & PSTATE_RED) || !(cpu->lsu_ctrl & LSU_IM)) {
        *pa = va & 0x1FFFFFFFFFFULL;
        return TRUE;
    }

    ctx = (cpu->tl > 0) ? 0u : (uint32)(cpu->immu.primary_ctx & 0x1FFFu);
    idx = tlb_lookup(cpu->itlb, va, ctx);
    if (idx < 0) {
        record_mmu_fault(&cpu->immu, va, ctx, 0, FALSE, (cpu->pstate & PSTATE_PRIV) != 0);
        sparc_trap(cpu, TT_FAST_IMMU_MISS);
        return FALSE;
    }

    if ((cpu->itlb[idx].data & TTE_PRIV) && !(cpu->pstate & PSTATE_PRIV)) {
        record_mmu_fault(&cpu->immu, va, ctx, 0x08, FALSE, FALSE);
        sparc_trap(cpu, TT_IAEX);
        return FALSE;
    }

    {
        t_uint64 mask = tte_page_mask(cpu->itlb[idx].data);
        *pa = (cpu->itlb[idx].data & TTE_PA_MASK & ~mask) | (va & mask);
    }
    return TRUE;
}

t_bool sparc_dmmu_translate(SPARC_CPU *cpu, t_uint64 va, uint32 asi, t_bool write, t_bool *le, t_bool *nofault, t_uint64 *pa)
{
    uint32 ctx = 0;
    t_bool priv_asi = FALSE;
    int idx;

    *le = (cpu->pstate & PSTATE_CLE) != 0;
    *nofault = FALSE;

    switch (asi) {
    case ASI_PHYS_USE_EC:
    case ASI_PHYS_BYPASS_EC_E:
        *pa = va & 0x1FFFFFFFFFFULL;
        *le = FALSE;
        return TRUE;
    case ASI_PHYS_USE_EC_L:
    case ASI_PHYS_BYPASS_EC_E_L:
        *pa = va & 0x1FFFFFFFFFFULL;
        *le = TRUE;
        return TRUE;
    case ASI_N:      ctx = 0; priv_asi = TRUE; break;
    case ASI_NL:     ctx = 0; priv_asi = TRUE; *le = TRUE; break;
    case ASI_AIUP:   ctx = (uint32)cpu->dmmu.primary_ctx; priv_asi = TRUE; break;
    case ASI_AIUPL:  ctx = (uint32)cpu->dmmu.primary_ctx; priv_asi = TRUE; *le = TRUE; break;
    case ASI_AIUS:   ctx = (uint32)cpu->dmmu.secondary_ctx; priv_asi = TRUE; break;
    case ASI_AIUSL:  ctx = (uint32)cpu->dmmu.secondary_ctx; priv_asi = TRUE; *le = TRUE; break;
    case ASI_P:      ctx = (cpu->tl > 0) ? 0u : (uint32)cpu->dmmu.primary_ctx; break;
    case ASI_PL:     ctx = (cpu->tl > 0) ? 0u : (uint32)cpu->dmmu.primary_ctx; *le = TRUE; break;
    case ASI_S:      ctx = (uint32)cpu->dmmu.secondary_ctx; break;
    case ASI_SL:     ctx = (uint32)cpu->dmmu.secondary_ctx; *le = TRUE; break;
    case ASI_PNF:    ctx = (cpu->tl > 0) ? 0u : (uint32)cpu->dmmu.primary_ctx; *nofault = TRUE; break;
    case ASI_PNFL:   ctx = (cpu->tl > 0) ? 0u : (uint32)cpu->dmmu.primary_ctx; *nofault = TRUE; *le = TRUE; break;
    case ASI_SNF:    ctx = (uint32)cpu->dmmu.secondary_ctx; *nofault = TRUE; break;
    case ASI_SNFL:   ctx = (uint32)cpu->dmmu.secondary_ctx; *nofault = TRUE; *le = TRUE; break;
    case ASI_BLK_P:  ctx = (cpu->tl > 0) ? 0u : (uint32)cpu->dmmu.primary_ctx; break;
    case ASI_BLK_S:  ctx = (uint32)cpu->dmmu.secondary_ctx; break;
    case ASI_BLK_AIUP: ctx = (uint32)cpu->dmmu.primary_ctx; priv_asi = TRUE; break;
    case ASI_BLK_AIUS: ctx = (uint32)cpu->dmmu.secondary_ctx; priv_asi = TRUE; break;
    default:
        ctx = (cpu->tl > 0) ? 0u : (uint32)cpu->dmmu.primary_ctx;
        break;
    }

    if ((cpu->pstate & PSTATE_RED) || !(cpu->lsu_ctrl & LSU_DM)) {
        *pa = va & 0x1FFFFFFFFFFULL;
        return TRUE;
    }

    idx = tlb_lookup(cpu->dtlb, va, ctx & 0x1FFFu);
    if (idx < 0) {
        if (*nofault)
            return FALSE;
        record_mmu_fault(&cpu->dmmu, va, ctx, 0, write, (cpu->pstate & PSTATE_PRIV) != 0);
        sparc_trap(cpu, TT_FAST_DMMU_MISS);
        return FALSE;
    }

    {
        t_uint64 tte = cpu->dtlb[idx].data;
        if ((tte & TTE_PRIV) && !(cpu->pstate & PSTATE_PRIV) && !priv_asi) {
            if (*nofault)
                return FALSE;
            record_mmu_fault(&cpu->dmmu, va, ctx, 0x08, write, FALSE);
            sparc_trap(cpu, TT_DAEX);
            return FALSE;
        }
        if ((tte & TTE_NFO) && !*nofault) {
            record_mmu_fault(&cpu->dmmu, va, ctx, 0x04, write, (cpu->pstate & PSTATE_PRIV) != 0);
            sparc_trap(cpu, TT_DAEX);
            return FALSE;
        }
        if (write && !(tte & TTE_WRITE)) {
            record_mmu_fault(&cpu->dmmu, va, ctx, 0x01, TRUE, (cpu->pstate & PSTATE_PRIV) != 0);
            sparc_trap(cpu, TT_FAST_DMMU_PROT);
            return FALSE;
        }
        if (tte & TTE_IE)
            *le = !*le;
        {
            t_uint64 mask = tte_page_mask(tte);
            *pa = (tte & TTE_PA_MASK & ~mask) | (va & mask);
        }
    }
    return TRUE;
}

static t_uint64 mmu_reg_read(const SPARC_MMU_REGS *regs, t_uint64 va)
{
    switch (va & 0xFFULL) {
    case 0x00: return regs->tag_target;
    case 0x08: return regs->primary_ctx;
    case 0x10: return regs->secondary_ctx;
    case 0x18: return regs->sfsr;
    case 0x20: return regs->sfar;
    case 0x28: return regs->tsb;
    case 0x30: return regs->tag_access;
    case 0x38: return regs->va_watch;
    case 0x40: return regs->pa_watch;
    default:   return 0;
    }
}

static void mmu_reg_write(SPARC_MMU_REGS *regs, t_uint64 va, t_uint64 val)
{
    switch (va & 0xFFULL) {
    case 0x08: regs->primary_ctx = val & 0x1FFFULL; break;
    case 0x10: regs->secondary_ctx = val & 0x1FFFULL; break;
    case 0x18: regs->sfsr = val; break;
    case 0x28: regs->tsb = val; break;
    case 0x30: regs->tag_access = val; break;
    case 0x38: regs->va_watch = val; break;
    case 0x40: regs->pa_watch = val; break;
    default:   break;
    }
}

t_bool sparc_asi_load(SPARC_CPU *cpu, t_uint64 va, uint32 asi, uint32 size, t_uint64 *val)
{
    t_uint64 pa = 0;
    t_bool le = FALSE, nofault = FALSE;

    switch (asi) {
    case ASI_LSU_CONTROL_REG:
        *val = cpu->lsu_ctrl;
        return TRUE;
    case ASI_INTR_DISPATCH_STATUS:
        *val = cpu->intr_dispatch_status;
        return TRUE;
    case ASI_INTR_RECEIVE:
        *val = cpu->intr_rx_reg;
        return TRUE;
    case ASI_UPA_CONFIG_REG:
        *val = cpu->upa_config;
        return TRUE;
    case ASI_ESTATE_ERR_EN:
        *val = cpu->estate_err_en;
        return TRUE;
    case ASI_AFSR:
        *val = cpu->afsr;
        return TRUE;
    case ASI_AFAR:
        *val = cpu->afar;
        return TRUE;
    case ASI_INTR_R:
        if (va == 0x40) *val = cpu->intr_data[0];
        else if (va == 0x50) *val = cpu->intr_data[1];
        else if (va == 0x60) *val = cpu->intr_data[2];
        else *val = 0;
        return TRUE;
    case ASI_IMMU:
        *val = mmu_reg_read(&cpu->immu, va);
        return TRUE;
    case ASI_IMMU_TSB_8KB_PTR:
        *val = compute_tsb_ptr(&cpu->immu, cpu->immu.tag_access, FALSE);
        return TRUE;
    case ASI_IMMU_TSB_64KB_PTR:
        *val = compute_tsb_ptr(&cpu->immu, cpu->immu.tag_access, TRUE);
        return TRUE;
    case ASI_ITLB_DATA_ACCESS: {
        uint32 idx = (uint32)((va >> 3) & (SPARC_TLB_ENTRIES - 1));
        *val = cpu->itlb[idx].data;
        return TRUE;
    }
    case ASI_ITLB_TAG_READ: {
        uint32 idx = (uint32)((va >> 3) & (SPARC_TLB_ENTRIES - 1));
        *val = cpu->itlb[idx].tag;
        return TRUE;
    }
    case ASI_DMMU:
        *val = mmu_reg_read(&cpu->dmmu, va);
        return TRUE;
    case ASI_DMMU_TSB_8KB_PTR:
        *val = compute_tsb_ptr(&cpu->dmmu, cpu->dmmu.tag_access, FALSE);
        return TRUE;
    case ASI_DMMU_TSB_64KB_PTR:
        *val = compute_tsb_ptr(&cpu->dmmu, cpu->dmmu.tag_access, TRUE);
        return TRUE;
    case ASI_DMMU_TSB_DIRECT_PTR:
        *val = compute_tsb_ptr(&cpu->dmmu, cpu->dmmu.tag_access, FALSE);
        return TRUE;
    case ASI_DTLB_DATA_ACCESS: {
        uint32 idx = (uint32)((va >> 3) & (SPARC_TLB_ENTRIES - 1));
        *val = cpu->dtlb[idx].data;
        return TRUE;
    }
    case ASI_DTLB_TAG_READ: {
        uint32 idx = (uint32)((va >> 3) & (SPARC_TLB_ENTRIES - 1));
        *val = cpu->dtlb[idx].tag;
        return TRUE;
    }
    case ASI_DCACHE_DATA:
    case ASI_DCACHE_TAG:
    case ASI_ECACHE_TAG_DATA:
    case ASI_ICACHE_INSTR:
    case ASI_ICACHE_TAG:
        *val = 0;
        return TRUE;
    default:
        break;
    }

    if (!sparc_dmmu_translate(cpu, va, asi, FALSE, &le, &nofault, &pa)) {
        if (nofault) {
            *val = 0;
            return TRUE;
        }
        return FALSE;
    }
    if (!sparc_phys_read(pa, size, val)) {
        if (nofault) {
            *val = 0;
            return TRUE;
        }
        sparc_trap(cpu, TT_DAEX);
        return FALSE;
    }
    if (le && size > 1)
        *val = bswap_val(*val, size);
    return TRUE;
}

t_bool sparc_asi_store(SPARC_CPU *cpu, t_uint64 va, uint32 asi, uint32 size, t_uint64 val)
{
    t_uint64 pa = 0;
    t_bool le = FALSE, nofault = FALSE;

    switch (asi) {
    case ASI_LSU_CONTROL_REG:
        cpu->lsu_ctrl = val;
        return TRUE;
    case ASI_INTR_RECEIVE:
        cpu->intr_rx_reg = val;
        return TRUE;
    case ASI_UPA_CONFIG_REG:
        cpu->upa_config = val;
        return TRUE;
    case ASI_ESTATE_ERR_EN:
        cpu->estate_err_en = val;
        return TRUE;
    case ASI_AFSR:
        cpu->afsr &= ~val;
        return TRUE;
    case ASI_IMMU:
        mmu_reg_write(&cpu->immu, va, val);
        return TRUE;
    case ASI_ITLB_DATA_IN:
        tlb_insert(cpu->itlb, &cpu->itlb_rr, cpu->immu.tag_access, val);
        return TRUE;
    case ASI_ITLB_DATA_ACCESS: {
        uint32 idx = (uint32)((va >> 3) & (SPARC_TLB_ENTRIES - 1));
        cpu->itlb[idx].tag = cpu->immu.tag_access;
        cpu->itlb[idx].data = val;
        cpu->itlb[idx].valid = (val & TTE_VALID) ? 1 : 0;
        return TRUE;
    }
    case ASI_IMMU_DEMAP:
        tlb_demap(cpu->itlb, &cpu->immu, va);
        return TRUE;
    case ASI_DMMU:
        mmu_reg_write(&cpu->dmmu, va, val);
        return TRUE;
    case ASI_DTLB_DATA_IN:
        tlb_insert(cpu->dtlb, &cpu->dtlb_rr, cpu->dmmu.tag_access, val);
        return TRUE;
    case ASI_DTLB_DATA_ACCESS: {
        uint32 idx = (uint32)((va >> 3) & (SPARC_TLB_ENTRIES - 1));
        cpu->dtlb[idx].tag = cpu->dmmu.tag_access;
        cpu->dtlb[idx].data = val;
        cpu->dtlb[idx].valid = (val & TTE_VALID) ? 1 : 0;
        return TRUE;
    }
    case ASI_DMMU_DEMAP:
        tlb_demap(cpu->dtlb, &cpu->dmmu, va);
        return TRUE;
    case ASI_DCACHE_DATA:
    case ASI_DCACHE_TAG:
    case ASI_ECACHE_TAG_DATA:
    case ASI_ICACHE_INSTR:
    case ASI_ICACHE_TAG:
        return TRUE;
    default:
        break;
    }

    if (!sparc_dmmu_translate(cpu, va, asi, TRUE, &le, &nofault, &pa))
        return FALSE;
    if (le && size > 1)
        val = bswap_val(val, size);
    if (!sparc_phys_write(pa, size, val)) {
        sparc_trap(cpu, TT_DAEX);
        return FALSE;
    }
    return TRUE;
}
