/* alpha_storage.c: DEC StorageWorks HSZ40/HSZ50 & Mylex KZPAC-CB (DAC960PD/PU)
   for Digital Personal WorkStation Miata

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
#include "sim_disk.h"

/* DMA & IRQ bridge functions exported from alpha_io.c */
extern t_bool cia_dma_rd (uint32 pci_addr, uint8 *buf, uint32 len);
extern t_bool cia_dma_wr (uint32 pci_addr, const uint8 *buf, uint32 len);
extern void pyxis_set_pci_irq (uint8 cfg3c, uint32 default_bit, uint32 *asserted_bit, t_bool active);
extern void alpha_pci_cfg_wr_bytes (uint8 *cfg, uint32 reg, uint32 val, uint32 lnt,
                                    uint32 ro_lo, uint32 ro_hi);

/* ======================================================================
   1. KZPAC-CB: Mylex DAC960PD / DAC960PU 3-Channel SCSI RAID Controller
      PCI Bus 1, Slot 9, Function 0 (Vendor 0x1069, Device 0x0001 / 0x0002)
   ====================================================================== */

#define KZ_MAX_LDEVS            8u
#define KZ_NUM_CHANNELS         3u
#define KZ_SECTOR_SIZE          512u
#define KZ_XFER_BUF_MAX         (256u * 1024u)

#define KZ_MODEL_PD             0u                      /* DAC960PD (1069:0001) */
#define KZ_MODEL_PU             1u                      /* DAC960PU (1069:0002) */

/* Mylex DAC960P MMIO/I/O Register Map */
#define KZ_REG_CMD_BASE         0x00u                   /* 13-byte command mailbox */
#define KZ_REG_STAT_ID          0x0Du                   /* Status command ID */
#define KZ_REG_STAT_LO          0x0Eu                   /* Status byte 0 */
#define KZ_REG_STAT_HI          0x0Fu                   /* Status byte 1 */
#define KZ_REG_IDB              0x40u                   /* Inbound Doorbell */
#define KZ_REG_ODB              0x41u                   /* Outbound Doorbell */
#define KZ_REG_IENB             0x43u                   /* Interrupt Enable */

#define KZ_DBG_CFG              0x01u
#define KZ_DBG_REG              0x02u
#define KZ_DBG_CMD              0x04u

static DEBTAB kz_debug[] = {
    { "CFG", KZ_DBG_CFG, "PCI config reads/writes" },
    { "REG", KZ_DBG_REG, "Register reads/writes" },
    { "CMD", KZ_DBG_CMD, "Mailbox commands" },
    { NULL, 0, NULL }
    };

extern DEVICE kz_dev;

static uint32 kz_model = KZ_MODEL_PD;
static uint8  kz_cfg[256];
static uint8  kz_mbox[16];
static uint8  kz_idb = 0;
static uint8  kz_odb = 0;
static uint8  kz_ienb = 0;
static uint32 kz_asserted_irq = 64u;
static uint32 kz_cmd_count = 0;

static UNIT kz_units[KZ_MAX_LDEVS] = {
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) }
    };

static void kz_init_pci_cfg (void)
{
uint16 dev_id = (kz_model == KZ_MODEL_PU)? 0x0002u: 0x0001u;
memset (kz_cfg, 0, sizeof (kz_cfg));
kz_cfg[0x00] = 0x69u; kz_cfg[0x01] = 0x10u;             /* Mylex */
kz_cfg[0x02] = (uint8) (dev_id & 0xFFu);
kz_cfg[0x03] = (uint8) ((dev_id >> 8) & 0xFFu);
kz_cfg[0x04] = 0x07u; kz_cfg[0x05] = 0x00u;             /* IO + MEM + BusMaster */
kz_cfg[0x06] = 0x00u; kz_cfg[0x07] = 0x02u;
kz_cfg[0x08] = 0x02u;                                   /* Revision */
kz_cfg[0x09] = 0x00u; kz_cfg[0x0A] = 0x04u; kz_cfg[0x0B] = 0x01u; /* Class 010400 RAID */
kz_cfg[0x0C] = 0x08u; kz_cfg[0x0D] = 0x20u;
/* OS QUIRK (Linux myrb / NetBSD mlx): real DAC960PD/KZPAC-CB uses BAR0=I/O and BAR1=MMIO; both drivers fail probe if BAR0 is Memory. */
kz_cfg[0x10] = 0x01u;                                   /* BAR0 I/O indicator */
kz_cfg[0x14] = 0x00u;                                   /* BAR1 MMIO indicator */
kz_cfg[0x2C] = 0x11u; kz_cfg[0x2D] = 0x10u;             /* DEC KZPAC subsystem vendor */
kz_cfg[0x2E] = 0x15u; kz_cfg[0x2F] = 0x00u;             /* KZPAC-CB */
kz_cfg[0x3D] = 0x01u;                                   /* INTA# */
}

t_bool kz_is_enabled (void)
{
extern DEVICE kz_dev;
return !(kz_dev.flags & DEV_DIS);
}

static void kz_eval_irq (void)
{
t_bool active = kz_is_enabled () && ((kz_ienb & 0x01u) != 0) && ((kz_odb & 0x01u) != 0);
pyxis_set_pci_irq (kz_cfg[0x3C], 21u, &kz_asserted_irq, active);
}

static uint32 kz_read_bar (uint32 off)
{
return ((uint32) kz_cfg[off]) | ((uint32) kz_cfg[off + 1u] << 8) |
       ((uint32) kz_cfg[off + 2u] << 16) | ((uint32) kz_cfg[off + 3u] << 24);
}

static void kz_write_bar (uint32 off, uint32 val)
{
kz_cfg[off + 0u] = (uint8) (val & 0xFFu);
kz_cfg[off + 1u] = (uint8) ((val >> 8) & 0xFFu);
kz_cfg[off + 2u] = (uint8) ((val >> 16) & 0xFFu);
kz_cfg[off + 3u] = (uint8) ((val >> 24) & 0xFFu);
}

