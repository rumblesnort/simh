/* ip22_wdsc.c: SGI IP22 WD33C93B SCSI-2 & HPC3 SCSI DMA Controller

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
     [WD33C93B]   Western Digital WD33C93B SCSI-2 Bus Interface Controller
                  Data Sheet (ASR/DATA indirect registers 0x00..0x1F)
     [SGI-HPC3]   Silicon Graphics, Inc., HPC3 Specification (SCSI0/1 DMA
                  CBP/NBDP/BC/CTRL descriptor chains)
     [NETBSD-SGI] NetBSD 11.1/sgimips (wdsc.c, wd33c93.c, hpcreg.h) - factual
                  register offsets and DMA descriptor bitmasks only; no code copied
*/

#include "ip22_defs.h"
#include "mips_rzdev.h"

#define WDSC_NUM_BUSES      2
#define WDSC_MAX_XFER       (256u * 1024u)
#define UNIT_V_DTYPE        (SCSI_V_UF + 0)
#define UNIT_M_DTYPE        0x1F
#define UNIT_DTYPE          (UNIT_M_DTYPE << UNIT_V_DTYPE)
#define GET_DTYPE(x)        (((x) >> UNIT_V_DTYPE) & UNIT_M_DTYPE)

/* WD33C93B indirect register indices ([WD33C93B]) */
#define WD_OWN_ID           0x00u
#define WD_CONTROL          0x01u
#define WD_TIMEOUT          0x02u
#define WD_CDB_1            0x03u
#define WD_TARGET_LUN       0x0Fu
#define WD_COMMAND_PHASE    0x10u
#define WD_SYNC_XFER        0x11u
#define WD_TC_MSB           0x12u
#define WD_TC_MID           0x13u
#define WD_TC_LSB           0x14u
#define WD_DEST_ID          0x15u
#define WD_SRC_ID           0x16u
#define WD_SCSI_STATUS      0x17u
#define WD_COMMAND          0x18u
#define WD_DATA             0x19u

/* WD33C93B Auxiliary Status Register (ASR) bits */
#define WD_ASR_INT          0x80u
#define WD_ASR_LCI          0x40u
#define WD_ASR_BSY          0x20u
#define WD_ASR_CIP          0x10u
#define WD_ASR_DBR          0x01u

/* WD33C93B commands */
#define WD_CMD_RESET        0x00u
#define WD_CMD_ABORT        0x01u
#define WD_CMD_SEL_ATN      0x08u
#define WD_CMD_SEL_NO_ATN   0x09u
#define WD_CMD_XFER_INFO    0x20u

/* HPC3 DMA control bits ([SGI-HPC3], [NETBSD-SGI] hpcreg.h) */
#define HPC3_DMACTRL_IRQ    (1u << 0)
#define HPC3_DMACTRL_ENDIAN (1u << 1)
#define HPC3_DMACTRL_DIR    (1u << 2)   /* 1 = to memory, 0 = from memory */
#define HPC3_DMACTRL_ENABLE (1u << 7)

typedef struct {
    uint8 regs[32];
    uint8 reg_ptr;
    uint8 asr;
    uint32 cbp;
    uint32 nbdp;
    uint32 bc;
    uint32 ctrl;
    uint32 dmacfg;
    uint32 piocfg;
    uint8 buf[WDSC_MAX_XFER];
    uint32 buf_pos;
    uint32 buf_len;
} WDSC_CTRL;

static WDSC_CTRL wdsc[WDSC_NUM_BUSES];
static SCSI_BUS wdsc_scsi_bus;

static t_stat rz_reset(DEVICE *dptr);
static t_stat rz_attach(UNIT *uptr, CONST char *cptr);
static t_stat rz_detach(UNIT *uptr);
static t_stat rz_set_type(UNIT *uptr, int32 val, CONST char *cptr, void *desc);
static t_stat rz_show_type(FILE *st, UNIT *uptr, int32 val, CONST void *desc);

