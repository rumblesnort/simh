/* alpha_periph.c: Era Peripherals for DEC Alpha AXP (ARM64 native target)
   - TZ0:  SCSI Sequential-Access Tape Drive (DEC TZ88 DLT4000, Target 6)
   - FD0:  Intel 82077AA / uPD765 Floppy Controller + 8237A ISA DMA (IRQ 6)
   - IDE:  CMD646 PCI IDE Controller (Bus 0 Slot 4, IDE0..IDE3)
   - SB:   ESS1888 / SoundBlaster 16 ISA Audio (0x220..0x22F, IRQ 5)
   - KBD:  i8042 PS/2 Keyboard & Mouse Controller (0x60/0x64, IRQ 1 / IRQ 12)
   - VGA:  PCI VGA Framebuffer (S3 Trio64V+ 5333:8811, Bus 1 Slot 12)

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
*/

#include "alpha_defs.h"
#include "alpha_sys_defs.h"
#include "sim_tape.h"

/* ======================================================================
   1. SCSI Tape Drive (TZ0: DEC TZ88 DLT4000, SCSI Target 6)
   ====================================================================== */

static UNIT tz_units[1] = {
    { UDATA (NULL, UNIT_ATTABLE + UNIT_DISABLE + UNIT_ROABLE, 0) }
    };

static t_stat tz_attach (UNIT *uptr, CONST char *cptr)
{
return sim_tape_attach (uptr, cptr);
}

static t_stat tz_detach (UNIT *uptr)
{
return sim_tape_detach (uptr);
}

static t_stat tz_reset (DEVICE *dptr)
{
(void) dptr;
sim_tape_rewind (&tz_units[0]);
return SCPE_OK;
}

static const char *tz_description (DEVICE *dptr)
{
(void) dptr;
return "DEC TZ88 (Quantum DLT4000) sequential-access SCSI tape drive (ISP1020 target 6)";
}

static MTAB tz_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "DEC TZ88 DLT4000 SCSI Tape", NULL,
      NULL, NULL, NULL, "Display SCSI tape drive model" },
    { MTAB_XTD|MTAB_VDV, 0, "SCSI target 6 (ISP1020)", NULL,
      NULL, NULL, NULL, "Display SCSI target assignment" },
    { MTAB_XTD|MTAB_VDV, 0, "S/N=CX8800006", NULL,
      NULL, NULL, NULL, "Display tape drive serial number" },
    { 0 }
    };

DEVICE tz_dev = {
    "TZ", tz_units, NULL, tz_mod,
    1, 10, 31, 1, 8, 8,
    NULL, NULL, &tz_reset,
    NULL, &tz_attach, &tz_detach,
    NULL, DEV_DISABLE | DEV_TAPE, 0, NULL,
    NULL, NULL, NULL, &sim_tape_attach_help, NULL, &tz_description
    };