static uint32 kz_ldev_sectors (uint32 ld)
{
UNIT *u;
if (ld >= KZ_MAX_LDEVS)
    return 0;
u = &kz_units[ld];
if ((u->flags & UNIT_DIS) || !(u->flags & UNIT_ATT) || u->fileref == NULL)
    return 0;
return (uint32) ((u->capac > 0xFFFFFFFFULL)? 0xFFFFFFFFu: (uint32) u->capac);
}

static uint16 kz_do_rw (uint32 ld, uint32 lba, uint32 nsec, uint32 dma_pa,
                        uint32 sg_cnt, t_bool is_write)
{
static uint8 xbuf[KZ_XFER_BUF_MAX];
UNIT *u;
t_seccnt done_s = 0;
t_stat st;
uint32 total_bytes;

if (ld >= KZ_MAX_LDEVS)
    return 0x0002u;
u = &kz_units[ld];
if ((u->flags & UNIT_DIS) || !(u->flags & UNIT_ATT) || u->fileref == NULL)
    return 0x0002u;                                     /* Offline / nonexistent */
if (is_write && (u->flags & UNIT_RO))
    return 0x0104u;                                     /* Write protected */
if (nsec == 0)
    return 0x0000u;
if ((t_uint64) lba + nsec > u->capac)
    return 0x0104u;                                     /* Out of bounds */
total_bytes = nsec * KZ_SECTOR_SIZE;
if (total_bytes > sizeof (xbuf))
    return 0x0104u;

if (is_write) {
    if (sg_cnt > 0) {
        uint32 s, pos = 0;
        for (s = 0; s < sg_cnt && pos < total_bytes; s++) {
            uint8 sge[8];
            uint32 sa, sl, ch;
            if (!cia_dma_rd (dma_pa + (s * 8u), sge, 8u)) return 0x0104u;
            sa = ((uint32) sge[0]) | ((uint32) sge[1] << 8) |
                 ((uint32) sge[2] << 16) | ((uint32) sge[3] << 24);
            sl = ((uint32) sge[4]) | ((uint32) sge[5] << 8) |
                 ((uint32) sge[6] << 16) | ((uint32) sge[7] << 24);
            ch = ((total_bytes - pos) < sl)? (total_bytes - pos): sl;
            if (ch > 0 && !cia_dma_rd (sa, xbuf + pos, ch)) return 0x0104u;
            pos += ch;
            }
        }
    else if (!cia_dma_rd (dma_pa, xbuf, total_bytes)) {
        return 0x0104u;
        }
    st = sim_disk_wrsect (u, (t_lba) lba, xbuf, &done_s, (t_seccnt) nsec);
    return (st == SCPE_OK && done_s == (t_seccnt) nsec)? 0x0000u: 0x0104u;
    }

st = sim_disk_rdsect (u, (t_lba) lba, xbuf, &done_s, (t_seccnt) nsec);
if (st != SCPE_OK || done_s != (t_seccnt) nsec)
    return 0x0104u;
if (sg_cnt > 0) {
    uint32 s, pos = 0;
    for (s = 0; s < sg_cnt && pos < total_bytes; s++) {
        uint8 sge[8];
        uint32 sa, sl, ch;
        if (!cia_dma_rd (dma_pa + (s * 8u), sge, 8u)) return 0x0104u;
        sa = ((uint32) sge[0]) | ((uint32) sge[1] << 8) |
             ((uint32) sge[2] << 16) | ((uint32) sge[3] << 24);
        sl = ((uint32) sge[4]) | ((uint32) sge[5] << 8) |
             ((uint32) sge[6] << 16) | ((uint32) sge[7] << 24);
        ch = ((total_bytes - pos) < sl)? (total_bytes - pos): sl;
        if (ch > 0 && !cia_dma_wr (sa, xbuf + pos, ch)) return 0x0104u;
        pos += ch;
        }
    }
else if (!cia_dma_wr (dma_pa, xbuf, total_bytes)) {
    return 0x0104u;
    }
return 0x0000u;
}