static UNIT rz_unit[] = {
    { UDATA(NULL, UNIT_FIX|UNIT_ATTABLE|UNIT_ROABLE|(RZ58_DTYPE << UNIT_V_DTYPE), 512000) },
    { UDATA(NULL, UNIT_FIX|UNIT_ATTABLE|UNIT_ROABLE|(RZ58_DTYPE << UNIT_V_DTYPE), 512000) },
    { UDATA(NULL, UNIT_FIX|UNIT_ATTABLE|UNIT_ROABLE|(RZ24_DTYPE << UNIT_V_DTYPE), 409791) },
    { UDATA(NULL, UNIT_FIX|UNIT_ATTABLE|UNIT_ROABLE|(RZ24_DTYPE << UNIT_V_DTYPE), 409791) },
    { UDATA(NULL, UNIT_FIX|UNIT_ATTABLE|UNIT_ROABLE|(RRD42_DTYPE << UNIT_V_DTYPE), 1160156) },
    { UDATA(NULL, UNIT_FIX|UNIT_ATTABLE|UNIT_ROABLE|(RZ24_DTYPE << UNIT_V_DTYPE), 409791) },
    { UDATA(NULL, UNIT_FIX|UNIT_ATTABLE|UNIT_ROABLE|(RRD42_DTYPE << UNIT_V_DTYPE), 1160156) }
};

static const char *rz_description(DEVICE *dptr)
{
    (void)dptr;
    return "Western Digital WD33C93B SCSI-2 Bus Controller & HPC3 DMA (RZ0-RZ6)";
}

static MTAB rz_mod[] = {
    { SCSI_WLK, 0, NULL, "WRITEENABLED", &scsi_set_wlk, NULL, NULL, "Write enable disk" },
    { SCSI_WLK, SCSI_WLK, NULL, "LOCKED", &scsi_set_wlk, NULL, NULL, "Write lock disk" },
    { MTAB_XTD|MTAB_VUN, 0, "FORMAT", "FORMAT", &scsi_set_fmt, &scsi_show_fmt, NULL, "Set disk format" },
    { MTAB_XTD|MTAB_VUN, RZ24_DTYPE,  NULL, "RZ24",  &rz_set_type, NULL, NULL },
    { MTAB_XTD|MTAB_VUN, RZ58_DTYPE,  NULL, "RZ58",  &rz_set_type, NULL, NULL },
    { MTAB_XTD|MTAB_VUN, RRD42_DTYPE, NULL, "RRD42", &rz_set_type, NULL, NULL },
    { MTAB_XTD|MTAB_VUN, RRD42_DTYPE, NULL, "CDROM", &rz_set_type, NULL, NULL },
    { MTAB_XTD|MTAB_VUN, 0, "TYPE", NULL, NULL, &rz_show_type, NULL, "Display unit type" },
    { 0 }
};

DEVICE rz_dev = {
    "RZ", rz_unit, NULL, rz_mod,
    7, 16, 32, 1, 16, 8,
    NULL, NULL, &rz_reset,
    NULL, &rz_attach, &rz_detach,
    NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &rz_description
};

static void wdsc_raise_irq(uint32 bus, uint8 scsi_status)
{
    wdsc[bus].regs[WD_SCSI_STATUS] = scsi_status;
    wdsc[bus].asr |= WD_ASR_INT;
    ip22_int_set_local0(bus == 0 ? INT2_L0_SCSI0 : INT2_L0_SCSI1);
}

static void wdsc_clear_irq(uint32 bus)
{
    wdsc[bus].asr &= ~WD_ASR_INT;
    ip22_int_clr_local0(bus == 0 ? INT2_L0_SCSI0 : INT2_L0_SCSI1);
}

static uint32 read_be32(t_uint64 pa)
{
    t_uint64 v = 0;
    mips_phys_read_debug(pa, 4, &v);
    return (uint32)v;
}

static void wdsc_hpc3_dma_xfer(uint32 bus, t_bool to_mem, const uint8 *src, uint8 *dst, uint32 total)
{
    WDSC_CTRL *w = &wdsc[bus];
    uint32 desc = w->nbdp;
    uint32 done = 0;
    uint32 guard = 0;

    while (done < total && desc != 0 && guard++ < 4096u) {
        uint32 cbp = read_be32(desc);
        uint32 bc_word = read_be32(desc + 4u);
        uint32 nbdp = read_be32(desc + 8u);
        uint32 len = bc_word & 0x3FFFu;
        uint32 i;

        if (len == 0)
            len = 0x4000u;
        if (len > total - done)
            len = total - done;

        if (to_mem) {
            for (i = 0; i < len; i++)
                mips_phys_write_debug((t_uint64)cbp + i, 1, src[done + i]);
            mips_ifetch_invalidate_phys((t_uint64)cbp, len);
        } else {
            for (i = 0; i < len; i++) {
                t_uint64 v = 0;
                mips_phys_read_debug((t_uint64)cbp + i, 1, &v);
                dst[done + i] = (uint8)v;
            }
        }
        done += len;
        w->cbp = cbp + len;
        w->nbdp = nbdp;
        if (bc_word & 0x80000000u) /* EOX */
            break;
        desc = nbdp;
    }
}