void tz_exec_scsi (const uint8 *iocb, uint32 handle, uint8 lun, const uint8 *cdb,
                   uint32 (*dma_xfer)(const uint8 *, uint8 *, uint32, t_bool),
                   void (*status_cb)(uint32, uint16, uint16, uint16, uint32),
                   uint8 *sense_buf)
{
UNIT *u = &tz_units[0];
static uint8 tbuf[262144];

if ((tz_dev.flags & DEV_DIS) || (u->flags & UNIT_DIS) ||
    !(u->flags & UNIT_ATT) || u->fileref == NULL) {
    status_cb (handle, 0, 0x0001u, 0x0100u, 0);         /* CS_INCOMPLETE + SF_GOT_BUS -> selection timeout */
    return;
    }
if (lun != 0) {
    if (cdb[0] == 0x12) {
        uint32 alen = (cdb[4] < 36u)? cdb[4]: 36u;
        memset (tbuf, 0, 36);
        tbuf[0] = 0x7F;
        dma_xfer (iocb, tbuf, alen, TRUE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        }
    else {
        memset (sense_buf, 0, 18);
        sense_buf[0] = 0x70; sense_buf[2] = 0x05; sense_buf[7] = 10; sense_buf[12] = 0x25;
        status_cb (handle, 0x02u, 0, 0x0E00u, 0);
        }
    return;
    }

switch (cdb[0]) {
    case 0x00:                                          /* TEST UNIT READY */
    case 0x1E:                                          /* PREVENT/ALLOW */
    case 0x1B:                                          /* LOAD/UNLOAD */
        if (cdb[0] == 0x1B && (cdb[4] & 1u) == 0)
            sim_tape_rewind (u);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
    case 0x01:                                          /* REWIND */
        sim_tape_rewind (u);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
    case 0x03: {                                        /* REQUEST SENSE */
        uint32 alen = (cdb[4] < 18u)? cdb[4]: 18u;
        dma_xfer (iocb, sense_buf, alen, TRUE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x05: {                                        /* READ BLOCK LIMITS */
        memset (tbuf, 0, 6);
        tbuf[1] = 0x04; tbuf[2] = 0x00; tbuf[3] = 0x00; /* Max 256KB */
        tbuf[4] = 0x00; tbuf[5] = 0x01;                 /* Min 1 byte */
        dma_xfer (iocb, tbuf, 6u, TRUE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x12: {                                        /* INQUIRY */
        uint32 alen = (cdb[4] < 36u)? cdb[4]: 36u;
        memset (tbuf, 0, 36);
        tbuf[0] = 0x01;                                 /* Sequential-access */
        tbuf[1] = 0x80;                                 /* Removable */
        tbuf[2] = 0x02; tbuf[3] = 0x02; tbuf[4] = 31;
        memcpy (tbuf + 8,  "DEC     ", 8);
        memcpy (tbuf + 16, "TZ88     (C) DEC", 16);
        memcpy (tbuf + 32, "CD50", 4);
        dma_xfer (iocb, tbuf, alen, TRUE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x1A: {                                        /* MODE SENSE(6) */
        uint32 alen = (cdb[4] < 12u)? cdb[4]: 12u;
        memset (tbuf, 0, 12);
        tbuf[0] = 11;
        tbuf[2] = sim_tape_wrp (u)? 0x80: 0x00;
        tbuf[3] = 8;
        dma_xfer (iocb, tbuf, alen, TRUE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x15: {                                        /* MODE SELECT(6) */
        uint32 alen = (cdb[4] < 64u)? cdb[4]: 64u;
        if (alen > 0)
            dma_xfer (iocb, tbuf, alen, FALSE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x08: {                                        /* READ(6) */
        t_bool fixed = (cdb[1] & 1u) != 0;
        uint32 len = (((uint32) cdb[2]) << 16) | (((uint32) cdb[3]) << 8) | cdb[4];
        uint32 req_bytes = fixed? (len * 512u): len;
        t_mtrlnt bc = 0;
        t_stat st;
        if (req_bytes > sizeof (tbuf)) req_bytes = sizeof (tbuf);
        st = sim_tape_rdrecf (u, tbuf, &bc, req_bytes);
        if (st == MTSE_OK) {
            uint32 xfer = (bc < req_bytes)? bc: req_bytes;
            dma_xfer (iocb, tbuf, xfer, TRUE);
            status_cb (handle, 0, 0, 0x0E00u, req_bytes - xfer);
            }
        else if (st == MTSE_TMK) {
            memset (sense_buf, 0, 18);
            sense_buf[0] = 0xF0; sense_buf[2] = 0x80; sense_buf[7] = 10; /* Filemark */
            status_cb (handle, 0x02u, 0, 0x0E00u, req_bytes);
            }
        else {
            memset (sense_buf, 0, 18);
            sense_buf[0] = 0xF0; sense_buf[2] = 0x08; sense_buf[7] = 10; /* Blank Check / EOM */
            status_cb (handle, 0x02u, 0, 0x0E00u, req_bytes);
            }
        break;
        }
    case 0x0A: {                                        /* WRITE(6) */
        t_bool fixed = (cdb[1] & 1u) != 0;
        uint32 len = (((uint32) cdb[2]) << 16) | (((uint32) cdb[3]) << 8) | cdb[4];
        uint32 req_bytes = fixed? (len * 512u): len;
        if (sim_tape_wrp (u)) {
            memset (sense_buf, 0, 18);
            sense_buf[0] = 0x70; sense_buf[2] = 0x07; sense_buf[7] = 10; sense_buf[12] = 0x27;
            status_cb (handle, 0x02u, 0, 0x0E00u, 0);
            break;
            }
        if (req_bytes > sizeof (tbuf)) req_bytes = sizeof (tbuf);
        dma_xfer (iocb, tbuf, req_bytes, FALSE);
        if (sim_tape_wrrecf (u, tbuf, req_bytes) == MTSE_OK)
            status_cb (handle, 0, 0, 0x0E00u, 0);
        else
            status_cb (handle, 0x02u, 0, 0x0E00u, req_bytes);
        break;
        }
    case 0x10: {                                        /* WRITE FILEMARKS(6) */
        uint32 cnt = (((uint32) cdb[2]) << 16) | (((uint32) cdb[3]) << 8) | cdb[4];
        uint32 i;
        for (i = 0; i < cnt; i++)
            sim_tape_wrtmk (u);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x11: {                                        /* SPACE(6) */
        int32 cnt = (int32) ((((uint32) cdb[2]) << 16) | (((uint32) cdb[3]) << 8) | cdb[4]);
        uint32 skipped = 0;
        if (cnt & 0x800000) cnt |= ~0xFFFFFF;
        if ((cdb[1] & 3u) == 0) {
            if (cnt >= 0) sim_tape_sprecsf (u, (uint32) cnt, &skipped);
            else sim_tape_sprecsr (u, (uint32) (-cnt), &skipped);
            }
        else if ((cdb[1] & 3u) == 1) {
            if (cnt >= 0) sim_tape_spfilef (u, (uint32) cnt, &skipped);
            else sim_tape_spfiler (u, (uint32) (-cnt), &skipped);
            }
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x19:                                          /* ERASE */
        sim_tape_wreom (u);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
    default:
        memset (sense_buf, 0, 18);
        sense_buf[0] = 0x70; sense_buf[2] = 0x05; sense_buf[7] = 10; sense_buf[12] = 0x20;
        status_cb (handle, 0x02u, 0, 0x0E00u, 0);
        break;
    }
}

/* ======================================================================
   2. 8237A ISA DMA + 82077AA / uPD765 Floppy Controller (FD0, IRQ 6)
   ====================================================================== */

static struct {
    uint16 addr[8];
    uint16 count[8];
    uint8  page[8];
    uint8  ff;
    uint8  mask;
    uint8  mode[8];
    } dma8237;

static uint32 dma8237_ch_addr (uint32 ch)
{
return ((uint32) dma8237.page[ch & 7u] << 16) | dma8237.addr[ch & 7u];
}

uint32 dma8237_io_rd (uint32 port, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
*hit = FALSE;
(void) lnt;
if (p <= 0x0Fu) {
    *hit = TRUE;
    if (p < 0x08u) {
        uint32 ch = p >> 1;
        uint16 v = (p & 1u) ? dma8237.count[ch] : dma8237.addr[ch];
        uint8 res = dma8237.ff ? (uint8) (v >> 8) : (uint8) (v & 0xFFu);
        dma8237.ff ^= 1u;
        return res;
        }
    if (p == 0x08u) return 0;                           /* Status */
    return 0xFFu;
    }
if (p >= 0x80u && p <= 0x8Fu) {
    *hit = TRUE;
    if (p == 0x81u) return dma8237.page[2];
    if (p == 0x83u) return dma8237.page[1];
    if (p == 0x87u) return dma8237.page[0];
    if (p == 0x82u) return dma8237.page[3];
    return 0;
    }
if (p >= 0xC0u && p <= 0xDFu) {
    *hit = TRUE;
    return 0;
    }
return 0xFFFFFFFFu;
}

void dma8237_io_wr (uint32 port, uint32 val, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
uint8 b = (uint8) (val & 0xFFu);
*hit = FALSE;
(void) lnt;
if (p <= 0x0Fu) {
    *hit = TRUE;
    if (p < 0x08u) {
        uint32 ch = p >> 1;
        uint16 *dst = (p & 1u) ? &dma8237.count[ch] : &dma8237.addr[ch];
        if (dma8237.ff == 0) *dst = (*dst & 0xFF00u) | b;
        else *dst = (*dst & 0x00FFu) | ((uint16) b << 8);
        dma8237.ff ^= 1u;
        }
    else if (p == 0x0Au) {
        uint8 ch = b & 3u;
        if (b & 4u) dma8237.mask |= (1u << ch);
        else dma8237.mask &= ~(1u << ch);
        }
    else if (p == 0x0Bu) dma8237.mode[b & 3u] = b;
    else if (p == 0x0Cu) dma8237.ff = 0;
    else if (p == 0x0Du) { dma8237.ff = 0; dma8237.mask = 0x0Fu; }
    return;
    }
if (p >= 0x80u && p <= 0x8Fu) {
    *hit = TRUE;
    if (p == 0x81u) dma8237.page[2] = b;
    else if (p == 0x83u) dma8237.page[1] = b;
    else if (p == 0x87u) dma8237.page[0] = b;
    else if (p == 0x82u) dma8237.page[3] = b;
    return;
    }
if (p >= 0xC0u && p <= 0xDFu) {
    *hit = TRUE;
    return;
    }
}

static struct {
    uint8 dor;
    uint8 msr;
    uint8 dir;
    uint8 cmd[16];
    uint8 cmd_len;
    uint8 cmd_need;
    uint8 res[16];
    uint8 res_len;
    uint8 res_pos;
    uint8 cyl;
    uint8 st0;
    t_bool irq;
    } fdc;

static UNIT fd_units[1] = {
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE, 1474560) }
    };

static t_stat fd_reset (DEVICE *dptr)
{
(void) dptr;
memset (&fdc, 0, sizeof (fdc));
fdc.msr = 0x80u;                                        /* RQM = 1 */
fdc.dor = 0x0Cu;
isa_set_irq_ext (6u, FALSE);
return SCPE_OK;
}

extern DEVICE fd_dev;

static t_stat fd_attach (UNIT *uptr, CONST char *cptr)
{
t_stat st = alpha_disk_attach (uptr, cptr, 512u);
/* Keep FD disabled by default when no floppy image is attached so OS probes
   (such as NetBSD/alpha fd0/fd1 disklabel checks) do not suffer empty-drive
   timeouts/errors; auto-enable the controller when the user attaches media. */
if (st == SCPE_OK)
    fd_dev.flags &= ~DEV_DIS;
return st;
}

static t_stat fd_detach (UNIT *uptr)
{
return alpha_disk_detach (uptr);
}

static const char *fd_description (DEVICE *dptr)
{
(void) dptr;
return "Intel 82077AA / uPD765 floppy disk controller with 8237A DMA (ISA 0x3F0-0x3F7, IRQ 6, DMA 2)";
}

static MTAB fd_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "Intel 82077AA / uPD765 Floppy", NULL,
      NULL, NULL, NULL, "Display floppy controller model" },
    { MTAB_XTD|MTAB_VDV, 0, "ISA 0x3F0-0x3F7, IRQ 6, DMA 2", NULL,
      NULL, NULL, NULL, "Display floppy I/O, IRQ, and DMA" },
    { MTAB_XTD|MTAB_VDV, 0, "S/N=FD82077-00", NULL,
      NULL, NULL, NULL, "Display floppy controller serial number" },
    { MTAB_XTD|MTAB_VUN|MTAB_VALR, 0, "FORMAT", "FORMAT={AUTO|SIMH|VHD|RAW|GZIP}",
      &alpha_disk_set_fmt, &alpha_disk_show_fmt, NULL, "Set/Display disk format" },
    { MTAB_XTD|MTAB_VUN|MTAB_VALR, 0, "CAPAC", "CAPAC=MB",
      &sim_disk_set_capac, &sim_disk_show_capac, NULL, "Set/Display disk capacity" },
    { 0 }
    };

DEVICE fd_dev = {
    "FD", fd_units, NULL, fd_mod,
    1, 16, 24, 1, 16, 8,
    NULL, NULL, &fd_reset,
    NULL, &fd_attach, &fd_detach,
    NULL, DEV_DISABLE | DEV_DISK | DEV_DIS,             /* Disabled until SET FD ENABLE or ATTACH FD0 */
    0, NULL, NULL, NULL, NULL, &sim_disk_attach_help, NULL, &fd_description
    };

static void fdc_exec (void)
{
uint8 op = fdc.cmd[0] & 0x1Fu;
UNIT *u = &fd_units[0];
fdc.res_len = 0;
fdc.res_pos = 0;

switch (op) {
    case 0x03u:                                         /* SPECIFY */
    case 0x12u:                                         /* PERPENDICULAR MODE */
    case 0x13u:                                         /* CONFIGURE */
        fdc.msr = 0x80u;
        return;
    case 0x14u:                                         /* LOCK / UNLOCK */
        fdc.res[0] = (fdc.cmd[0] & 0x80u)? 0x10u: 0x00u;
        fdc.res_len = 1u;
        fdc.msr = 0xD0u;
        return;
    case 0x04u:                                         /* SENSE DRIVE STATUS */
        fdc.res[0] = (fdc.cmd[1] & 0x07u) | ((fdc.cyl == 0)? 0x10u: 0x00u) | 0x20u;
        fdc.res_len = 1u;
        fdc.msr = 0xD0u;
        return;
    case 0x07u:                                         /* RECALIBRATE */
        fdc.cyl = 0;
        if ((fdc.cmd[1] & 3u) != 0 || !(u->flags & UNIT_ATT))
            fdc.st0 = 0x50u | (fdc.cmd[1] & 3u);        /* Abnormal termination + Equipment Check (no drive/media) */
        else
            fdc.st0 = 0x20u | (fdc.cmd[1] & 3u);
        fdc.msr = 0x80u;
        if (fdc.dor & 0x08u) { fdc.irq = TRUE; isa_set_irq_ext (6u, TRUE); }
        return;
    case 0x08u:                                         /* SENSE INTERRUPT */
        fdc.res[0] = fdc.st0;
        fdc.res[1] = fdc.cyl;
        fdc.res_len = 2u;
        fdc.msr = 0xD0u;
        fdc.irq = FALSE;
        isa_set_irq_ext (6u, FALSE);
        return;
    case 0x0Fu:                                         /* SEEK */
        fdc.cyl = fdc.cmd[2];
        fdc.st0 = ((fdc.cmd[1] & 3u) != 0 || !(u->flags & UNIT_ATT))
                  ? (0x48u | (fdc.cmd[1] & 3u)) : (0x20u | (fdc.cmd[1] & 3u));
        fdc.msr = 0x80u;
        if (fdc.dor & 0x08u) { fdc.irq = TRUE; isa_set_irq_ext (6u, TRUE); }
        return;
    case 0x0Au:                                         /* READ ID */
        if ((fdc.cmd[1] & 3u) != 0 || !(u->flags & UNIT_ATT)) {
            fdc.st0 = 0x48u | (fdc.cmd[1] & 3u);        /* Not Ready */
            fdc.res[0] = fdc.st0; fdc.res[1] = 0x01u; fdc.res[2] = 0;
            }
        else {
            fdc.res[0] = 0x00u; fdc.res[1] = 0; fdc.res[2] = 0;
            }
        fdc.res[3] = fdc.cyl; fdc.res[4] = 0; fdc.res[5] = 1; fdc.res[6] = 2;
        fdc.res_len = 7u;
        fdc.msr = 0xD0u;
        if (fdc.dor & 0x08u) { fdc.irq = TRUE; isa_set_irq_ext (6u, TRUE); }
        return;
    case 0x06u:                                         /* READ DATA */
    case 0x05u: {                                       /* WRITE DATA */
        uint8 c = fdc.cmd[2], h = fdc.cmd[3], r = fdc.cmd[4];
        uint32 lba = ((uint32) c * 2u + h) * 18u + (r > 0? (r - 1u): 0u);
        uint32 len = (uint32) (dma8237.count[2] + 1u);
        uint32 pa = dma8237_ch_addr (2u);
        uint8 sec[8192];
        if (len > sizeof (sec)) len = sizeof (sec);
        if ((fdc.cmd[1] & 3u) == 0 && (u->flags & UNIT_ATT)) {
            if (op == 0x06u) {
                uint32 rd = 0;
                if (alpha_disk_read_bytes (u, (t_offset) lba * 512u, sec, len, &rd) == SCPE_OK) {
                    if (rd < len) memset (sec + rd, 0, len - rd);
                    cia_dma_wr (pa, sec, len);
                    fdc.st0 = (fdc.cmd[1] & 7u);
                    }
                else {
                    fdc.st0 = 0x40u | (fdc.cmd[1] & 7u);
                    }
                }
            else if (!(u->flags & UNIT_RO)) {
                cia_dma_rd (pa, sec, len);
                alpha_disk_write_bytes (u, (t_offset) lba * 512u, sec, len, NULL);
                fdc.st0 = (fdc.cmd[1] & 7u);
                }
            else {
                fdc.st0 = (fdc.cmd[1] & 7u);
                }
            fdc.res[1] = 0;
            }
        else {
            fdc.st0 = 0x48u | (fdc.cmd[1] & 7u);        /* Abnormal termination + Not Ready */
            fdc.res[1] = 0x05u;                         /* No Data + Missing Address Mark */
            }
        fdc.res[0] = fdc.st0; fdc.res[2] = 0;
        fdc.res[3] = c; fdc.res[4] = h; fdc.res[5] = (uint8) (r + 1u); fdc.res[6] = 2;
        fdc.res_len = 7u;
        fdc.msr = 0xD0u;
        if (fdc.dor & 0x08u) { fdc.irq = TRUE; isa_set_irq_ext (6u, TRUE); }
        return;
        }
    case 0x0Eu:                                         /* DUMPREG */
        fdc.res[0] = 0x80u;
        fdc.res_len = 1u;
        fdc.msr = 0xD0u;
        return;
    case 0x10u:                                         /* VERSION */
        fdc.res[0] = 0x90u;                             /* 82077AA */
        fdc.res_len = 1u;
        fdc.msr = 0xD0u;
        return;
    default:
        fdc.res[0] = 0x80u;
        fdc.res_len = 1u;
        fdc.msr = 0xD0u;
        return;
    }
}

uint32 fdc_io_rd (uint32 port, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
*hit = FALSE;
(void) lnt;
if (p < 0x3F0u || p > 0x3F7u || p == 0x3F6u)
    return 0xFFFFFFFFu;
if ((fd_dev.flags & DEV_DIS) || (fd_units[0].flags & UNIT_DIS))
    return 0xFFFFFFFFu;
*hit = TRUE;
if (p == 0x3F0u) return fdc.irq? 0x80u: 0x00u;           /* SRA: bit 7 = INT_PENDING */
if (p == 0x3F1u) return 0x00u;                          /* SRB */
if (p == 0x3F2u) return fdc.dor;
if (p == 0x3F4u) return fdc.msr;
if (p == 0x3F5u) {
    uint8 v = (fdc.res_pos < fdc.res_len)? fdc.res[fdc.res_pos++]: 0x00u;
    if (fdc.res_pos >= fdc.res_len)
        fdc.msr = 0x80u;
    return v;
    }
if (p == 0x3F7u) return (fd_units[0].flags & UNIT_ATT)? 0x00u: 0x80u;
return 0x00u;
}

void fdc_io_wr (uint32 port, uint32 val, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
uint8 b = (uint8) (val & 0xFFu);
*hit = FALSE;
(void) lnt;
if (p < 0x3F0u || p > 0x3F7u || p == 0x3F6u)
    return;
if ((fd_dev.flags & DEV_DIS) || (fd_units[0].flags & UNIT_DIS))
    return;
*hit = TRUE;
if (p == 0x3F2u) {
    uint8 prev = fdc.dor;
    fdc.dor = b;
    if (!(prev & 4u) && (b & 4u)) {
        fdc.msr = 0x80u;
        fdc.st0 = 0xC0u;
        if (b & 8u) { fdc.irq = TRUE; isa_set_irq_ext (6u, TRUE); }
        }
    return;
    }
if (p == 0x3F5u) {
    if (fdc.cmd_len == 0) {
        uint8 op = b & 0x1Fu;
        static const uint8 cmd_sizes[32] = {
            1, 1, 9, 3, 2, 9, 9, 2, 1, 9, 2, 1, 9, 6, 1, 3,
            1, 9, 2, 4, 1, 1, 9, 1, 1, 9, 1, 1, 1, 9, 1, 1
            };
        fdc.cmd_need = cmd_sizes[op];
        }
    if (fdc.cmd_len < sizeof (fdc.cmd))
        fdc.cmd[fdc.cmd_len++] = b;
    if (fdc.cmd_len >= fdc.cmd_need) {
        fdc.cmd_len = 0;
        fdc_exec ();
        }
    }
}

/* ======================================================================
   3. CMD646 PCI IDE Controller (Bus 0, Slot 7, Func 1, IDE0..IDE3)
      Supports Legacy Compatibility mode (0x1F0/0x170, IRQ 14/15) + Native
      PCI BAR0..4, ATA LBA28/LBA48 multi-sector PIO & BMDMA, and ATAPI CD-ROM
      (PACKET PIO & BMDMA).
      Why: On DEC PWS 433au (Miata), SRM rejects unknown PCI devices on
      arbitrary Bus 0 slots ("Illegal device detected on primary bus") while
      Linux blocks legacy 0x1F0/0x170 IDE BAR claims behind the Bus 1 21152 P2P
      bridge ("no compatible bridge window"). Placing IDE on Bus 0 Slot 7
      Func 1 (where Miata's southbridge IDE function lives) passes SRM POST,
      claims 0x1F0/0x170 + ISA IRQ 14/15 on Bus 0 cleanly, and lets Debian 13
      install without non-free qlogic/1040.bin firmware.
   ====================================================================== */

#define IDE_DBG_CFG 0x01u
#define IDE_DBG_IO  0x02u
#define IDE_DBG_CMD 0x04u
#define IDE_DBG_DMA 0x08u
#define IDE_DBG_IRQ 0x10u

static uint8 ide_cfg[256] = {
    0x95, 0x10, 0x46, 0x06, 0x07, 0x00, 0x80, 0x02,     /* CMD646 Rev 3 PCI IDE */
    0x03, 0x85, 0x01, 0x01, 0x08, 0x20, 0x00, 0x00,     /* ProgIF 0x85 (Native + BM) */
    0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,     /* BAR0, BAR1 (I/O) */
    0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,     /* BAR2, BAR3 (I/O) */
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* BAR4 (16B BMDMA IO) */
    0x00, 0x00, 0x00, 0x00, 0x95, 0x10, 0x46, 0x06,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x0E, 0x01, 0x00, 0x00      /* IRQ 14, INTA# */
    };

typedef enum {
    IDE_PHASE_IDLE = 0,
    IDE_PHASE_PIO_IN,
    IDE_PHASE_PIO_OUT,
    IDE_PHASE_ATAPI_CDB,
    IDE_PHASE_ATAPI_DATA_IN
    } IDE_PHASE;

typedef struct {
    uint8  error;
    uint8  feature, feature_hob;
    uint8  seccnt, seccnt_hob;
    uint8  lba0, lba0_hob;
    uint8  lba1, lba1_hob;
    uint8  lba2, lba2_hob;
    uint8  devsel;
    uint8  status;
    uint8  ctrl;
    uint8  sense_key;
    uint8  asc;
    uint8  bm_cmd;
    uint8  bm_status;
    uint32 bm_prdt;
    t_bool irq_pend;
    IDE_PHASE phase;
    uint8  pio_buf[65536];
    uint32 pio_pos;
    uint32 pio_len;
    t_uint64 cur_lba;
    uint32 secs_left;
    t_bool is_lba48;
    uint8  cdb[12];
    uint32 cdb_pos;
    t_bool dma_pending;
    t_bool dma_to_host;
    t_bool dma_is_atapi;
    t_bool dma_is_nodata;
    t_uint64 dma_lba;
    uint32 dma_bytes;
    t_bool unatt_sig_active[2];
    } IDE_CH;

static IDE_CH ide_ch[2];
static uint32 ide_asserted_irq[2] = { 64u, 64u };

static UNIT ide_units[4] = {
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE, 0) }
    };

UNIT *alpha_ide_unit (int idx)
{
if (idx < 0 || idx >= 4)
    return NULL;
return &ide_units[idx];
}

static t_bool ide_is_cdrom (UNIT *u)
{
uint8 hdr[6];
uint32 rd = 0;
if (u == NULL || !(u->flags & UNIT_ATT) || u->fileref == NULL)
    return FALSE;
if (u->flags & UNIT_RO)
    return TRUE;
if (alpha_disk_read_bytes (u, (t_offset) 0x8000u, hdr, 6u, &rd) == SCPE_OK &&
    rd == 6u && hdr[0] == 0x01u && memcmp (hdr + 1, "CD001", 5) == 0)
    return TRUE;
return FALSE;
}

static uint32 ide_bar (uint32 idx)
{
uint32 r = 0x10u + (idx * 4u);
return ((uint32) ide_cfg[r]) | ((uint32) ide_cfg[r + 1u] << 8) |
       ((uint32) ide_cfg[r + 2u] << 16) | ((uint32) ide_cfg[r + 3u] << 24);
}

static void ide_update_irq (int c, t_bool active)
{
IDE_CH *ch = &ide_ch[c];
uint8 mrd_bit = (c == 0) ? 0x04u : 0x08u;

ch->irq_pend = active;
if (active) {
    ide_cfg[0x71] |= mrd_bit;                           /* MRDMODE_INTR_CH0/CH1 */
    if (c == 0) ide_cfg[0x50] |= 0x04u;                 /* CFR_INTR_CH0 */
    else ide_cfg[0x57] |= 0x10u;                        /* ARTTIM23_INTR_CH1 */
    ch->bm_status |= 0x04u;
    }
else {
    ide_cfg[0x71] &= ~mrd_bit;
    if (c == 0) ide_cfg[0x50] &= ~0x04u;
    else ide_cfg[0x57] &= ~0x10u;
    }
{
    uint32 pci_irq_bit = pyxis_resolve_pci_irq (ide_cfg[0x3C], 14u);
    t_bool split_ch1 = (pci_irq_bit + 1u < 32u) &&
                       ((pyxis_int_mask & (1ULL << (pci_irq_bit + 1u))) != 0);
    /* Native PCI mode routes to Pyxis (Linux writes cfg[0x3C]=bit+16, while
       SRM/Tru64/DU4.0E write bit-8; Tru64 also unmasks bit+1 for ch1). Compat
       mode still uses Pyxis when the guest unmasks pci_irq_bit, else ISA 14/15. */
    if ((ide_cfg[0x09] & (c == 0 ? 1u : 4u)) != 0 || ide_asserted_irq[c] < 64u ||
        (pci_irq_bit < 32u && (pyxis_int_mask & (1ULL << pci_irq_bit)) != 0) ||
        (c == 1 && split_ch1)) {
        uint32 ch_bit = (c == 1 && split_ch1) ? (pci_irq_bit + 1u) : pci_irq_bit;
        t_bool irq_lvl = split_ch1 ? ide_ch[c].irq_pend
                                   : (ide_ch[0].irq_pend || ide_ch[1].irq_pend);
        sim_debug (IDE_DBG_IRQ, &ide_dev, "ch%d PCI irq active=%d irq_bit=%u cfg3c=0x%02X mask=0x%08llX pending=(%d,%d)\n",
                   c, active, ch_bit, ide_cfg[0x3C], (unsigned long long) pyxis_int_mask, ide_ch[0].irq_pend, ide_ch[1].irq_pend);
        if (!active)
            isa_set_irq_ext ((uint32) (14 + c), FALSE);
        if (irq_lvl) {
            if (ide_asserted_irq[c] < 64u && ide_asserted_irq[c] != ch_bit &&
                ide_asserted_irq[c] != ide_asserted_irq[1 - c])
                pyxis_set_irq (ide_asserted_irq[c], FALSE);
            ide_asserted_irq[c] = ch_bit;
            pyxis_set_irq (ch_bit, TRUE);
            }
        else if (!split_ch1) {
            int k;
            for (k = 0; k < 2; k++) {
                if (ide_asserted_irq[k] < 64u) {
                    pyxis_set_irq (ide_asserted_irq[k], FALSE);
                    ide_asserted_irq[k] = 64u;
                    }
                }
            }
        else if (ide_asserted_irq[c] < 64u) {
            if (ide_asserted_irq[c] != ide_asserted_irq[1 - c] || !ide_ch[1 - c].irq_pend)
                pyxis_set_irq (ide_asserted_irq[c], FALSE);
            ide_asserted_irq[c] = 64u;
            }
        }
    else {
        sim_debug (IDE_DBG_IRQ, &ide_dev, "ch%d ISA irq %d active=%d cfg09=0x%02X cfg3c=0x%02X\n",
                   c, 14 + c, active, ide_cfg[0x09], ide_cfg[0x3C]);
        isa_set_irq_ext ((uint32) (14 + c), active);
        }
}
}

static void ide_raise_irq (int c)
{
if (!(ide_ch[c].ctrl & 0x02u))                          /* Respect nIEN bit */
    ide_update_irq (c, TRUE);
else
    ide_ch[c].bm_status |= 0x04u;
}

static void ide_load_signature (IDE_CH *ch, UNIT *u)
{
ch->error = 0x01u;
ch->seccnt = 0x01u;
ch->lba0 = 0x01u;
if (ide_is_cdrom (u)) {
    ch->lba1 = 0x14u;
    ch->lba2 = 0xEBu;
    /* Keep DSC (0x10) non-zero so NetBSD wdcprobe sees a present device prior
       to SRST while keeping DRDY=0 per ATAPI reset specification. */
    ch->status = 0x10u;
    }
else if ((u->flags & UNIT_ATT) != 0) {
    ch->lba1 = 0x00u;
    ch->lba2 = 0x00u;
    ch->status = 0x50u;
    }
else {
    ch->lba1 = 0xFFu;
    ch->lba2 = 0xFFu;
    ch->status = 0x00u;
    }
}

static t_stat ide_reset (DEVICE *dptr)
{
int c;
(void) dptr;
memset (ide_ch, 0, sizeof (ide_ch));
ide_cfg[0x09] = 0x85u;
memset (ide_cfg + 0x10, 0, 16u);
ide_cfg[0x10] = ide_cfg[0x14] = ide_cfg[0x18] = ide_cfg[0x1C] = 0x01u;
ide_cfg[0x50] = 0x00u;
ide_cfg[0x51] = 0x0Cu;                                  /* CNTRL: enable Primary & Secondary channels */
ide_cfg[0x57] = 0x00u;
ide_cfg[0x71] = 0x00u;
for (c = 0; c < 2; c++) {
    ide_ch[c].devsel = 0xA0u;
    ide_ch[c].bm_status = 0x60u;                        /* Drive 0 & 1 DMA capable */
    ide_load_signature (&ide_ch[c], &ide_units[c * 2]);
    ide_ch[c].unatt_sig_active[0] = !(ide_units[c * 2].flags & UNIT_ATT);
    ide_ch[c].unatt_sig_active[1] = !(ide_units[c * 2 + 1].flags & UNIT_ATT);
    ide_update_irq (c, FALSE);
    }
isa_set_irq_ext (14u, FALSE);
isa_set_irq_ext (15u, FALSE);
if (ide_asserted_irq[0] < 64u) {
    pyxis_set_irq (ide_asserted_irq[0], FALSE);
    ide_asserted_irq[0] = 64u;
    }
if (ide_asserted_irq[1] < 64u) {
    pyxis_set_irq (ide_asserted_irq[1], FALSE);
    ide_asserted_irq[1] = 64u;
    }
pyxis_set_irq ((ide_cfg[0x3C] & 0x3Fu) + 8u, FALSE);
pyxis_set_irq ((ide_cfg[0x3C] & 0x3Fu) + 9u, FALSE);
pyxis_set_irq (29u, FALSE);
return SCPE_OK;
}

static t_stat ide_attach (UNIT *uptr, CONST char *cptr)
{
t_stat st = alpha_disk_attach (uptr, cptr, 512u);
if (st == SCPE_OK) {
    int idx = (int) (uptr - ide_units);
    if (idx >= 0 && idx < 4) {
        ide_load_signature (&ide_ch[idx / 2], &ide_units[(idx & ~1)]);
        ide_ch[idx / 2].unatt_sig_active[idx & 1] = FALSE;
        }
    }
return st;
}

static t_stat ide_detach (UNIT *uptr)
{
return alpha_disk_detach (uptr);
}

static DEBTAB ide_debug[] = {
    { "CFG", IDE_DBG_CFG, "PCI config reads/writes" },
    { "IO",  IDE_DBG_IO,  "IDE taskfile / BMIO reads/writes" },
    { "CMD", IDE_DBG_CMD, "ATA/ATAPI commands" },
    { "DMA", IDE_DBG_DMA, "BMDMA transfers" },
    { "IRQ", IDE_DBG_IRQ, "IRQ assertions/clears" },
    { NULL, 0, NULL }
    };

static t_stat ide_show_unit_info (FILE *st, UNIT *uptr, int32 val, CONST void *desc)
{
static const char *const chan_role[4] = {
    "Primary Master", "Primary Slave", "Secondary Master", "Secondary Slave"
    };
int idx = (int) (uptr - ide_units);
(void) val; (void) desc;
if (idx < 0 || idx >= 4)
    return SCPE_IERR;
fprintf (st, "%s, S/N=CMD0646-U%d", chan_role[idx], idx);
return SCPE_OK;
}

static const char *ide_description (DEVICE *dptr)
{
(void) dptr;
return "CMD Technology PCI0646 dual-channel EIDE/ATAPI controller (1095:0646 rev 3, PCI0 slot 7 fn 1)";
}

static MTAB ide_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "CMD PCI0646 EIDE (1095:0646 rev 3)", NULL,
      NULL, NULL, NULL, "Display IDE controller model" },
    { MTAB_XTD|MTAB_VDV, 0, "PCI0 slot 7 fn 1, IRQ 14/15", NULL,
      NULL, NULL, NULL, "Display PCI location and IRQs" },
    { MTAB_XTD|MTAB_VDV, 0, "S/N=CMD0646-03", NULL,
      NULL, NULL, NULL, "Display IDE controller serial number" },
    { MTAB_XTD|MTAB_VUN, 0, "CHANNEL", NULL,
      NULL, &ide_show_unit_info, NULL, "Display IDE channel role and serial" },
    { MTAB_XTD|MTAB_VUN|MTAB_VALR, 0, "FORMAT", "FORMAT={AUTO|SIMH|VHD|RAW|GZIP}",
      &alpha_disk_set_fmt, &alpha_disk_show_fmt, NULL, "Set/Display disk format" },
    { MTAB_XTD|MTAB_VUN|MTAB_VALR, 0, "CAPAC", "CAPAC=MB",
      &sim_disk_set_capac, &sim_disk_show_capac, NULL, "Set/Display disk capacity" },
    { 0 }
    };

DEVICE ide_dev = {
    "IDE", ide_units, NULL, ide_mod,
    4, 16, 8, 1, 16, 8,
    NULL, NULL, &ide_reset,
    NULL, &ide_attach, &ide_detach,
    NULL, DEV_DISABLE | DEV_DIS | DEV_DISK | DEV_DEBUG,   /* Disabled by default; SET IDE ENABLE */
    0, ide_debug, NULL, NULL, NULL, &sim_disk_attach_help, NULL, &ide_description
    };

static void ide_put_id_ascii (uint16 *w, int start_word, int nwords, const char *s)
{
int i;
size_t slen = strlen (s);
for (i = 0; i < nwords; i++) {
    uint8 hi = (uint8) (((size_t) (i * 2) < slen) ? s[i * 2] : ' ');
    uint8 lo = (uint8) (((size_t) (i * 2 + 1) < slen) ? s[i * 2 + 1] : ' ');
    w[start_word + i] = ((uint16) hi << 8) | lo;
    }
}

static void ide_identify (IDE_CH *ch, UNIT *u, t_bool atapi_pkt)
{
uint16 id[256];
t_offset fsz = (u->flags & UNIT_ATT) ? alpha_disk_size (u) : 0;
t_uint64 secs = (t_uint64) (fsz / 512u);
uint32 secs28 = (secs > 0x0FFFFFFFull) ? 0x0FFFFFFFu : (uint32) secs;
memset (id, 0, sizeof (id));
if (atapi_pkt) {
    id[0] = 0x85C0u;                                    /* ATAPI, CD-ROM, removable, 12B packet */
    ide_put_id_ascii (id, 10, 10, "SIMH0001");
    ide_put_id_ascii (id, 23, 4, "1.0");
    ide_put_id_ascii (id, 27, 20, "SIMH-ALPHA CD-ROM");
    id[49] = 0x0300u;                                   /* DMA + LBA supported */
    id[53] = 0x0007u;
    id[63] = 0x0407u;                                   /* MWDMA0-2, MWDMA2 selected */
    id[80] = 0x007Eu;                                   /* ATA-1..ATA-6 */
    id[88] = 0x043Fu;                                   /* UDMA0-5 */
    }
else {
    t_uint64 ncyl = secs28 / (16u * 63u);
    if (ncyl > 16383u) ncyl = 16383u;
    if (ncyl == 0u) ncyl = 1u;
    id[0] = 0x0040u;
    id[1] = (uint16) ncyl;
    id[3] = 16u;
    id[6] = 63u;
    ide_put_id_ascii (id, 10, 10, "SIMH0000");
    ide_put_id_ascii (id, 23, 4, "1.0");
    ide_put_id_ascii (id, 27, 20, "SIMH-ALPHA IDE DISK");
    id[47] = 0x8001u;
    id[49] = 0x0300u;                                   /* DMA + LBA supported */
    id[53] = 0x0007u;
    id[54] = (uint16) ncyl;
    id[55] = 16u;
    id[56] = 63u;
    id[57] = (uint16) (secs28 & 0xFFFFu);
    id[58] = (uint16) (secs28 >> 16);
    id[59] = 0x0101u;
    id[60] = (uint16) (secs28 & 0xFFFFu);
    id[61] = (uint16) (secs28 >> 16);
    id[63] = 0x0407u;                                   /* MWDMA0-2, MWDMA2 selected */
    id[80] = 0x007Eu;
    id[82] = 0x4200u;
    id[83] = 0x4400u;                                   /* LBA48 supported */
    id[86] = 0x0400u;                                   /* LBA48 enabled */
    id[88] = 0x043Fu;
    id[100] = (uint16) (secs & 0xFFFFu);
    id[101] = (uint16) ((secs >> 16) & 0xFFFFu);
    id[102] = (uint16) ((secs >> 32) & 0xFFFFu);
    id[103] = (uint16) ((secs >> 48) & 0xFFFFu);
    }
{
    uint32 i;
    for (i = 0; i < 256u; i++) {
        ch->pio_buf[i * 2u] = (uint8) (id[i] & 0xFFu);
        ch->pio_buf[i * 2u + 1u] = (uint8) (id[i] >> 8);
        }
}
ch->pio_pos = 0;
ch->pio_len = 512u;
ch->secs_left = 1u;
ch->phase = IDE_PHASE_PIO_IN;
ch->status = 0x58u;                                     /* DRDY | DSC | DRQ */
}

static t_bool ide_pio_start_sector (IDE_CH *ch, UNIT *u, t_bool write)
{
if (ch->secs_left == 0 || !(u->flags & UNIT_ATT))
    return FALSE;
if (!write) {
    uint32 rd = 0;
    memset (ch->pio_buf, 0, 512u);
    alpha_disk_read_bytes (u, (t_offset) (ch->cur_lba * 512ull), ch->pio_buf, 512u, &rd);
    ch->phase = IDE_PHASE_PIO_IN;
    }
else {
    ch->phase = IDE_PHASE_PIO_OUT;
    }
ch->pio_pos = 0;
ch->pio_len = 512u;
ch->status = 0x58u;                                     /* DRDY | DSC | DRQ */
return TRUE;
}

static void ide_finish_dma (int c, IDE_CH *ch, UNIT *u)
{
uint32 prdt_pa = ch->bm_prdt & ~3u;
t_offset disk_off = ch->dma_is_atapi
    ? (t_offset) (ch->dma_lba * 2048ull)
    : (t_offset) (ch->dma_lba * 512ull);
uint32 rem = ch->dma_bytes;
uint32 pos = 0;
uint32 iter = 0;

if (ch->dma_is_nodata) {
    ch->dma_pending = FALSE;
    ch->dma_is_nodata = FALSE;
    ch->bm_status = (ch->bm_status & ~0x03u) | 0x04u;
    ch->bm_cmd &= ~0x01u;
    ch->seccnt = 0x03u;
    ch->status = 0x50u;
    ide_raise_irq (c);
    return;
    }

while (rem > 0 && iter < 4096u) {
    uint8 ent[8];
    uint32 paddr, cnt, chunk;
    t_bool eot;
    if (!cia_dma_rd (prdt_pa, ent, 8u)) {
        ch->bm_status |= 0x02u;
        break;
        }
    paddr = ((uint32) ent[0]) | (((uint32) ent[1]) << 8) |
            (((uint32) ent[2]) << 16) | (((uint32) ent[3]) << 24);
    cnt = ((uint32) ent[4]) | (((uint32) ent[5]) << 8);
    if (cnt == 0u) cnt = 65536u;
    eot = (ent[7] & 0x80u) != 0;
    chunk = (cnt < rem) ? cnt : rem;
    if (ch->dma_is_atapi && ch->dma_lba == ~0ULL) {
        /* Metadata buffer already generated in ch->pio_buf */
        uint32 bchunk = (pos < ch->pio_len) ? ((chunk < (ch->pio_len - pos)) ? chunk : (ch->pio_len - pos)) : 0u;
        if (bchunk > 0)
            cia_dma_wr (paddr, ch->pio_buf + pos, bchunk);
        }
    else if (ch->dma_to_host) {
        uint32 off2 = 0;
        while (off2 < chunk) {
            uint8 tmp[4096];
            uint32 step = ((chunk - off2) < sizeof (tmp)) ? (chunk - off2) : (uint32) sizeof (tmp);
            uint32 rd = 0;
            memset (tmp, 0, step);
            alpha_disk_read_bytes (u, disk_off + pos + off2, tmp, step, &rd);
            if (!cia_dma_wr (paddr + off2, tmp, step)) {
                ch->bm_status |= 0x02u;
                break;
                }
            off2 += step;
            }
        }
    else {
        uint32 off2 = 0;
        while (off2 < chunk) {
            uint8 tmp[4096];
            uint32 step = ((chunk - off2) < sizeof (tmp)) ? (chunk - off2) : (uint32) sizeof (tmp);
            if (!cia_dma_rd (paddr + off2, tmp, step)) {
                ch->bm_status |= 0x02u;
                break;
                }
            if (!(u->flags & UNIT_RO))
                alpha_disk_write_bytes (u, disk_off + pos + off2, tmp, step, NULL);
            off2 += step;
            }
        }
    pos += chunk;
    rem -= chunk;
    prdt_pa += 8u;
    iter++;
    if (eot)
        break;
    }

ch->dma_pending = FALSE;
ch->bm_status = (ch->bm_status & ~0x01u) | 0x04u;
ch->bm_cmd &= ~0x01u;
ch->seccnt = 0x03u;                                     /* ATAPI completion: C/D=1, I/O=1 */
ch->status = 0x50u;                                     /* DRDY | DSC */
ide_raise_irq (c);
}

static void ide_exec_atapi_cdb (int c, IDE_CH *ch, UNIT *u)
{
const uint8 *cdb = ch->cdb;
t_bool use_dma = (ch->feature & 0x01u) != 0;
t_bool has_data = FALSE;
uint32 total = 0;
t_offset fsz = (u->flags & UNIT_ATT) ? alpha_disk_size (u) : 0;

if (!(u->flags & UNIT_ATT) || !ide_is_cdrom (u)) {
    ch->sense_key = 0x02u; ch->asc = 0x3Au;
    ch->error = (ch->sense_key << 4);
    ch->seccnt = 0x03u;
    ch->status = 0x51u;
    ide_raise_irq (c);
    return;
    }

ch->dma_lba = ~0ULL;
ch->dma_is_atapi = TRUE;
ch->dma_is_nodata = FALSE;
ch->dma_to_host = TRUE;
memset (ch->pio_buf, 0, 512u);

switch (cdb[0]) {
    case 0x00:                                          /* TEST UNIT READY */
    case 0x1B:                                          /* START/STOP UNIT */
    case 0x1E:                                          /* PREVENT/ALLOW */
    case 0x35:                                          /* SYNCHRONIZE CACHE */
        ch->sense_key = 0; ch->asc = 0;
        break;
    case 0x03: {                                        /* REQUEST SENSE */
        uint32 alen = cdb[4];
        if (alen > 18u) alen = 18u;
        ch->pio_buf[0] = 0x70u;
        ch->pio_buf[2] = ch->sense_key;
        ch->pio_buf[7] = 10u;
        ch->pio_buf[12] = ch->asc;
        ch->sense_key = 0; ch->asc = 0;
        has_data = (alen > 0);
        total = alen;
        break;
        }
    case 0x12: {                                        /* INQUIRY */
        uint32 alen = cdb[4];
        if (alen > 36u) alen = 36u;
        ch->pio_buf[0] = 0x05u;                         /* CD/DVD-ROM */
        ch->pio_buf[1] = 0x80u;                         /* Removable */
        ch->pio_buf[2] = 0x02u;
        ch->pio_buf[3] = 0x21u;
        ch->pio_buf[4] = 31u;
        memcpy (ch->pio_buf + 8,  "SIMH    ", 8);
        memcpy (ch->pio_buf + 16, "ALPHA CD-ROM    ", 16);
        memcpy (ch->pio_buf + 32, "1.0 ", 4);
        has_data = (alen > 0);
        total = alen;
        break;
        }
    case 0x25: {                                        /* READ CAPACITY */
        uint32 last = (fsz > 2048u) ? (uint32) ((fsz / 2048u) - 1u) : 0u;
        ch->pio_buf[0] = (uint8) (last >> 24);
        ch->pio_buf[1] = (uint8) (last >> 16);
        ch->pio_buf[2] = (uint8) (last >> 8);
        ch->pio_buf[3] = (uint8) last;
        ch->pio_buf[4] = 0x00u; ch->pio_buf[5] = 0x00u;
        ch->pio_buf[6] = 0x08u; ch->pio_buf[7] = 0x00u; /* 2048 */
        has_data = TRUE;
        total = 8u;
        break;
        }
    case 0x43: {                                        /* READ TOC */
        uint32 alen = (((uint32) cdb[7]) << 8) | cdb[8];
        uint32 last = (uint32) (fsz / 2048u);
        if ((cdb[1] & 0x02u) != 0) {
            if (alen > 20u) alen = 20u;
            ch->pio_buf[1] = 18u; ch->pio_buf[2] = 1u; ch->pio_buf[3] = 1u;
            ch->pio_buf[5] = 0x14u; ch->pio_buf[6] = 1u;
            ch->pio_buf[9] = 0u; ch->pio_buf[10] = 2u; ch->pio_buf[11] = 0u;
            ch->pio_buf[13] = 0x14u; ch->pio_buf[14] = 0xAAu;
            }
        else {
            if (alen > 20u) alen = 20u;
            ch->pio_buf[1] = 18u; ch->pio_buf[2] = 1u; ch->pio_buf[3] = 1u;
            ch->pio_buf[5] = 0x14u; ch->pio_buf[6] = 1u;
            ch->pio_buf[13] = 0x14u; ch->pio_buf[14] = 0xAAu;
            ch->pio_buf[16] = (uint8) (last >> 24);
            ch->pio_buf[17] = (uint8) (last >> 16);
            ch->pio_buf[18] = (uint8) (last >> 8);
            ch->pio_buf[19] = (uint8) last;
            }
        has_data = (alen > 0);
        total = alen;
        break;
        }
    case 0x46: {                                        /* GET CONFIGURATION */
        uint32 alen = (((uint32) cdb[7]) << 8) | cdb[8];
        if (alen > 16u) alen = 16u;
        ch->pio_buf[3] = 12u;
        ch->pio_buf[7] = 0x08u;                         /* CD-ROM */
        has_data = (alen > 0);
        total = alen;
        break;
        }
    case 0x4A: {                                        /* GET EVENT STATUS NOTIFICATION */
        uint32 alen = (((uint32) cdb[7]) << 8) | cdb[8];
        if (alen > 8u) alen = 8u;
        ch->pio_buf[1] = 6u;
        ch->pio_buf[2] = 0x04u;
        ch->pio_buf[3] = 0x10u;
        ch->pio_buf[5] = 0x02u;                         /* Media present */
        has_data = (alen > 0);
        total = alen;
        break;
        }
    case 0x51: {                                        /* READ DISC INFORMATION */
        uint32 alen = (((uint32) cdb[7]) << 8) | cdb[8];
        if (alen > 34u) alen = 34u;
        ch->pio_buf[1] = 32u;
        ch->pio_buf[2] = 0x0Eu;                         /* Finalized, complete */
        ch->pio_buf[3] = 1u; ch->pio_buf[4] = 1u; ch->pio_buf[5] = 1u; ch->pio_buf[6] = 1u;
        has_data = (alen > 0);
        total = alen;
        break;
        }
    case 0x1A:                                          /* MODE SENSE(6) */
    case 0x5A: {                                        /* MODE SENSE(10) */
        uint32 alen = (cdb[0] == 0x1Au) ? cdb[4] : ((((uint32) cdb[7]) << 8) | cdb[8]);
        uint8 page = cdb[2] & 0x3Fu;
        uint32 hlen = (cdb[0] == 0x1Au) ? 4u : 8u;
        uint32 plen = hlen;
        if (cdb[0] == 0x1Au) ch->pio_buf[2] = 0x70u;
        else ch->pio_buf[3] = 0x70u;
        if (page == 0x2Au || page == 0x3Fu) {
            ch->pio_buf[hlen] = 0x2Au;
            ch->pio_buf[hlen + 1u] = 20u;
            ch->pio_buf[hlen + 2u] = 0x03u;             /* CD-R/RW/ROM read */
            ch->pio_buf[hlen + 4u] = 0x70u;
            ch->pio_buf[hlen + 6u] = 0x28u;
            plen += 22u;
            }
        if (cdb[0] == 0x1Au) ch->pio_buf[0] = (uint8) (plen - 1u);
        else { ch->pio_buf[0] = (uint8) ((plen - 2u) >> 8); ch->pio_buf[1] = (uint8) (plen - 2u); }
        if (alen > plen) alen = plen;
        has_data = (alen > 0);
        total = alen;
        break;
        }
    case 0xAD: {                                        /* READ DVD STRUCTURE */
        uint32 alen = (((uint32) cdb[8]) << 8) | cdb[9];
        if (alen > 20u) alen = 20u;
        ch->pio_buf[1] = 18u;
        ch->pio_buf[4] = 0x01u;
        has_data = (alen > 0);
        total = alen;
        break;
        }
    case 0x28:                                          /* READ(10) */
    case 0xA8: {                                        /* READ(12) */
        uint32 lba = (((uint32) cdb[2]) << 24) | (((uint32) cdb[3]) << 16) |
                     (((uint32) cdb[4]) << 8) | cdb[5];
        uint32 nblks = (cdb[0] == 0x28u)
            ? ((((uint32) cdb[7]) << 8) | cdb[8])
            : ((((uint32) cdb[6]) << 24) | (((uint32) cdb[7]) << 16) | (((uint32) cdb[8]) << 8) | cdb[9]);
        uint32 bytes = nblks * 2048u;
        if (bytes == 0u) {
            break;
            }
        ch->dma_lba = lba;
        if (!use_dma) {
            uint32 rd = 0;
            if (bytes > sizeof (ch->pio_buf))
                bytes = (uint32) sizeof (ch->pio_buf);
            memset (ch->pio_buf, 0, bytes);
            alpha_disk_read_bytes (u, (t_offset) ((t_uint64) lba * 2048ull), ch->pio_buf, bytes, &rd);
            }
        has_data = TRUE;
        total = bytes;
        break;
        }
    default:
        ch->sense_key = 0x05u; ch->asc = 0x20u;         /* Illegal Request / Invalid CDB */
        ch->error = (ch->sense_key << 4);
        ch->seccnt = 0x03u;
        ch->status = 0x51u;
        ide_raise_irq (c);
        return;
    }

if (!has_data) {
    if (use_dma && (ch->bm_cmd & 0x01u))
        ch->bm_status = (ch->bm_status & ~0x01u) | 0x04u;
    ch->seccnt = 0x03u;
    ch->status = 0x50u;
    ch->phase = IDE_PHASE_IDLE;
    if (use_dma) {
        ch->dma_pending = TRUE;
        ch->dma_is_nodata = TRUE;
        if (ch->bm_cmd & 0x01u)
            ide_finish_dma (c, ch, u);
        }
    else
        ide_raise_irq (c);
    return;
    }

if (use_dma) {
    ch->pio_len = total;
    ch->dma_pending = TRUE;
    ch->dma_bytes = total;
    ch->dma_to_host = TRUE;
    ch->dma_is_atapi = TRUE;
    ch->dma_is_nodata = FALSE;
    ch->phase = IDE_PHASE_IDLE;
    ch->status = 0xD0u;                                 /* BSY | DRDY while awaiting/running DMA */
    if (ch->bm_cmd & 0x01u)
        ide_finish_dma (c, ch, u);
    return;
    }

/* ATAPI PIO Data-In */
ch->pio_pos = 0;
ch->pio_len = total;
ch->lba1 = (uint8) (total & 0xFFu);
ch->lba2 = (uint8) ((total >> 8) & 0xFFu);
ch->seccnt = 0x02u;                                     /* C/D=0, I/O=1 (Host reads data) */
ch->phase = IDE_PHASE_ATAPI_DATA_IN;
ch->status = 0x58u;                                     /* DRDY | DSC | DRQ */
ide_raise_irq (c);
}

static void ide_wr_mrdmode (uint8 bv)
{
if (bv & 0x04u) ide_update_irq (0, FALSE);
if (bv & 0x08u) ide_update_irq (1, FALSE);
ide_cfg[0x71] = (ide_cfg[0x71] & 0x0Cu) | (bv & ~0x0Cu);
}

uint32 ide_pci_cfg_rd (uint32 bus, uint32 slot, uint32 func, uint32 reg, uint32 lnt, t_bool *hit)
{
*hit = FALSE;
if ((ide_dev.flags & DEV_DIS) || bus != 1 || slot != 10 || func != 0)
    return 0xFFFFFFFFu;
*hit = TRUE;
{
    uint32 r = reg & 0xFFu;
    uint32 v = ide_cfg[r];
    if (lnt >= L_WORD) v |= ((uint32) ide_cfg[(r + 1u) & 0xFFu]) << 8;
    if (lnt >= L_LONG) {
        v |= ((uint32) ide_cfg[(r + 2u) & 0xFFu]) << 16;
        v |= ((uint32) ide_cfg[(r + 3u) & 0xFFu]) << 24;
        }
    sim_debug (IDE_DBG_CFG, &ide_dev, "cfg_rd reg=0x%02X lnt=%u -> 0x%08X\n", r, lnt, v);
    return v;
}
}

static void ide_write_bar (uint32 off, uint32 val, uint32 size_bytes)
{
uint32 mask = ~(size_bytes - 1u);
uint32 b = (val == 0xFFFFFFFFu || val == 0xFFFFFFFEu) ? (mask | 1u) : ((val & mask) | 1u);
ide_cfg[off + 0u] = (uint8) (b & 0xFFu);
ide_cfg[off + 1u] = (uint8) ((b >> 8) & 0xFFu);
ide_cfg[off + 2u] = (uint8) ((b >> 16) & 0xFFu);
ide_cfg[off + 3u] = (uint8) ((b >> 24) & 0xFFu);
}

void ide_pci_cfg_wr (uint32 bus, uint32 slot, uint32 func, uint32 reg, uint32 val, uint32 lnt, t_bool *hit)
{
*hit = FALSE;
if ((ide_dev.flags & DEV_DIS) || bus != 1 || slot != 10 || func != 0)
    return;
*hit = TRUE;
{
    uint32 r = reg & 0xFFu;
    uint32 nb = (lnt == L_BYTE) ? 1u : (lnt == L_WORD) ? 2u : 4u;
    uint32 i;
    sim_debug (IDE_DBG_CFG, &ide_dev, "cfg_wr reg=0x%02X lnt=%u val=0x%08X\n", r, lnt, val);
    if (lnt == L_LONG) {
        if ((r == 0x10u) && (ide_cfg[0x09] & 1u)) { ide_write_bar (r, val, 8u); return; }
        if ((r == 0x14u) && (ide_cfg[0x09] & 1u)) { ide_write_bar (r, val, 4u); return; }
        if ((r == 0x18u) && (ide_cfg[0x09] & 4u)) { ide_write_bar (r, val, 8u); return; }
        if ((r == 0x1Cu) && (ide_cfg[0x09] & 4u)) { ide_write_bar (r, val, 4u); return; }
        if (r == 0x10u || r == 0x14u || r == 0x18u || r == 0x1Cu) {
            ide_cfg[r] = ide_cfg[r + 1u] = ide_cfg[r + 2u] = ide_cfg[r + 3u] = 0;
            return;
            }
        if (r == 0x20u) { ide_write_bar (r, val, 16u); return; }
        if (r == 0x24u || r == 0x30u) {
            ide_cfg[r] = ide_cfg[r + 1u] = ide_cfg[r + 2u] = ide_cfg[r + 3u] = 0;
            return;
            }
        }
    for (i = 0; i < nb; i++) {
        uint32 off = (r + i) & 0xFFu;
        uint8 bv = (uint8) ((val >> (i * 8u)) & 0xFFu);
        if (off <= 0x03u || (off >= 0x08u && off <= 0x0Bu) ||
            off == 0x0Eu || (off >= 0x30u && off <= 0x33u))
            continue;
        if (off == 0x50u) {                             /* CFR: bit 2 W1C CH0 IRQ */
            if (bv & 0x04u) ide_update_irq (0, FALSE);
            ide_cfg[0x50] = (ide_cfg[0x50] & 0x04u) | (bv & ~0x04u);
            continue;
            }
        if (off == 0x57u) {                             /* ARTTIM23: bit 4 W1C CH1 IRQ */
            if (bv & 0x10u) ide_update_irq (1, FALSE);
            ide_cfg[0x57] = (ide_cfg[0x57] & 0x10u) | (bv & ~0x10u);
            continue;
            }
        if (off == 0x71u) {                             /* MRDMODE: bits 2,3 W1C IRQs */
            ide_wr_mrdmode (bv);
            continue;
            }
        ide_cfg[off] = bv;
        }
}
}

static t_bool ide_decode_port (uint32 p, int *ch_out, uint32 *reg_out, t_bool *is_bmdma)
{
uint32 bar0 = ide_bar (0) & 0xFFF8u;
uint32 bar1 = ide_bar (1) & 0xFFFCu;
uint32 bar2 = ide_bar (2) & 0xFFF8u;
uint32 bar3 = ide_bar (3) & 0xFFFCu;
uint32 bar4 = ide_bar (4) & 0xFFF0u;
t_bool io_en = (ide_cfg[0x04] & 1u) != 0;

*is_bmdma = FALSE;
if (io_en && bar4 >= 0x100u && p >= bar4 && p < (bar4 + 16u)) {
    *ch_out = (p >= (bar4 + 8u)) ? 1 : 0;
    *reg_out = (p - bar4) & 7u;
    *is_bmdma = TRUE;
    return TRUE;
    }
if (io_en && (ide_cfg[0x09] & 1u)) {
    if (bar0 >= 0x100u && p >= bar0 && p < (bar0 + 8u)) {
        *ch_out = 0; *reg_out = p - bar0; return TRUE;
        }
    if (bar1 >= 0x100u && p == (bar1 + 2u)) {
        *ch_out = 0; *reg_out = 8u; return TRUE;
        }
    }
else {
    if (p >= 0x1F0u && p <= 0x1F7u) { *ch_out = 0; *reg_out = p - 0x1F0u; return TRUE; }
    if (p == 0x3F6u) { *ch_out = 0; *reg_out = 8u; return TRUE; }
    }
if (io_en && (ide_cfg[0x09] & 4u)) {
    if (bar2 >= 0x100u && p >= bar2 && p < (bar2 + 8u)) {
        *ch_out = 1; *reg_out = p - bar2; return TRUE;
        }
    if (bar3 >= 0x100u && p == (bar3 + 2u)) {
        *ch_out = 1; *reg_out = 8u; return TRUE;
        }
    }
else {
    if (p >= 0x170u && p <= 0x177u) { *ch_out = 1; *reg_out = p - 0x170u; return TRUE; }
    if (p == 0x376u) { *ch_out = 1; *reg_out = 8u; return TRUE; }
    }
return FALSE;
}

uint32 ide_pci_io_rd (uint32 port, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
int c = -1;
uint32 reg = 0;
t_bool is_bm = FALSE;
*hit = FALSE;
if (ide_dev.flags & DEV_DIS)
    return 0xFFFFFFFFu;
if (!ide_decode_port (p, &c, &reg, &is_bm))
    return 0xFFFFFFFFu;
*hit = TRUE;
{
    IDE_CH *ch = &ide_ch[c];
    UNIT *u = &ide_units[c * 2 + ((ch->devsel >> 4) & 1)];
    if (is_bm) {
        if (reg == 0u) return ch->bm_cmd;
        /* CMD646U exposes MRDMODE (0x71) at BAR4+1 and BMIDECSR (0x79) at BAR4+9 */
        if (reg == 1u) return (c == 0) ? ide_cfg[0x71] : ide_cfg[0x79];
        if (reg == 2u) return ch->bm_status | 0x60u;
        if (reg == 3u) return (c == 0) ? ide_cfg[0x73] : ide_cfg[0x7B];
        if (reg >= 4u && reg <= 7u) {
            uint32 sh = (reg - 4u) * 8u;
            return (ch->bm_prdt >> sh);
            }
        return 0;
        }
    if (!(u->flags & UNIT_ATT) && reg == 7u) {
        sim_debug (IDE_DBG_IO, &ide_dev, "ch%d rd unatt status=0x00 (irq_pend=%d drv=%d)\n",
                   c, ch->irq_pend, (ch->devsel >> 4) & 1);
        ide_update_irq (c, FALSE);
        return 0x00u;
        }
    if (!(u->flags & UNIT_ATT) && reg == 8u)
        return 0x00u;
    if (!(u->flags & UNIT_ATT) && reg >= 1u && reg <= 5u &&
        ch->unatt_sig_active[(ch->devsel >> 4) & 1]) {
        sim_debug (IDE_DBG_IO, &ide_dev, "ch%d drv%d rd unatt reg%u=0xFF\n",
                   c, (ch->devsel >> 4) & 1, reg);
        return 0xFFu;
        }
    if (reg == 0u) {
        uint32 v = 0;
        uint32 nb = (lnt >= L_LONG) ? 4u : (lnt == L_WORD) ? 2u : 1u;
        uint32 k;
        for (k = 0; k < nb; k++) {
            uint8 b = (ch->pio_pos < ch->pio_len) ? ch->pio_buf[ch->pio_pos++] : 0u;
            v |= ((uint32) b) << (k * 8u);
            }
        if (ch->pio_pos >= ch->pio_len) {
            if (ch->phase == IDE_PHASE_PIO_IN && ch->secs_left > 1u) {
                ch->secs_left--;
                ch->cur_lba++;
                ide_pio_start_sector (ch, u, FALSE);
                ide_raise_irq (c);
                }
            else if (ch->phase == IDE_PHASE_ATAPI_DATA_IN) {
                ch->seccnt = 0x03u;
                ch->phase = IDE_PHASE_IDLE;
                ch->status = 0x50u;
                ide_raise_irq (c);
                }
            else {
                ch->secs_left = 0;
                ch->phase = IDE_PHASE_IDLE;
                ch->status = 0x50u;
                }
            }
        return v;
        }
    switch (reg) {
        case 1: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d rd err=0x%02X\n", c, ch->error); return ch->error;
        case 2: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d rd cnt=0x%02X\n", c, ch->seccnt); return ch->seccnt;
        case 3: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d rd lba0=0x%02X\n", c, ch->lba0); return ch->lba0;
        case 4: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d rd lba1=0x%02X\n", c, ch->lba1); return ch->lba1;
        case 5: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d rd lba2=0x%02X\n", c, ch->lba2); return ch->lba2;
        case 6: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d rd devsel=0x%02X\n", c, ch->devsel); return ch->devsel;
        case 7:
            sim_debug (IDE_DBG_IO, &ide_dev, "ch%d rd status=0x%02X (irq_pend=%d drv=%d)\n",
                       c, ch->status, ch->irq_pend, (ch->devsel >> 4) & 1);
            ide_update_irq (c, FALSE);
            return ch->status;
        case 8:
            sim_debug (IDE_DBG_IO, &ide_dev, "ch%d rd altstat=0x%02X\n", c, ch->status);
            return ch->status;
        default: return 0;
        }
}
}

static t_uint64 ide_extract_lba (const IDE_CH *ch, t_bool lba48)
{
if (lba48)
    return ((t_uint64) ch->lba0) | (((t_uint64) ch->lba1) << 8) | (((t_uint64) ch->lba2) << 16) |
           (((t_uint64) ch->lba0_hob) << 24) | (((t_uint64) ch->lba1_hob) << 32) | (((t_uint64) ch->lba2_hob) << 40);
return ((t_uint64) ch->lba0) | (((t_uint64) ch->lba1) << 8) | (((t_uint64) ch->lba2) << 16) |
       (((t_uint64) (ch->devsel & 0x0Fu)) << 24);
}

void ide_pci_io_wr (uint32 port, uint32 val, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
int c = -1;
uint32 reg = 0;
t_bool is_bm = FALSE;
*hit = FALSE;
if (ide_dev.flags & DEV_DIS)
    return;
if (!ide_decode_port (p, &c, &reg, &is_bm))
    return;
*hit = TRUE;
{
    IDE_CH *ch = &ide_ch[c];
    UNIT *u = &ide_units[c * 2 + ((ch->devsel >> 4) & 1)];
    uint8 b = (uint8) (val & 0xFFu);
    if (is_bm) {
        if (reg == 0u) {
            uint8 prev = ch->bm_cmd;
            ch->bm_cmd = b & 0x09u;
            if ((b & 0x01u) != 0) {
                ch->bm_status |= 0x01u;
                if (!(prev & 0x01u) && ch->dma_pending)
                    ide_finish_dma (c, ch, u);
                }
            else
                ch->bm_status &= ~0x01u;
            }
        else if (reg == 1u) {
            if (c == 0)
                ide_wr_mrdmode (b);
            else
                ide_cfg[0x79] = b;
            }
        else if (reg == 2u) {
            if (b & 0x04u) ide_update_irq (c, FALSE);
            ch->bm_status = (ch->bm_status & ~(b & 0x06u)) | 0x60u;
            }
        else if (reg == 3u) {
            ide_cfg[(c == 0) ? 0x73u : 0x7Bu] = b;
            }
        else if (reg >= 4u && reg <= 7u) {
            if (lnt == L_LONG && reg == 4u)
                ch->bm_prdt = val;
            else if (lnt == L_WORD && (reg == 4u || reg == 6u)) {
                uint32 sh = (reg - 4u) * 8u;
                ch->bm_prdt = (ch->bm_prdt & ~(0xFFFFu << sh)) | ((val & 0xFFFFu) << sh);
                }
            else {
                uint32 sh = (reg - 4u) * 8u;
                ch->bm_prdt = (ch->bm_prdt & ~(0xFFu << sh)) | (((uint32) b) << sh);
                }
            }
        return;
        }
    if (reg == 0u) {
        uint32 nb = (lnt >= L_LONG) ? 4u : (lnt == L_WORD) ? 2u : 1u;
        uint32 k;
        if (ch->phase == IDE_PHASE_ATAPI_CDB) {
            for (k = 0; k < nb && ch->cdb_pos < 12u; k++)
                ch->cdb[ch->cdb_pos++] = (uint8) ((val >> (k * 8u)) & 0xFFu);
            if (ch->cdb_pos >= 12u)
                ide_exec_atapi_cdb (c, ch, u);
            return;
            }
        for (k = 0; k < nb && ch->pio_pos < ch->pio_len; k++)
            ch->pio_buf[ch->pio_pos++] = (uint8) ((val >> (k * 8u)) & 0xFFu);
        if (ch->pio_pos >= ch->pio_len && ch->phase == IDE_PHASE_PIO_OUT && (u->flags & UNIT_ATT)) {
            if (!(u->flags & UNIT_RO))
                alpha_disk_write_bytes (u, (t_offset) (ch->cur_lba * 512ull), ch->pio_buf, 512u, NULL);
            if (ch->secs_left > 1u) {
                ch->secs_left--;
                ch->cur_lba++;
                ide_pio_start_sector (ch, u, TRUE);
                }
            else {
                ch->secs_left = 0;
                ch->phase = IDE_PHASE_IDLE;
                ch->status = 0x50u;
                }
            ide_raise_irq (c);
            }
        return;
        }
    switch (reg) {
        case 1: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d wr feat=0x%02X\n", c, b); ch->unatt_sig_active[(ch->devsel >> 4) & 1] = FALSE; ch->feature_hob = ch->feature; ch->feature = b; break;
        case 2: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d wr cnt=0x%02X\n", c, b); ch->unatt_sig_active[(ch->devsel >> 4) & 1] = FALSE; ch->seccnt_hob = ch->seccnt; ch->seccnt = b; break;
        case 3: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d wr lba0=0x%02X\n", c, b); ch->unatt_sig_active[(ch->devsel >> 4) & 1] = FALSE; ch->lba0_hob = ch->lba0; ch->lba0 = b; break;
        case 4: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d wr lba1=0x%02X\n", c, b); ch->unatt_sig_active[(ch->devsel >> 4) & 1] = FALSE; ch->lba1_hob = ch->lba1; ch->lba1 = b; break;
        case 5: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d wr lba2=0x%02X\n", c, b); ch->unatt_sig_active[(ch->devsel >> 4) & 1] = FALSE; ch->lba2_hob = ch->lba2; ch->lba2 = b; break;
        case 6: sim_debug (IDE_DBG_IO, &ide_dev, "ch%d wr devsel=0x%02X\n", c, b); ch->devsel = b; break;
        case 7: {
            t_bool is_cd = ide_is_cdrom (u);
            uint32 nsec48 = (((uint32) ch->seccnt_hob) << 8) | ch->seccnt;
            uint32 nsec28 = (ch->seccnt == 0u) ? 256u : ch->seccnt;
            sim_debug (IDE_DBG_CMD, &ide_dev, "ch%d drv%d cmd=0x%02X feat=0x%02X cnt=0x%02X lba=%02X:%02X:%02X devsel=0x%02X att=%d cd=%d\n",
                       c, (ch->devsel >> 4) & 1, b, ch->feature, ch->seccnt, ch->lba2, ch->lba1, ch->lba0, ch->devsel,
                       (u->flags & UNIT_ATT) != 0, is_cd);
            if (nsec48 == 0u) nsec48 = 65536u;
            if (!(u->flags & UNIT_ATT)) {
                ch->status = 0x51u; ch->error = 0x04u;
                ide_raise_irq (c);
                break;
                }
            if (b == 0x90u) {                           /* EXECUTE DEVICE DIAGNOSTIC */
                ide_load_signature (ch, &ide_units[c * 2]);
                ch->unatt_sig_active[0] = !(ide_units[c * 2].flags & UNIT_ATT);
                ch->unatt_sig_active[1] = !(ide_units[c * 2 + 1].flags & UNIT_ATT);
                ide_raise_irq (c);
                break;
                }
            if (b == 0x08u) {                           /* ATAPI DEVICE RESET */
                if (is_cd) {
                    /* ATA/ATAPI DEVICE RESET (0x08) resets an ATAPI device
                       and loads its signature without asserting INTRQ. */
                    ch->phase = IDE_PHASE_IDLE;
                    ch->pio_len = ch->pio_pos = 0;
                    ch->secs_left = 0;
                    ide_load_signature (ch, u);
                    }
                else {
                    ch->status = 0x51u; ch->error = 0x04u;
                    ide_raise_irq (c);
                    }
                break;
                }
            if (b == 0xA1u) {                           /* IDENTIFY PACKET DEVICE */
                if (is_cd) ide_identify (ch, u, TRUE);
                else { ch->status = 0x51u; ch->error = 0x04u; }
                ide_raise_irq (c);
                break;
                }
            if (b == 0xECu) {                           /* IDENTIFY DEVICE */
                if (is_cd) {
                    ide_load_signature (ch, u);
                    ch->status = 0x51u; ch->error = 0x04u;
                    }
                else
                    ide_identify (ch, u, FALSE);
                ide_raise_irq (c);
                break;
                }
            if (b == 0xA0u && is_cd) {                  /* ATAPI PACKET */
                ch->cdb_pos = 0;
                memset (ch->cdb, 0, sizeof (ch->cdb));
                ch->seccnt = 0x01u;                     /* C/D=1, I/O=0 (Await CDB) */
                ch->phase = IDE_PHASE_ATAPI_CDB;
                ch->status = 0x58u;
                /* Word 0=0x85C0 advertises Accelerated DRQ (no INTRQ before CDB). */
                break;
                }
            if (b == 0x20u || b == 0x21u || b == 0xC4u || b == 0x24u || b == 0x29u) {
                t_bool l48 = (b == 0x24u || b == 0x29u);
                ch->is_lba48 = l48;
                ch->cur_lba = ide_extract_lba (ch, l48);
                ch->secs_left = l48 ? nsec48 : nsec28;
                ide_pio_start_sector (ch, u, FALSE);
                ide_raise_irq (c);
                }
            else if (b == 0x30u || b == 0x31u || b == 0xC5u || b == 0x34u || b == 0x39u) {
                t_bool l48 = (b == 0x34u || b == 0x39u);
                ch->is_lba48 = l48;
                ch->cur_lba = ide_extract_lba (ch, l48);
                ch->secs_left = l48 ? nsec48 : nsec28;
                ide_pio_start_sector (ch, u, TRUE);
                }
            else if (b == 0xC8u || b == 0xC9u || b == 0x25u ||
                     b == 0xCAu || b == 0xCBu || b == 0x35u) {
                t_bool l48 = (b == 0x25u || b == 0x35u);
                t_bool is_rd = (b == 0xC8u || b == 0xC9u || b == 0x25u);
                uint32 nsec = l48 ? nsec48 : nsec28;
                ch->dma_lba = ide_extract_lba (ch, l48);
                ch->dma_bytes = nsec * 512u;
                ch->dma_to_host = is_rd;
                ch->dma_is_atapi = FALSE;
                ch->dma_is_nodata = FALSE;
                ch->dma_pending = TRUE;
                ch->status = 0xD0u;
                if (ch->bm_cmd & 0x01u)
                    ide_finish_dma (c, ch, u);
                }
            else {
                ch->error = 0;
                ch->status = 0x50u;
                ide_raise_irq (c);
                }
            break;
            }
        case 8: {
            t_bool prev_srst = (ch->ctrl & 0x04u) != 0;
            sim_debug (IDE_DBG_IO, &ide_dev, "ch%d wr ctrl=0x%02X (prev_srst=%d)\n", c, b, prev_srst);
            ch->ctrl = b;
            if (!prev_srst && (b & 0x04u)) {
                ch->phase = IDE_PHASE_IDLE;
                ch->dma_pending = FALSE;
                ch->status = 0x80u;
                }
            else if (prev_srst && !(b & 0x04u)) {
                ch->devsel &= ~0x10u;
                ide_load_signature (ch, &ide_units[c * 2]);
                ch->unatt_sig_active[0] = !(ide_units[c * 2].flags & UNIT_ATT);
                ch->unatt_sig_active[1] = !(ide_units[c * 2 + 1].flags & UNIT_ATT);
                }
            break;
            }
        }
}
}

/* ======================================================================
   4. ESS1888 / SoundBlaster 16 ISA Audio (0x220..0x22F, IRQ 5)
   ====================================================================== */

static struct {
    uint8 dsp_res[8];
    uint8 res_len;
    uint8 res_pos;
    uint8 mixer[256];
    uint8 mixer_idx;
    } sb_state;

static UNIT sb_unit = { UDATA (NULL, 0, 0) };

static t_stat sb_reset (DEVICE *dptr)
{
(void) dptr;
memset (&sb_state, 0, sizeof (sb_state));
sb_state.mixer[0x82] = 0x00;
return SCPE_OK;
}

static const char *sb_description (DEVICE *dptr)
{
(void) dptr;
return "ESS ES1888 / Sound Blaster 16 (DSP 4.5) audio interface (ISA 0x220-0x22F, AdLib 0x388, IRQ 5)";
}

static MTAB sb_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "ESS ES1888 / SB16 (DSP 4.5)", NULL,
      NULL, NULL, NULL, "Display audio controller model" },
    { MTAB_XTD|MTAB_VDV, 0, "ISA 0x220-0x22F, AdLib 0x388, IRQ 5", NULL,
      NULL, NULL, NULL, "Display audio I/O ports and IRQ" },
    { MTAB_XTD|MTAB_VDV, 0, "S/N=ESS1888-01", NULL,
      NULL, NULL, NULL, "Display audio controller serial number" },
    { 0 }
    };

DEVICE sb_dev = {
    "SB", &sb_unit, NULL, sb_mod,
    1, 16, 8, 1, 16, 8,
    NULL, NULL, &sb_reset,
    NULL, NULL, NULL,
    /* Enabled by default: Miata (PWS 433au) has onboard ESS1888 @ 0x220..0x22F;
       Linux sys_miata es1888_init() unconditionally polls inb(0x22c) & 0x80 and
       soft-locks if disabled I/O space floats at 0xFF. SET SB DISABLE turns off. */
    NULL, DEV_DISABLE, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &sb_description
    };

uint32 sb_io_rd (uint32 port, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
*hit = FALSE;
(void) lnt;
if ((sb_dev.flags & DEV_DIS) || (sb_unit.flags & UNIT_DIS))
    return 0xFFFFFFFFu;
if (p >= 0x388u && p <= 0x38Bu) { *hit = TRUE; return 0x06u; }
if (p < 0x220u || p > 0x22Fu)
    return 0xFFFFFFFFu;
*hit = TRUE;
if (p == 0x225u) return sb_state.mixer[sb_state.mixer_idx];
if (p == 0x22Au) {
    uint8 v = (sb_state.res_pos < sb_state.res_len)? sb_state.dsp_res[sb_state.res_pos++]: 0xAAu;
    return v;
    }
if (p == 0x22Cu) return 0x7Fu;                          /* DSP ready for write */
if (p == 0x22Eu) {
    isa_set_irq_ext (5u, FALSE);
    return (sb_state.res_pos < sb_state.res_len)? 0x80u: 0x00u;
    }
return 0x00u;
}

void sb_io_wr (uint32 port, uint32 val, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
uint8 b = (uint8) (val & 0xFFu);
*hit = FALSE;
(void) lnt;
if ((sb_dev.flags & DEV_DIS) || (sb_unit.flags & UNIT_DIS))
    return;
if (p >= 0x388u && p <= 0x38Bu) { *hit = TRUE; return; }
if (p < 0x220u || p > 0x22Fu)
    return;
*hit = TRUE;
if (p == 0x224u) sb_state.mixer_idx = b;
else if (p == 0x225u) sb_state.mixer[sb_state.mixer_idx] = b;
else if (p == 0x226u && b == 0) {
    sb_state.dsp_res[0] = 0xAAu;
    sb_state.res_len = 1u;
    sb_state.res_pos = 0;
    }
else if (p == 0x22Cu) {
    if (b == 0xE1u) {                                   /* DSP Get Version */
        sb_state.dsp_res[0] = 0x04u;
        sb_state.dsp_res[1] = 0x05u;                    /* SB16 4.5 */
        sb_state.res_len = 2u;
        sb_state.res_pos = 0;
        }
    }
}

/* ======================================================================
   5. i8042 PS/2 Keyboard & Mouse (0x60/0x64, IRQ 1 / IRQ 12)
   ====================================================================== */

static struct {
    uint8 obuf[16];
    uint8 obuf_head;
    uint8 obuf_tail;
    uint8 obuf_aux[16];
    uint8 cmd;
    uint8 ccb;
    t_bool expect_param;
    } kbd8042;

static UNIT kbd_unit = { UDATA (NULL, UNIT_DISABLE, 0) };

static void kbd_push (uint8 b, t_bool aux)
{
uint8 next = (kbd8042.obuf_tail + 1u) & 15u;
if (next != kbd8042.obuf_head) {
    kbd8042.obuf[kbd8042.obuf_tail] = b;
    kbd8042.obuf_aux[kbd8042.obuf_tail] = aux? 1u: 0u;
    kbd8042.obuf_tail = next;
    isa_set_irq_ext (aux? 12u: 1u, TRUE);
    }
}

static t_stat kbd_reset (DEVICE *dptr)
{
(void) dptr;
memset (&kbd8042, 0, sizeof (kbd8042));
kbd8042.ccb = 0x45u;
isa_set_irq_ext (1u, FALSE);
isa_set_irq_ext (12u, FALSE);
return SCPE_OK;
}

static t_bool kbd_is_enabled (void);

static const char *kbd_description (DEVICE *dptr)
{
(void) dptr;
return "Intel 8042 PS/2 keyboard & auxiliary mouse controller (ISA 0x60/0x64, IRQ 1 & IRQ 12)";
}

static MTAB kbd_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "Intel 8042 PS/2 Keyboard & Mouse", NULL,
      NULL, NULL, NULL, "Display keyboard controller model" },
    { MTAB_XTD|MTAB_VDV, 0, "ISA 0x60/0x64, IRQ 1/12", NULL,
      NULL, NULL, NULL, "Display keyboard controller ports and IRQs" },
    { 0 }
    };

DEVICE kbd_dev = {
    "KBD", &kbd_unit, NULL, kbd_mod,
    1, 16, 8, 1, 16, 8,
    NULL, NULL, &kbd_reset,
    NULL, NULL, NULL,
    NULL, DEV_DISABLE | DEV_DIS,                        /* Disabled by default (enabled with VGA or SET KBD ENABLE) */
    0, NULL, NULL, NULL, NULL, NULL, NULL, &kbd_description
    };

uint32 kbd_io_rd (uint32 port, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
*hit = FALSE;
(void) lnt;
if (!kbd_is_enabled () || (p != 0x60u && p != 0x64u))
    return 0xFFFFFFFFu;
*hit = TRUE;
if (p == 0x64u) {
    uint8 st = 0x10u;                                   /* Keyboard unlocked */
    if (kbd8042.obuf_head != kbd8042.obuf_tail) {
        st |= 0x01u;
        if (kbd8042.obuf_aux[kbd8042.obuf_head]) st |= 0x20u;
        }
    return st;
    }
if (kbd8042.obuf_head != kbd8042.obuf_tail) {
    uint8 v = kbd8042.obuf[kbd8042.obuf_head];
    kbd8042.obuf_head = (kbd8042.obuf_head + 1u) & 15u;
    if (kbd8042.obuf_head == kbd8042.obuf_tail) {
        isa_set_irq_ext (1u, FALSE);
        isa_set_irq_ext (12u, FALSE);
        }
    return v;
    }
return 0x00u;
}

void kbd_io_wr (uint32 port, uint32 val, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
uint8 b = (uint8) (val & 0xFFu);
*hit = FALSE;
(void) lnt;
if (!kbd_is_enabled () || (p != 0x60u && p != 0x64u))
    return;
*hit = TRUE;
if (p == 0x64u) {
    kbd8042.cmd = b;
    kbd8042.expect_param = FALSE;
    switch (b) {
        case 0x20u: kbd_push (kbd8042.ccb, FALSE); break;
        case 0x60u: kbd8042.expect_param = TRUE; break;
        case 0xAAu: kbd_push (0x55u, FALSE); break;      /* Self-test OK */
        case 0xABu: kbd_push (0x00u, FALSE); break;      /* Kbd test OK */
        case 0xA9u: kbd_push (0x00u, FALSE); break;      /* Aux test OK */
        case 0xD4u: kbd8042.expect_param = TRUE; break;  /* Write aux */
        default: break;
        }
    return;
    }
if (kbd8042.expect_param) {
    kbd8042.expect_param = FALSE;
    if (kbd8042.cmd == 0x60u)
        kbd8042.ccb = b;
    else if (kbd8042.cmd == 0xD4u) {
        kbd_push (0xFAu, TRUE);                         /* ACK */
        if (b == 0xFFu) { kbd_push (0xAAu, TRUE); kbd_push (0x00u, TRUE); }
        else if (b == 0xF2u) kbd_push (0x00u, TRUE);
        }
    return;
    }
if (b == 0xFFu) { kbd_push (0xFAu, FALSE); kbd_push (0xAAu, FALSE); }
else if (b == 0xF2u) { kbd_push (0xFAu, FALSE); kbd_push (0xABu, FALSE); kbd_push (0x83u, FALSE); }
else kbd_push (0xFAu, FALSE);
}

/* ======================================================================
   6. PCI VGA Framebuffer (S3 Trio64V+ 5333:8811, Bus 1, Slot 12)
   ====================================================================== */

static uint8 vga_cfg[256] = {
    0x33, 0x53, 0x11, 0x88, 0x03, 0x00, 0x00, 0x02,     /* S3 Trio64V+ */
    0x00, 0x00, 0x00, 0x03, 0x08, 0x20, 0x00, 0x00,     /* Display VGA */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,     /* BAR0 (4MB LFB) */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x33, 0x53, 0x11, 0x88,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00
    };

#define VGA_FB_SIZE (4u * 1024u * 1024u)
static uint8 vga_fb[VGA_FB_SIZE];
static uint8 vga_regs[64];

static UNIT vga_unit = { UDATA (NULL, 0, 0) };

static t_stat vga_reset (DEVICE *dptr)
{
(void) dptr;
memset (vga_regs, 0, sizeof (vga_regs));
return SCPE_OK;
}

static const char *vga_description (DEVICE *dptr)
{
(void) dptr;
return "S3 Trio64V+ (86C765) PCI SVGA controller with 4MB framebuffer (5333:8811, PCI1 slot 12)";
}

static MTAB vga_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "S3 Trio64V+ PCI VGA (5333:8811)", NULL,
      NULL, NULL, NULL, "Display VGA adapter model" },
    { MTAB_XTD|MTAB_VDV, 0, "4MB LFB, PCI1 slot 12", NULL,
      NULL, NULL, NULL, "Display VGA memory and PCI slot" },
    { MTAB_XTD|MTAB_VDV, 0, "S/N=S3T64V-8811", NULL,
      NULL, NULL, NULL, "Display VGA adapter serial number" },
    { 0 }
    };