static void kz_exec_cmd (void)
{
uint8 op = kz_mbox[0];
uint8 cmd_id = kz_mbox[1];
uint32 dma_pa = ((uint32) kz_mbox[8]) | (((uint32) kz_mbox[9]) << 8) |
                (((uint32) kz_mbox[10]) << 16) | (((uint32) kz_mbox[11]) << 24);
uint16 stat = 0x0000u;
uint8 buf[256];

kz_cmd_count++;
memset (buf, 0, sizeof (buf));
sim_debug (KZ_DBG_CMD, &kz_dev, "cmd op=0x%02X id=0x%02X ld=%u nsec=%u dma=0x%08X\n",
           op, cmd_id, kz_mbox[7] & 0x1Fu, kz_mbox[2], dma_pa);

switch (op) {
    case 0x01u:                                         /* FLUSH */
    case 0x31u:                                         /* START_CHANNEL / CONFIG NOP */
        stat = 0x0000u;
        break;
    case 0x02u:                                         /* READ (single) */
    case 0x33u:                                         /* READ_OLD */
    case 0x82u:                                         /* READ_SG */
    case 0x03u:                                         /* WRITE (single) */
    case 0x34u:                                         /* WRITE_OLD */
    case 0x83u: {                                       /* WRITE_SG */
        t_bool is_wr = (op == 0x03u || op == 0x34u || op == 0x83u);
        uint32 sg_cnt = (op == 0x82u || op == 0x83u)? kz_mbox[12]: 0u;
        uint32 nsec = kz_mbox[2];
        uint32 lba = ((uint32) kz_mbox[4]) | (((uint32) kz_mbox[5]) << 8) |
                     (((uint32) kz_mbox[6]) << 16) | (((uint32) (kz_mbox[3] & 0xC0u)) << 18);
        uint32 ld = (uint32) (kz_mbox[7] & 0x1Fu);
        if (nsec == 0) nsec = 256u;
        stat = kz_do_rw (ld, lba, nsec, dma_pa, sg_cnt, is_wr);
        break;
        }
    case 0x04u:                                         /* DCDB pass-through */
        stat = 0x000Eu;                                 /* Selection timeout on unused targets */
        break;
    /* OS QUIRK (Linux myrb / NetBSD mlx): v3+ drivers issue Type 5 32-bit LBA R/W (0x36/0xB6/0x37/0xB7), ENQUIRY2 (0x1C), GET_DEVICE_STATE (0x50), and READ_CONFIG2 (0x3D). */
    case 0x36u:                                         /* READ (Type 5, 32-bit LBA) */
    case 0xB6u:                                         /* READ_SG (Type 5, 32-bit LBA) */
    case 0x37u:                                         /* WRITE (Type 5, 32-bit LBA) */
    case 0xB7u: {                                       /* WRITE_SG (Type 5, 32-bit LBA) */
        t_bool is_wr = (op == 0x37u || op == 0xB7u);
        uint32 sg_cnt = (op == 0xB6u || op == 0xB7u)? kz_mbox[12]: 0u;
        uint16 w23 = ((uint16) kz_mbox[2]) | (((uint16) kz_mbox[3]) << 8);
        uint32 nsec = (uint32) (w23 & 0x07FFu);
        uint32 ld = (uint32) ((w23 >> 11) & 0x1Fu);
        uint32 lba = ((uint32) kz_mbox[4]) | (((uint32) kz_mbox[5]) << 8) |
                     (((uint32) kz_mbox[6]) << 16) | (((uint32) kz_mbox[7]) << 24);
        if (nsec == 0) nsec = 0x0800u;
        stat = kz_do_rw (ld, lba, nsec, dma_pa, sg_cnt, is_wr);
        break;
        }
    case 0x1Cu: {                                       /* MYRB_CMD_ENQUIRY2 */
        uint32 dram_sz = 8u * 1024u * 1024u;
        buf[0] = (kz_model == KZ_MODEL_PU)? 0x02u: 0x01u; /* hw_id */
        buf[4] = (kz_model == KZ_MODEL_PU)? 4u: 3u;     /* fw_id major */
        buf[5] = (kz_model == KZ_MODEL_PU)? 6u: 51u;    /* fw_id minor */
        buf[6] = 0u; buf[7] = 'A';
        buf[24] = (uint8) (dram_sz & 0xFFu);
        buf[25] = (uint8) ((dram_sz >> 8) & 0xFFu);
        buf[26] = (uint8) ((dram_sz >> 16) & 0xFFu);
        buf[27] = (uint8) ((dram_sz >> 24) & 0xFFu);
        buf[56] = KZ_NUM_CHANNELS;
        buf[57] = 16u;                                  /* max_targets */
        buf[58] = 64u;                                  /* max_tags */
        buf[59] = KZ_MAX_LDEVS;
        buf[60] = 8u;                                   /* max_arms */
        buf[61] = 4u;                                   /* max_spans */
        buf[62] = 33u; buf[63] = 0u;                    /* max_sge */
        buf[64] = 64u; buf[65] = 0u;                    /* max_drv_cmds */
        buf[66] = 64u; buf[67] = 0u;                    /* max_io_desc */
        buf[68] = 0x00u; buf[69] = 0x01u;               /* max_sectors = 256 (128KB) */
        buf[116] = 0x00u; buf[117] = 0x02u;             /* block_size = 512 */
        cia_dma_wr (dma_pa, buf, 128u);
        stat = 0x0000u;
        break;
        }
    case 0x05u:                                         /* ENQUIRY */
    case 0x53u: {                                       /* ENQUIRY2 */
        uint32 i, nld = 0;
        for (i = 0; i < KZ_MAX_LDEVS; i++) {
            uint32 secs = kz_ldev_sectors (i);
            if (secs > 0) nld = i + 1u;
            buf[4 + i * 4u + 0u] = (uint8) (secs & 0xFFu);
            buf[4 + i * 4u + 1u] = (uint8) ((secs >> 8) & 0xFFu);
            buf[4 + i * 4u + 2u] = (uint8) ((secs >> 16) & 0xFFu);
            buf[4 + i * 4u + 3u] = (uint8) ((secs >> 24) & 0xFFu);
            }
        buf[0] = (uint8) nld;
        buf[36] = 250u;                                 /* Flash age */
        buf[40] = (kz_model == KZ_MODEL_PU)? 6u: 51u;   /* Firmware minor */
        buf[41] = (kz_model == KZ_MODEL_PU)? 4u: 3u;    /* Firmware major */
        buf[46] = 64u;                                  /* max_commands */
        cia_dma_wr (dma_pa, buf, (op == 0x53u)? 132u: 100u);
        stat = 0x0000u;
        break;
        }
    case 0x07u: {                                       /* READ_CONFIG */
        uint32 i, nld = 0;
        for (i = 0; i < KZ_MAX_LDEVS; i++) {
            if (kz_ldev_sectors (i) > 0) nld = i + 1u;
            }
        buf[0] = (uint8) nld;
        cia_dma_wr (dma_pa, buf, 256u);
        stat = 0x0000u;
        break;
        }
    case 0x19u: {                                       /* GET_LOGICAL_DRIVE_INFO */
        uint32 i;
        for (i = 0; i < KZ_MAX_LDEVS; i++) {
            uint32 secs = kz_ldev_sectors (i);
            buf[i * 8u + 0u] = (uint8) (secs & 0xFFu);
            buf[i * 8u + 1u] = (uint8) ((secs >> 8) & 0xFFu);
            buf[i * 8u + 2u] = (uint8) ((secs >> 16) & 0xFFu);
            buf[i * 8u + 3u] = (uint8) ((secs >> 24) & 0xFFu);
            buf[i * 8u + 4u] = (secs > 0)? 0x03u: 0xFFu; /* ONLINE / OFFLINE */
            buf[i * 8u + 5u] = 0x00u;                   /* RAID-0 */
            }
        cia_dma_wr (dma_pa, buf, 64u);
        stat = 0x0000u;
        break;
        }
    case 0x22u:                                         /* GET_REBUILD_PROGRESS */
        stat = 0x0105u;                                 /* No rebuild active */
        break;
    case 0x14u:                                         /* GET_DEVICE_STATE */
    case 0x50u:                                         /* GET_DEVICE_STATE (new) */
        buf[0] = 0x00u;                                 /* Absent physical target unless array */
        cia_dma_wr (dma_pa, buf, 12u);
        stat = 0x0000u;
        break;
    case 0x3Cu:                                         /* CONFIG2 */
    case 0x3Du:                                         /* READ_CONFIG2 */
        buf[0] = 0x01u;
        buf[1] = KZ_NUM_CHANNELS;
        cia_dma_wr (dma_pa, buf, 64u);
        stat = 0x0000u;
        break;
    default:
        stat = 0x0104u;                                 /* Invalid command */
        break;
    }

kz_mbox[KZ_REG_STAT_ID] = cmd_id;
kz_mbox[KZ_REG_STAT_LO] = (uint8) (stat & 0xFFu);
kz_mbox[KZ_REG_STAT_HI] = (uint8) ((stat >> 8) & 0xFFu);
kz_odb |= 0x01u;
kz_eval_irq ();
}