static void wdsc_exec_select(uint32 bus)
{
    WDSC_CTRL *w = &wdsc[bus];
    uint32 target = w->regs[WD_DEST_ID] & 0x07u;
    uint32 lun = w->regs[WD_TARGET_LUN] & 0x07u;
    uint32 tc = ((uint32)w->regs[WD_TC_MSB] << 16) |
                ((uint32)w->regs[WD_TC_MID] << 8) |
                (uint32)w->regs[WD_TC_LSB];
    uint8 *cdb = &w->regs[WD_CDB_1];
    uint32 grp = (cdb[0] >> 5) & 7u;
    uint32 cdb_len = (grp == 0) ? 6u : ((grp == 1 || grp == 2) ? 10u : ((grp == 5) ? 12u : 6u));
    uint32 status = 0;
    uint32 xfer_len = 0;

    if (bus != 0 || target >= 7 || !(rz_unit[target].flags & UNIT_ATT)) {
        wdsc_raise_irq(bus, 0x42u); /* Selection timeout */
        return;
    }

    if (!scsi_arbitrate(&wdsc_scsi_bus, 0) || !scsi_select(&wdsc_scsi_bus, target)) {
        wdsc_raise_irq(bus, 0x42u);
        return;
    }

    scsi_set_atn(&wdsc_scsi_bus);
    {
        uint8 id_msg = (uint8)(0x80u | lun);
        scsi_write(&wdsc_scsi_bus, &id_msg, 1);
    }
    scsi_release_atn(&wdsc_scsi_bus);

    if (tc > WDSC_MAX_XFER)
        tc = WDSC_MAX_XFER;

    scsi_write(&wdsc_scsi_bus, cdb, cdb_len);

    if (wdsc_scsi_bus.phase == SCSI_DATI) {
        xfer_len = scsi_read(&wdsc_scsi_bus, w->buf, tc);
        if ((w->ctrl & HPC3_DMACTRL_ENABLE) && xfer_len > 0)
            wdsc_hpc3_dma_xfer(bus, TRUE, w->buf, NULL, xfer_len);
    } else if (wdsc_scsi_bus.phase == SCSI_DATO) {
        if ((w->ctrl & HPC3_DMACTRL_ENABLE) && tc > 0)
            wdsc_hpc3_dma_xfer(bus, FALSE, NULL, w->buf, tc);
        xfer_len = scsi_write(&wdsc_scsi_bus, w->buf, tc);
    }

    if (wdsc_scsi_bus.phase == SCSI_STS) {
        uint8 st = 0;
        scsi_read(&wdsc_scsi_bus, &st, 1);
        status = st;
    }
    if (wdsc_scsi_bus.phase == SCSI_MSGI) {
        uint8 msg = 0;
        scsi_read(&wdsc_scsi_bus, &msg, 1);
    }
    scsi_release(&wdsc_scsi_bus);

    w->regs[WD_TARGET_LUN] = (uint8)status;
    w->regs[WD_TC_MSB] = 0;
    w->regs[WD_TC_MID] = 0;
    w->regs[WD_TC_LSB] = 0;
    w->regs[WD_COMMAND_PHASE] = 0x60u;
    wdsc_raise_irq(bus, 0x16u); /* Select-and-transfer complete */
}

uint32 ip22_wdsc_pio_read(uint32 bus, uint32 off)
{
    WDSC_CTRL *w;
    if (bus >= WDSC_NUM_BUSES)
        return 0;
    w = &wdsc[bus];
    if ((off & 0x07u) == 0x03u)
        return w->asr;
    if ((off & 0x07u) == 0x07u) {
        uint8 r = w->reg_ptr & 0x1Fu;
        uint8 v = w->regs[r];
        if (r == WD_SCSI_STATUS)
            wdsc_clear_irq(bus);
        if (r != WD_DATA && r != WD_SCSI_STATUS)
            w->reg_ptr = (uint8)((r + 1u) & 0x1Fu);
        return v;
    }
    return 0;
}