DEVICE vga_dev = {
    "VGA", &vga_unit, NULL, vga_mod,
    1, 16, 8, 1, 16, 8,
    NULL, NULL, &vga_reset,
    NULL, NULL, NULL,
    NULL, DEV_DISABLE | DEV_DIS,                        /* Disabled by default; SET VGA ENABLE */
    0, NULL, NULL, NULL, NULL, NULL, NULL, &vga_description
    };

t_bool alpha_vga_enabled (void)
{
return !(vga_dev.flags & DEV_DIS) && !(vga_unit.flags & UNIT_DIS);
}

static t_bool kbd_is_enabled (void)
{
if (kbd_unit.flags & UNIT_DIS)
    return FALSE;
return !(kbd_dev.flags & DEV_DIS) || alpha_vga_enabled ();
}

uint32 vga_pci_cfg_rd (uint32 bus, uint32 slot, uint32 func, uint32 reg, uint32 lnt, t_bool *hit)
{
*hit = FALSE;
if (!alpha_vga_enabled () ||
    bus != 1 || slot != 12 || func != 0)
    return 0xFFFFFFFFu;
*hit = TRUE;
{
    uint32 r = reg & 0xFFu;
    uint32 v = vga_cfg[r];
    if (lnt >= L_WORD) v |= ((uint32) vga_cfg[(r + 1u) & 0xFFu]) << 8;
    if (lnt >= L_LONG) {
        v |= ((uint32) vga_cfg[(r + 2u) & 0xFFu]) << 16;
        v |= ((uint32) vga_cfg[(r + 3u) & 0xFFu]) << 24;
        }
    return v;
}
}