static t_stat kz_attach (UNIT *uptr, CONST char *cptr)
{
t_stat r = sim_disk_attach (uptr, cptr, KZ_SECTOR_SIZE, 1u, FALSE, 0, NULL, 0, 0);
if (r == SCPE_OK)
    uptr->flags &= ~UNIT_DIS;
return r;
}

static t_stat kz_detach (UNIT *uptr)
{
return sim_disk_detach (uptr);
}

static t_stat kz_reset (DEVICE *dptr)
{
(void) dptr;
kz_init_pci_cfg ();
memset (kz_mbox, 0, sizeof (kz_mbox));
kz_idb = 0;
kz_odb = 0;
kz_ienb = 0;
kz_cmd_count = 0;
pyxis_set_pci_irq (kz_cfg[0x3C], 21u, &kz_asserted_irq, FALSE);
return SCPE_OK;
}

static t_stat kz_set_model (UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
(void) uptr; (void) cptr; (void) desc;
kz_model = (uint32) val;
kz_init_pci_cfg ();
return SCPE_OK;
}

static t_stat kz_show_model (FILE *st, UNIT *uptr, int32 val, CONST void *desc)
{
(void) uptr; (void) val; (void) desc;
fprintf (st, "%s", (kz_model == KZ_MODEL_PU)?
         "KZPAC / Mylex DAC960PU 3-ch Ultra SCSI RAID (1069:0002)":
         "KZPAC-CB / Mylex DAC960PD 3-ch SCSI RAID (1069:0001)");
return SCPE_OK;
}

static const char *kz_description (DEVICE *dptr)
{
(void) dptr;
return "DEC KZPAC-CB (Mylex DAC960PD/PU) 3-channel PCI SCSI RAID controller (PCI1 slot 9)";
}

static MTAB kz_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "MODEL", NULL,
      NULL, &kz_show_model, NULL, "Display KZPAC / DAC960 model" },
    { MTAB_XTD|MTAB_VDV, KZ_MODEL_PD, NULL, "PD",
      &kz_set_model, NULL, NULL, "Select DAC960PD / KZPAC-CB (1069:0001)" },
    { MTAB_XTD|MTAB_VDV, KZ_MODEL_PU, NULL, "PU",
      &kz_set_model, NULL, NULL, "Select DAC960PU (1069:0002)" },
    { MTAB_XTD|MTAB_VDV, 0, "3 channels, up to 8 logical drives", NULL,
      NULL, NULL, NULL, "Display channel and logical drive limits" },
    { 0 }
    };

static REG kz_reg[] = {
    { DRDATA (MODEL, kz_model, 2) },
    { HRDATA (IDB, kz_idb, 8) },
    { HRDATA (ODB, kz_odb, 8) },
    { HRDATA (IENB, kz_ienb, 8) },
    { DRDATA (CMDS, kz_cmd_count, 32), REG_RO },
    { BRDATA (MBOX, kz_mbox, 16, 8, 16) },
    { NULL }
    };

DEVICE kz_dev = {
    "KZ", kz_units, kz_reg, kz_mod,
    KZ_MAX_LDEVS, 10, 31, 1, 8, 8,
    NULL, NULL, &kz_reset,
    NULL, &kz_attach, &kz_detach,
    NULL, DEV_DISABLE | DEV_DIS | DEV_DISK | DEV_SECTORS | DEV_DEBUG,
    0, kz_debug, NULL, NULL, NULL, &sim_disk_attach_help, NULL, &kz_description
    };

uint32 kz_pci_cfg_rd (uint32 bus, uint32 slot, uint32 func, uint32 reg, uint32 lnt, t_bool *hit)
{
*hit = FALSE;
#ifdef ALPHA_CLIPPER
if (!kz_is_enabled () || bus != 0 || slot != 5 || func != 0)
#else
if (!kz_is_enabled () || bus != 1 || slot != 9 || func != 0)
#endif
    return 0xFFFFFFFFu;
*hit = TRUE;
{
    uint32 r = reg & 0xFFu;
    uint32 v = kz_cfg[r];
    if (lnt >= L_WORD) v |= ((uint32) kz_cfg[(r + 1u) & 0xFFu]) << 8;
    if (lnt >= L_LONG) {
        v |= ((uint32) kz_cfg[(r + 2u) & 0xFFu]) << 16;
        v |= ((uint32) kz_cfg[(r + 3u) & 0xFFu]) << 24;
        }
    return v;
}
}

void kz_pci_cfg_wr (uint32 bus, uint32 slot, uint32 func, uint32 reg, uint32 val, uint32 lnt, t_bool *hit)
{
*hit = FALSE;
#ifdef ALPHA_CLIPPER
if (!kz_is_enabled () || bus != 0 || slot != 5 || func != 0)
#else
if (!kz_is_enabled () || bus != 1 || slot != 9 || func != 0)
#endif
    return;
*hit = TRUE;
{
    uint32 r = reg & 0xFFu;
    if (r == 0x10u && lnt == L_LONG) {
        uint32 b = (val == 0xFFFFFFFFu || val == 0xFFFFFFFEu)? 0xFFFFFF81u: ((val & ~0x7Fu) | 1u);
        kz_write_bar (0x10u, b);
        return;
        }
    if (r == 0x14u && lnt == L_LONG) {
        uint32 b = (val == 0xFFFFFFFFu)? 0xFFFFF000u: (val & ~0xFFFu);
        kz_write_bar (0x14u, b);
        return;
        }
    alpha_pci_cfg_wr_bytes (kz_cfg, r, val, lnt, 0x30u, 0x33u);
    if (r == 0x3Cu) kz_eval_irq ();
}
}