void ip22_wdsc_pio_write(uint32 bus, uint32 off, uint32 val)
{
    WDSC_CTRL *w;
    if (bus >= WDSC_NUM_BUSES)
        return;
    w = &wdsc[bus];
    if ((off & 0x07u) == 0x03u) {
        w->reg_ptr = (uint8)(val & 0x1Fu);
    } else if ((off & 0x07u) == 0x07u) {
        uint8 r = w->reg_ptr & 0x1Fu;
        w->regs[r] = (uint8)(val & 0xFFu);
        if (r == WD_COMMAND) {
            uint8 cmd = (uint8)(val & 0xFFu);
            if (cmd == WD_CMD_RESET) {
                wdsc_raise_irq(bus, 0x00u);
            } else if (cmd == WD_CMD_SEL_ATN || cmd == WD_CMD_SEL_NO_ATN) {
                wdsc_exec_select(bus);
            } else if (cmd == WD_CMD_ABORT) {
                wdsc_raise_irq(bus, 0x16u);
            }
        }
        if (r != WD_DATA && r != WD_SCSI_STATUS)
            w->reg_ptr = (uint8)((r + 1u) & 0x1Fu);
    }
}

uint32 ip22_wdsc_dma_read(uint32 bus, uint32 off)
{
    WDSC_CTRL *w;
    if (bus >= WDSC_NUM_BUSES)
        return 0;
    w = &wdsc[bus];
    switch (off & 0x1Cu) {
    case 0x00u: return w->cbp;
    case 0x04u: return w->nbdp;
    case 0x08u: return w->bc;
    case 0x0Cu: return w->ctrl;
    case 0x18u: return w->dmacfg;
    case 0x1Cu: return w->piocfg;
    default:    return 0;
    }
}

void ip22_wdsc_dma_write(uint32 bus, uint32 off, uint32 val)
{
    WDSC_CTRL *w;
    if (bus >= WDSC_NUM_BUSES)
        return;
    w = &wdsc[bus];
    switch (off & 0x1Cu) {
    case 0x00u: w->cbp = val; break;
    case 0x04u: w->nbdp = val; break;
    case 0x08u: w->bc = val; break;
    case 0x0Cu:
        w->ctrl = val;
        if (val & HPC3_DMACTRL_IRQ)
            wdsc_clear_irq(bus);
        break;
    case 0x18u: w->dmacfg = val; break;
    case 0x1Cu: w->piocfg = val; break;
    default: break;
    }
}

static t_stat rz_set_type(UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
    (void)cptr; (void)desc;
    if (uptr->flags & UNIT_ATT)
        return SCPE_ALATT;
    uptr->flags = (uptr->flags & ~UNIT_DTYPE) | ((uint32)val << UNIT_V_DTYPE);
    uptr->capac = rzdev_tab[val].lbn;
    return SCPE_OK;
}

static t_stat rz_show_type(FILE *st, UNIT *uptr, int32 val, CONST void *desc)
{
    (void)val; (void)desc;
    fprintf(st, "%s", rzdev_tab[GET_DTYPE(uptr->flags)].name);
    return SCPE_OK;
}

static t_stat rz_reset(DEVICE *dptr)
{
    uint32 i;
    (void)dptr;
    memset(wdsc, 0, sizeof(wdsc));
    scsi_init(&wdsc_scsi_bus, WDSC_MAX_XFER);
    for (i = 0; i < 7; i++) {
        scsi_add_unit(&wdsc_scsi_bus, i, &rz_unit[i]);
        scsi_set_unit(&wdsc_scsi_bus, &rz_unit[i], &rzdev_tab[GET_DTYPE(rz_unit[i].flags)]);
    }
    scsi_reset(&wdsc_scsi_bus);
    return SCPE_OK;
}

static t_stat rz_attach(UNIT *uptr, CONST char *cptr)
{
    return scsi_attach(uptr, cptr);
}

static t_stat rz_detach(UNIT *uptr)
{
    return scsi_detach(uptr);
}