void vga_pci_cfg_wr (uint32 bus, uint32 slot, uint32 func, uint32 reg, uint32 val, uint32 lnt, t_bool *hit)
{
*hit = FALSE;
if (!alpha_vga_enabled () ||
    bus != 1 || slot != 12 || func != 0)
    return;
*hit = TRUE;
{
    uint32 r = reg & 0xFFu;
    if (r == 0x10u && lnt == L_LONG) {
        uint32 b = (val == 0xFFFFFFFFu)? 0xFFC00000u: (val & ~0x3FFFFFu);
        vga_cfg[0x10] = (uint8) (b & 0xFFu);
        vga_cfg[0x11] = (uint8) ((b >> 8) & 0xFFu);
        vga_cfg[0x12] = (uint8) ((b >> 16) & 0xFFu);
        vga_cfg[0x13] = (uint8) ((b >> 24) & 0xFFu);
        return;
        }
    alpha_pci_cfg_wr_bytes (vga_cfg, r, val, lnt, 0x30u, 0x33u);
}
}

uint32 vga_pci_io_rd (uint32 port, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
*hit = FALSE;
(void) lnt;
if (!alpha_vga_enabled ())
    return 0xFFFFFFFFu;
if (p < 0x3B0u || p > 0x3DFu)
    return 0xFFFFFFFFu;
*hit = TRUE;
if (p == 0x3DAu) return 0x09u;
return vga_regs[p - 0x3B0u];
}