static uint32 kz_reg_rd (uint32 off, uint32 lnt)
{
uint32 r = off & 0x7Fu;
uint32 v = 0;
uint32 n = (lnt == L_LONG)? 4u: ((lnt == L_WORD)? 2u: 1u);
uint32 i;
for (i = 0; i < n; i++) {
    uint32 ro = (r + i) & 0x7Fu;
    uint8 b = 0;
    if (ro < 16u) b = kz_mbox[ro];
    else if (ro == KZ_REG_IDB) b = kz_idb;
    else if (ro == KZ_REG_ODB) b = kz_odb;
    else if (ro == KZ_REG_IENB) b = kz_ienb;
    v |= ((uint32) b) << (i * 8u);
    }
return v;
}

static void kz_reg_wr (uint32 off, uint32 val, uint32 lnt)
{
uint32 r = off & 0x7Fu;
uint32 n = (lnt == L_LONG)? 4u: ((lnt == L_WORD)? 2u: 1u);
uint32 i;
for (i = 0; i < n; i++) {
    uint32 ro = (r + i) & 0x7Fu;
    uint8 b = (uint8) ((val >> (i * 8u)) & 0xFFu);
    if (ro < 13u) kz_mbox[ro] = b;
    else if (ro == KZ_REG_IDB) {
        sim_debug (KZ_DBG_REG, &kz_dev, "wr IDB=0x%02X\n", b);
        if (b & 0x08u) {
            memset (kz_mbox, 0, sizeof (kz_mbox));
            kz_odb = 0;
            kz_eval_irq ();
            }
        else {
            if (b & 0x02u) {
                kz_odb &= ~0x01u;
                kz_eval_irq ();
                }
            if (b & 0x01u) {
                kz_exec_cmd ();
                }
            }
        kz_idb = 0;
        }
    else if (ro == KZ_REG_ODB) {
        kz_odb &= ~b;
        kz_eval_irq ();
        }
    else if (ro == KZ_REG_IENB) {
        kz_ienb = b;
        kz_eval_irq ();
        }
    }
}

uint32 kz_pci_io_rd (uint32 port, uint32 lnt, t_bool *hit)
{
uint32 bar0 = kz_read_bar (0x10u) & 0xFF80u;
*hit = FALSE;
if (!kz_is_enabled () || !(kz_cfg[0x04] & 1u) || bar0 == 0)
    return 0xFFFFFFFFu;
if ((port & 0xFF80u) != bar0)
    return 0xFFFFFFFFu;
*hit = TRUE;
return kz_reg_rd (port & 0x7Fu, lnt);
}

void kz_pci_io_wr (uint32 port, uint32 val, uint32 lnt, t_bool *hit)
{
uint32 bar0 = kz_read_bar (0x10u) & 0xFF80u;
*hit = FALSE;
if (!kz_is_enabled () || !(kz_cfg[0x04] & 1u) || bar0 == 0)
    return;
if ((port & 0xFF80u) != bar0)
    return;
*hit = TRUE;
kz_reg_wr (port & 0x7Fu, val, lnt);
}

uint32 kz_pci_mem_rd (uint32 addr, uint32 lnt, t_bool *hit)
{
uint32 bar1 = kz_read_bar (0x14u) & ~0xFFFu;
*hit = FALSE;
if (!kz_is_enabled () || !(kz_cfg[0x04] & 2u) || bar1 == 0)
    return 0xFFFFFFFFu;
if ((addr & ~0xFFFu) != bar1)
    return 0xFFFFFFFFu;
*hit = TRUE;
return kz_reg_rd (addr & 0x7Fu, lnt);
}

void kz_pci_mem_wr (uint32 addr, uint32 val, uint32 lnt, t_bool *hit)
{
uint32 bar1 = kz_read_bar (0x14u) & ~0xFFFu;
*hit = FALSE;
if (!kz_is_enabled () || !(kz_cfg[0x04] & 2u) || bar1 == 0)
    return;
if ((addr & ~0xFFFu) != bar1)
    return;
*hit = TRUE;
kz_reg_wr (addr & 0x7Fu, val, lnt);
}

/* ======================================================================
   2. StorageWorks HSZ40 / HSZ50 SCSI Array Controller (BA350 / BA356 / SW800)
      Attached on ISP1020 SCSI Target 5, supporting up to 8 Logical Units (HSZ0..HSZ7)
   ====================================================================== */

#define HSZ_MAX_LUNS            8u
#define HSZ_SECTOR_SIZE         512u
#define HSZ_MODEL_40            0u
#define HSZ_MODEL_50            1u

static uint32 hsz_model = HSZ_MODEL_50;
static uint8  hsz_sense[18] = { 0x70, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

static UNIT hsz_units[HSZ_MAX_LUNS] = {
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) },
    { UDATA (NULL, UNIT_FIX + UNIT_ATTABLE + UNIT_ROABLE + UNIT_DISABLE, 0) }
    };

t_bool hsz_is_enabled (void)
{
extern DEVICE hsz_dev;
return !(hsz_dev.flags & DEV_DIS);
}

static t_stat hsz_attach (UNIT *uptr, CONST char *cptr)
{
t_stat r = sim_disk_attach (uptr, cptr, HSZ_SECTOR_SIZE, 1u, FALSE, 0, NULL, 0, 0);
if (r == SCPE_OK)
    uptr->flags &= ~UNIT_DIS;
return r;
}

static t_stat hsz_detach (UNIT *uptr)
{
return sim_disk_detach (uptr);
}

static t_stat hsz_reset (DEVICE *dptr)
{
(void) dptr;
memset (hsz_sense, 0, sizeof (hsz_sense));
hsz_sense[0] = 0x70; hsz_sense[7] = 10;
return SCPE_OK;
}

static t_stat hsz_set_model (UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
(void) uptr; (void) cptr; (void) desc;
hsz_model = (uint32) val;
return SCPE_OK;
}