void vga_pci_io_wr (uint32 port, uint32 val, uint32 lnt, t_bool *hit)
{
uint32 p = port & 0xFFFFu;
*hit = FALSE;
(void) lnt;
if (!alpha_vga_enabled ())
    return;
if (p < 0x3B0u || p > 0x3DFu)
    return;
*hit = TRUE;
vga_regs[p - 0x3B0u] = (uint8) (val & 0xFFu);
}

uint32 vga_pci_mem_rd (uint32 addr, uint32 lnt, t_bool *hit)
{
uint32 bar0 = ((uint32) vga_cfg[0x10]) | ((uint32) vga_cfg[0x11] << 8) |
              ((uint32) vga_cfg[0x12] << 16) | ((uint32) vga_cfg[0x13] << 24);
uint32 off = 0;
*hit = FALSE;
if (!alpha_vga_enabled ())
    return 0xFFFFFFFFu;
if ((vga_cfg[0x04] & 2u) && bar0 != 0 && addr >= bar0 && addr < (bar0 + VGA_FB_SIZE))
    off = addr - bar0;
else if (addr >= 0xA0000u && addr < 0xC0000u)
    off = addr - 0xA0000u;
else
    return 0xFFFFFFFFu;
*hit = TRUE;
{
    uint32 v = vga_fb[off];
    if (lnt >= L_WORD && (off + 1u) < VGA_FB_SIZE) v |= ((uint32) vga_fb[off + 1u]) << 8;
    if (lnt >= L_LONG && (off + 3u) < VGA_FB_SIZE) {
        v |= ((uint32) vga_fb[off + 2u]) << 16;
        v |= ((uint32) vga_fb[off + 3u]) << 24;
        }
    return v;
}
}