static t_stat hsz_show_model (FILE *st, UNIT *uptr, int32 val, CONST void *desc)
{
(void) uptr; (void) val; (void) desc;
fprintf (st, "%s", (hsz_model == HSZ_MODEL_40)?
         "DEC StorageWorks HSZ40 SCSI Array (BA350/BA356/SW800)":
         "DEC StorageWorks HSZ50 SCSI Array (BA350/BA356/SW800)");
return SCPE_OK;
}

static const char *hsz_description (DEVICE *dptr)
{
(void) dptr;
return "DEC StorageWorks HSZ40/HSZ50 multi-LUN SCSI array controller (BA350/BA356/SW800, Target 5)";
}

static MTAB hsz_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "MODEL", NULL,
      NULL, &hsz_show_model, NULL, "Display StorageWorks HSZ model" },
    { MTAB_XTD|MTAB_VDV, HSZ_MODEL_40, NULL, "HSZ40",
      &hsz_set_model, NULL, NULL, "Set controller identity to HSZ40" },
    { MTAB_XTD|MTAB_VDV, HSZ_MODEL_50, NULL, "HSZ50",
      &hsz_set_model, NULL, NULL, "Set controller identity to HSZ50 (default)" },
    { MTAB_XTD|MTAB_VDV, 0, "ISP1020 Target 5, up to 8 LUNs (HSZ0..HSZ7)", NULL,
      NULL, NULL, NULL, "Display SCSI target and LUN topology" },
    { 0 }
    };

static REG hsz_reg[] = {
    { DRDATA (MODEL, hsz_model, 2) },
    { NULL }
    };

DEVICE hsz_dev = {
    "HSZ", hsz_units, hsz_reg, hsz_mod,
    HSZ_MAX_LUNS, 10, 31, 1, 8, 8,
    NULL, NULL, &hsz_reset,
    NULL, &hsz_attach, &hsz_detach,
    NULL, DEV_DISABLE | DEV_DIS | DEV_DISK | DEV_SECTORS,
    0, NULL, NULL, NULL, NULL, &sim_disk_attach_help, NULL, &hsz_description
    };

void hsz_exec_scsi (const uint8 *iocb, uint32 handle, uint8 lun, const uint8 *cdb,
                    uint32 (*dma_xfer)(const uint8 *, uint8 *, uint32, t_bool),
                    void (*status_cb)(uint32, uint16, uint16, uint16, uint32),
                    uint8 *sense_out)
{
static uint8 hbuf[262144];
UNIT *u = (lun < HSZ_MAX_LUNS)? &hsz_units[lun]: NULL;
t_bool lun_ready = (u != NULL && !(u->flags & UNIT_DIS) && (u->flags & UNIT_ATT) && u->fileref != NULL);
const char *prod = (hsz_model == HSZ_MODEL_40)? "HSZ40           ": "HSZ50           ";
const char *rev  = (hsz_model == HSZ_MODEL_40)? "V31Z": "V54Z";

if (cdb[0] == 0x12u) {                                  /* INQUIRY */
    if (cdb[1] & 1u) {
        uint8 pg = cdb[2];
        uint32 alen = cdb[4];
        memset (hbuf, 0, 64);
        hbuf[0] = lun_ready? 0x00u: 0x7Fu;
        hbuf[1] = pg;
        if (pg == 0x00u) {
            hbuf[3] = 3u; hbuf[4] = 0x00u; hbuf[5] = 0x80u; hbuf[6] = 0x83u;
            dma_xfer (iocb, hbuf, (alen < 7u)? alen: 7u, TRUE);
            status_cb (handle, 0, 0, 0x0E00u, 0);
            return;
            }
        if (pg == 0x80u) {
            hbuf[3] = 10u; memcpy (hbuf + 4, "BA356-HSZ0", 10);
            hbuf[13] = (uint8) ('0' + (lun & 7u));
            dma_xfer (iocb, hbuf, (alen < 14u)? alen: 14u, TRUE);
            status_cb (handle, 0, 0, 0x0E00u, 0);
            return;
            }
        if (pg == 0x83u) {
            hbuf[3] = 20u;
            hbuf[4] = 0x02u; hbuf[5] = 0x01u; hbuf[7] = 16u;
            memcpy (hbuf + 8, "DEC     HSZ50-LUN", 16);
            hbuf[23] = (uint8) ('0' + (lun & 7u));
            dma_xfer (iocb, hbuf, (alen < 24u)? alen: 24u, TRUE);
            status_cb (handle, 0, 0, 0x0E00u, 0);
            return;
            }
        memset (sense_out, 0, 18);
        sense_out[0] = 0x70; sense_out[2] = 0x05u; sense_out[7] = 10; sense_out[12] = 0x24u;
        memcpy (hsz_sense, sense_out, 18);
        status_cb (handle, 0x02u, 0, 0x0E00u, 0);
        return;
        }
    {
        uint32 alen = (cdb[4] < 36u)? cdb[4]: 36u;
        memset (hbuf, 0, 36);
        hbuf[0] = lun_ready? 0x00u: ((lun == 0)? 0x20u: 0x7Fu);
        hbuf[2] = 0x02u; hbuf[3] = 0x02u; hbuf[4] = 31u; hbuf[7] = 0x22u;
        memcpy (hbuf + 8,  "DEC     ", 8);
        memcpy (hbuf + 16, prod, 16);
        memcpy (hbuf + 32, rev, 4);
        dma_xfer (iocb, hbuf, alen, TRUE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        return;
    }
    }

if (cdb[0] == 0xA0u) {                                  /* REPORT LUNS */
    uint32 req_len = (((uint32) cdb[6]) << 24) | (((uint32) cdb[7]) << 16) |
                     (((uint32) cdb[8]) << 8) | cdb[9];
    uint32 i, cnt = 0, total;
    memset (hbuf, 0, 8u + HSZ_MAX_LUNS * 8u);
    for (i = 0; i < HSZ_MAX_LUNS; i++) {
        if (!(hsz_units[i].flags & UNIT_DIS) && (hsz_units[i].flags & UNIT_ATT)) {
            hbuf[8u + cnt * 8u + 1u] = (uint8) i;
            cnt++;
            }
        }
    if (cnt == 0) cnt = 1u;                             /* Always report at least LUN 0 */
    {
        uint32 lbytes = cnt * 8u;
        hbuf[0] = (uint8) ((lbytes >> 24) & 0xFFu);
        hbuf[1] = (uint8) ((lbytes >> 16) & 0xFFu);
        hbuf[2] = (uint8) ((lbytes >> 8) & 0xFFu);
        hbuf[3] = (uint8) (lbytes & 0xFFu);
        total = 8u + lbytes;
    }
    dma_xfer (iocb, hbuf, (req_len < total)? req_len: total, TRUE);
    status_cb (handle, 0, 0, 0x0E00u, 0);
    return;
    }

if (cdb[0] == 0x03u) {                                  /* REQUEST SENSE */
    uint32 alen = (cdb[4] < 18u)? cdb[4]: 18u;
    dma_xfer (iocb, hsz_sense, alen, TRUE);
    status_cb (handle, 0, 0, 0x0E00u, 0);
    return;
    }

if (!lun_ready) {
    memset (sense_out, 0, 18);
    sense_out[0] = 0x70; sense_out[2] = (lun == 0)? 0x02u: 0x05u;
    sense_out[7] = 10; sense_out[12] = (lun == 0)? 0x3Au: 0x25u;
    memcpy (hsz_sense, sense_out, 18);
    status_cb (handle, 0x02u, 0, 0x0E00u, 0);
    return;
    }

switch (cdb[0]) {
    case 0x00u:                                         /* TEST UNIT READY */
    case 0x01u:                                         /* REZERO UNIT */
    case 0x0Bu:                                         /* SEEK(6) */
    case 0x16u:                                         /* RESERVE(6) */
    case 0x17u:                                         /* RELEASE(6) */
    case 0x1Bu:                                         /* START STOP UNIT */
    case 0x1Eu:                                         /* PREVENT/ALLOW */
    case 0x2Bu:                                         /* SEEK(10) */
    case 0x2Fu:                                         /* VERIFY(10) */
    case 0x35u:                                         /* SYNCHRONIZE CACHE */
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
    case 0x15u:                                         /* MODE SELECT(6) */
    case 0x55u: {                                       /* MODE SELECT(10) */
        uint32 alen = (cdb[0] == 0x15u)? cdb[4]: ((((uint32) cdb[7]) << 8) | cdb[8]);
        if (alen > sizeof (hbuf)) alen = sizeof (hbuf);
        if (alen > 0) dma_xfer (iocb, hbuf, alen, FALSE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x25u: {                                       /* READ CAPACITY(10) */
        uint32 last_lba = (u->capac > 0)? (uint32) ((u->capac > 0xFFFFFFFFULL)? 0xFFFFFFFFu: (u->capac - 1u)): 0u;
        memset (hbuf, 0, 8);
        hbuf[0] = (uint8) ((last_lba >> 24) & 0xFFu);
        hbuf[1] = (uint8) ((last_lba >> 16) & 0xFFu);
        hbuf[2] = (uint8) ((last_lba >> 8) & 0xFFu);
        hbuf[3] = (uint8) (last_lba & 0xFFu);
        hbuf[6] = (uint8) ((HSZ_SECTOR_SIZE >> 8) & 0xFFu);
        dma_xfer (iocb, hbuf, 8u, TRUE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x9Eu: {                                       /* READ CAPACITY(16) */
        t_uint64 last_lba = (u->capac > 0)? (t_uint64) (u->capac - 1u): 0u;
        uint32 alen = (cdb[13] < 32u)? cdb[13]: 32u;
        int b;
        memset (hbuf, 0, 32);
        for (b = 0; b < 8; b++)
            hbuf[7 - b] = (uint8) ((last_lba >> (b * 8)) & 0xFFu);
        hbuf[10] = (uint8) ((HSZ_SECTOR_SIZE >> 8) & 0xFFu);
        dma_xfer (iocb, hbuf, alen, TRUE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x1Au:                                         /* MODE SENSE(6) */
    case 0x5Au: {                                       /* MODE SENSE(10) */
        t_bool m10 = (cdb[0] == 0x5Au);
        uint32 pc = (cdb[2] >> 6) & 3u;
        uint32 page = cdb[2] & 0x3Fu;
        uint32 dbd = cdb[1] & 0x08u;
        uint32 pos = m10? 8u: 4u;
        uint32 nsec = (u->capac > 0xFFFFFFFFULL)? 0xFFFFFFFFu: (uint32) u->capac;
        uint32 req_len = m10? ((((uint32) cdb[7]) << 8) | cdb[8]): cdb[4];
        t_bool valid_page = (page == 0x00u || page == 0x01u || page == 0x02u || page == 0x03u ||
                             page == 0x04u || page == 0x08u || page == 0x0Au || page == 0x3Fu);
        if (!valid_page) {
            memset (sense_out, 0, 18);
            sense_out[0] = 0x70; sense_out[2] = 0x05u; sense_out[7] = 10; sense_out[12] = 0x24u;
            memcpy (hsz_sense, sense_out, 18);
            status_cb (handle, 0x02u, 0, 0x0E00u, 0);
            break;
            }
        memset (hbuf, 0, 256);
        if (m10) { hbuf[3] = (u->flags & UNIT_RO)? 0x80u: 0x00u; hbuf[7] = dbd? 0u: 8u; }
        else     { hbuf[2] = (u->flags & UNIT_RO)? 0x80u: 0x00u; hbuf[3] = dbd? 0u: 8u; }
        if (!dbd) {
            uint32 nblks_bd = (nsec > 0xFFFFFFu)? 0xFFFFFFu: nsec;
            hbuf[pos + 1] = (uint8) ((nblks_bd >> 16) & 0xFFu);
            hbuf[pos + 2] = (uint8) ((nblks_bd >> 8) & 0xFFu);
            hbuf[pos + 3] = (uint8) (nblks_bd & 0xFFu);
            hbuf[pos + 6] = 0x02u;
            pos += 8u;
            }
        if (page == 0x01u || page == 0x3Fu) {           /* Read-Write Error Recovery */
            hbuf[pos + 0] = 0x01u; hbuf[pos + 1] = 0x0Au;
            if (pc != 1u) { hbuf[pos + 3] = 0x03u; hbuf[pos + 8] = 0x03u; }
            pos += 12u;
            }
        if (page == 0x02u || page == 0x3Fu) {           /* Disconnect-Reconnect */
            hbuf[pos + 0] = 0x02u; hbuf[pos + 1] = 0x0Eu;
            pos += 16u;
            }
        if (page == 0x03u || page == 0x3Fu) {           /* Format Device */
            uint32 spt = 64u;
            hbuf[pos + 0] = 0x03u; hbuf[pos + 1] = 0x16u;
            if (pc != 1u) {
                hbuf[pos + 10] = (uint8) (spt >> 8); hbuf[pos + 11] = (uint8) spt;
                hbuf[pos + 12] = (uint8) (HSZ_SECTOR_SIZE >> 8); hbuf[pos + 13] = (uint8) (HSZ_SECTOR_SIZE & 0xFFu);
                hbuf[pos + 15] = 1u; hbuf[pos + 20] = 0x40u;
                }
            pos += 24u;
            }
        if (page == 0x04u || page == 0x3Fu) {           /* Rigid Disk Geometry */
            uint32 heads = 16u, spt = 64u;
            uint32 ncyl = nsec / (heads * spt);
            if (ncyl == 0u) ncyl = 1u;
            hbuf[pos + 0] = 0x04u; hbuf[pos + 1] = 0x16u;
            if (pc != 1u) {
                hbuf[pos + 2] = (uint8) (ncyl >> 16); hbuf[pos + 3] = (uint8) (ncyl >> 8); hbuf[pos + 4] = (uint8) ncyl;
                hbuf[pos + 5] = (uint8) heads; hbuf[pos + 20] = 0x15u; hbuf[pos + 21] = 0x18u;
                }
            pos += 24u;
            }
        if (page == 0x08u || page == 0x3Fu) {           /* Caching */
            hbuf[pos + 0] = 0x08u; hbuf[pos + 1] = 0x0Au;
            if (pc != 1u) hbuf[pos + 2] = 0x04u;        /* WCE=1 */
            pos += 12u;
            }
        if (page == 0x0Au || page == 0x3Fu) {           /* Control Mode */
            hbuf[pos + 0] = 0x0Au; hbuf[pos + 1] = 0x06u;
            pos += 8u;
            }
        if (m10) { hbuf[0] = (uint8) (((pos - 2u) >> 8) & 0xFFu); hbuf[1] = (uint8) ((pos - 2u) & 0xFFu); }
        else     { hbuf[0] = (uint8) (pos - 1u); }
        dma_xfer (iocb, hbuf, (req_len < pos)? req_len: pos, TRUE);
        status_cb (handle, 0, 0, 0x0E00u, 0);
        break;
        }
    case 0x08u: case 0x28u: case 0xA8u:                 /* READ(6/10/12) */
    case 0x0Au: case 0x2Au: case 0xAAu: {               /* WRITE(6/10/12) */
        t_bool is_wr = (cdb[0] == 0x0Au || cdb[0] == 0x2Au || cdb[0] == 0xAAu);
        uint32 lba = 0, cnt = 0;
        t_seccnt done_s = 0;
        t_stat st;
        if (cdb[0] == 0x08u || cdb[0] == 0x0Au) {
            lba = (((uint32) (cdb[1] & 0x1Fu)) << 16) | (((uint32) cdb[2]) << 8) | cdb[3];
            cnt = (cdb[4] == 0)? 256u: cdb[4];
            }
        else if (cdb[0] == 0x28u || cdb[0] == 0x2Au) {
            lba = (((uint32) cdb[2]) << 24) | (((uint32) cdb[3]) << 16) | (((uint32) cdb[4]) << 8) | cdb[5];
            cnt = (((uint32) cdb[7]) << 8) | cdb[8];
            }
        else {
            lba = (((uint32) cdb[2]) << 24) | (((uint32) cdb[3]) << 16) | (((uint32) cdb[4]) << 8) | cdb[5];
            cnt = (((uint32) cdb[6]) << 24) | (((uint32) cdb[7]) << 16) | (((uint32) cdb[8]) << 8) | cdb[9];
            }
        if ((cnt * HSZ_SECTOR_SIZE) > sizeof (hbuf)) {
            status_cb (handle, 0x02u, 0, 0x0E00u, 0);
            break;
            }
        if (is_wr) {
            if (u->flags & UNIT_RO) {
                memset (sense_out, 0, 18);
                sense_out[0] = 0x70; sense_out[2] = 0x07; sense_out[7] = 10; sense_out[12] = 0x27;
                memcpy (hsz_sense, sense_out, 18);
                status_cb (handle, 0x02u, 0, 0x0E00u, cnt * HSZ_SECTOR_SIZE);
                break;
                }
            dma_xfer (iocb, hbuf, cnt * HSZ_SECTOR_SIZE, FALSE);
            st = sim_disk_wrsect (u, (t_lba) lba, hbuf, &done_s, (t_seccnt) cnt);
            status_cb (handle, (st == SCPE_OK)? 0u: 0x02u, 0, 0x0E00u, 0);
            }
        else {
            st = sim_disk_rdsect (u, (t_lba) lba, hbuf, &done_s, (t_seccnt) cnt);
            if (st == SCPE_OK) {
                dma_xfer (iocb, hbuf, cnt * HSZ_SECTOR_SIZE, TRUE);
                status_cb (handle, 0, 0, 0x0E00u, 0);
                }
            else {
                status_cb (handle, 0x02u, 0, 0x0E00u, cnt * HSZ_SECTOR_SIZE);
                }
            }
        break;
        }
    default:
        memset (sense_out, 0, 18);
        sense_out[0] = 0x70; sense_out[2] = 0x05; sense_out[7] = 10; sense_out[12] = 0x20;
        memcpy (hsz_sense, sense_out, 18);
        status_cb (handle, 0x02u, 0, 0x0E00u, 0);
        break;
    }
}