void vga_pci_mem_wr (uint32 addr, uint32 val, uint32 lnt, t_bool *hit)
{
uint32 bar0 = ((uint32) vga_cfg[0x10]) | ((uint32) vga_cfg[0x11] << 8) |
              ((uint32) vga_cfg[0x12] << 16) | ((uint32) vga_cfg[0x13] << 24);
uint32 off = 0;
*hit = FALSE;
if (!alpha_vga_enabled ())
    return;
if ((vga_cfg[0x04] & 2u) && bar0 != 0 && addr >= bar0 && addr < (bar0 + VGA_FB_SIZE))
    off = addr - bar0;
else if (addr >= 0xA0000u && addr < 0xC0000u)
    off = addr - 0xA0000u;
else
    return;
*hit = TRUE;
vga_fb[off] = (uint8) (val & 0xFFu);
if (lnt >= L_WORD && (off + 1u) < VGA_FB_SIZE) vga_fb[off + 1u] = (uint8) ((val >> 8) & 0xFFu);
if (lnt >= L_LONG && (off + 3u) < VGA_FB_SIZE) {
    vga_fb[off + 2u] = (uint8) ((val >> 16) & 0xFFu);
    vga_fb[off + 3u] = (uint8) ((val >> 24) & 0xFFu);
    }
}
