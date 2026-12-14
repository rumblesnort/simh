/* ultra5_io.c: Sun Ultra 5 chipset, Sabre PBM/IOMMU, EBus2, M48T59, SAB82532, CMD646 IDE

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
     [US2I]     UltraSPARC-IIi User's Manual (Sun Microsystems, Part No. 805-0087-01)
     [SIMBA]    SME2411BGA-66 Advanced PCI Bridge (APB) User's Manual (Part No. 805-1251-01)
     [PCIO]     STP2003QFP PCI Input Output Controller (PCIO) User's Manual (Part No. 802-7837-01)
     [CMD646]   CMD Technology PCI0646 Dual Channel PCI IDE Data Sheet
     [SAB82532] Siemens SAB 82532 ESCC2 User's Manual
     [NS16550]  National Semiconductor PC16550D Data Sheet
     [M48T59]   STMicroelectronics M48T59 Timekeeper SRAM Data Sheet
*/

#include "ultra5_defs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ==================== Boot PROM ==================== */
static uint8 prom_buf[U5_PROM_SIZE];

static t_stat rom_reset(DEVICE *dptr);
static t_stat rom_attach(UNIT *uptr, CONST char *cptr);

static const char *rom_description(DEVICE *dptr)
{
    (void)dptr;
    return "Sun OpenBoot Clean-Room Flash PROM (512 KB, PA 0x1FFF0000000, " SPARC_MACH_BOARD_PN ", " SPARC_MACH_SERIAL ")";
}

static MTAB rom_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, "Sun OpenBoot Clean-Room Flash PROM (512 KB, PA 0x1FFF0000000, " SPARC_MACH_BOARD_PN ", " SPARC_MACH_SERIAL ")", NULL, NULL, NULL, NULL, "Display PROM configuration" },
    { 0 }
};

UNIT rom_unit = { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE, U5_PROM_SIZE) };
DEVICE rom_dev = {
    "ROM", &rom_unit, NULL, rom_mod,
    1, 16, 20, 4, 16, 32,
    NULL, NULL, &rom_reset,
    NULL, &rom_attach, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &rom_description
};

static t_stat rom_load_file(const char *path)
{
    FILE *fp = fopen(path, "rb");
    size_t n;
    if (!fp)
        return SCPE_OPENERR;
    memset(prom_buf, 0, sizeof(prom_buf));
    n = fread(prom_buf, 1, sizeof(prom_buf), fp);
    fclose(fp);
    return (n > 0) ? SCPE_OK : SCPE_IOERR;
}

static t_stat rom_attach(UNIT *uptr, CONST char *cptr)
{
    t_stat st = attach_unit(uptr, cptr);
    if (st != SCPE_OK)
        return st;
    return rom_load_file(uptr->filename);
}

static t_stat rom_reset(DEVICE *dptr)
{
    (void)dptr;
    if (rom_unit.flags & UNIT_ATT)
        return rom_load_file(rom_unit.filename);
    if (rom_load_file("sparc/ultra5/firmware/build/ultra5_prom.bin") == SCPE_OK)
        return SCPE_OK;
    if (rom_load_file("firmware/build/ultra5_prom.bin") == SCPE_OK)
        return SCPE_OK;
    return SCPE_OK;
}

/* ==================== Sabre PBM, IOMMU & Interrupts ==================== */
static struct {
    t_uint64 pbm_ctrl;
    t_uint64 iommu_ctrl;
    t_uint64 tsb_base;
    t_uint64 imr[64];
    t_uint64 icr[64];
    uint32   irq_pending[2];
    uint32   ign;
    uint8    pci_cfg[256][8][256]; /* [bus*32 + dev][func][reg] */
} sabre;

static void init_pci_cfg(void)
{
    memset(sabre.pci_cfg, 0, sizeof(sabre.pci_cfg));
#if SPARC_MACH_BUS == SPARC_BUS_SABRE
    /* 0:0.0 Sabre (108e:a000) */
    {
        uint8 *c = sabre.pci_cfg[0][0];
        c[0x00] = 0x8E; c[0x01] = 0x10; c[0x02] = 0x00; c[0x03] = 0xA0;
        c[0x04] = 0x06; c[0x05] = 0x00; c[0x0A] = 0x00; c[0x0B] = 0x06;
    }
    /* 0:1.0 Simba A (108e:5000, bus 2..2) */
    {
        uint8 *c = sabre.pci_cfg[1][0];
        c[0x00] = 0x8E; c[0x01] = 0x10; c[0x02] = 0x00; c[0x03] = 0x50;
        c[0x04] = 0x07; c[0x0A] = 0x04; c[0x0B] = 0x06; c[0x0E] = 0x01;
        c[0x18] = 0; c[0x19] = 2; c[0x1A] = 2;
    }
    /* 0:1.1 Simba B (108e:5000, bus 1..1) */
    {
        uint8 *c = sabre.pci_cfg[1][1];
        c[0x00] = 0x8E; c[0x01] = 0x10; c[0x02] = 0x00; c[0x03] = 0x50;
        c[0x04] = 0x07; c[0x0A] = 0x04; c[0x0B] = 0x06; c[0x0E] = 0x01;
        c[0x18] = 0; c[0x19] = 1; c[0x1A] = 1;
    }
    /* 1:1.0 EBus2 / PCIO (108e:1000) */
    {
        uint8 *c = sabre.pci_cfg[32 + 1][0];
        c[0x00] = 0x8E; c[0x01] = 0x10; c[0x02] = 0x00; c[0x03] = 0x10;
        c[0x04] = 0x07; c[0x0A] = 0x80; c[0x0B] = 0x06;
        c[0x10] = 0x00; c[0x11] = 0x00; c[0x12] = 0x00; c[0x13] = 0xF0; /* BAR0 */
        c[0x14] = 0x00; c[0x15] = 0x00; c[0x16] = 0x00; c[0x17] = 0xF1; /* BAR1 */
    }
    /* 1:1.1 HME (108e:1001) */
    {
        uint8 *c = sabre.pci_cfg[32 + 1][1];
        c[0x00] = 0x8E; c[0x01] = 0x10; c[0x02] = 0x01; c[0x03] = 0x10;
        c[0x04] = 0x06; c[0x0A] = 0x00; c[0x0B] = 0x02;
        c[0x10] = 0x00; c[0x11] = 0x00; c[0x12] = 0x00; c[0x13] = 0xF2; /* BAR0 */
        c[0x3D] = 0x01;
    }
    /* 1:3.0 CMD646 IDE (1095:0646) */
    {
        uint8 *c = sabre.pci_cfg[32 + 3][0];
        c[0x00] = 0x95; c[0x01] = 0x10; c[0x02] = 0x46; c[0x03] = 0x06;
        c[0x04] = 0x05; c[0x09] = 0x8F; c[0x0A] = 0x01; c[0x0B] = 0x01;
        c[0x10] = 0xF1; c[0x11] = 0x01; /* BAR0: 0x1F0 */
        c[0x14] = 0xF5; c[0x15] = 0x03; /* BAR1: 0x3F4 */
        c[0x18] = 0x71; c[0x19] = 0x01; /* BAR2: 0x170 */
        c[0x1C] = 0x75; c[0x1D] = 0x03; /* BAR3: 0x374 */
        c[0x20] = 0x01; c[0x21] = 0xC0; /* BAR4: 0xC000 BMDMA */
        c[0x3D] = 0x01;
    }
#elif SPARC_MACH_BUS == SPARC_BUS_HUMMINGBIRD
    /* 0:0.0 Hummingbird (108e:a001) */
    {
        uint8 *c = sabre.pci_cfg[0][0];
        c[0x00] = 0x8E; c[0x01] = 0x10; c[0x02] = 0x01; c[0x03] = 0xA0;
        c[0x04] = 0x06; c[0x0A] = 0x00; c[0x0B] = 0x06;
    }
    /* 0:3.0 ALi M7101 PMU (10b9:7101) */
    {
        uint8 *c = sabre.pci_cfg[3][0];
        c[0x00] = 0xB9; c[0x01] = 0x10; c[0x02] = 0x01; c[0x03] = 0x71;
        c[0x0A] = 0x80; c[0x0B] = 0x06;
    }
    /* 0:7.0 ALi M1533/M1535D+ ISA Bridge (10b9:1533) */
    {
        uint8 *c = sabre.pci_cfg[7][0];
        c[0x00] = 0xB9; c[0x01] = 0x10; c[0x02] = 0x33; c[0x03] = 0x15;
        c[0x04] = 0x07; c[0x0A] = 0x01; c[0x0B] = 0x06;
    }
    /* 0:12.0 Sun RIO EBus3 (108e:1100) */
    {
        uint8 *c = sabre.pci_cfg[12][0];
        c[0x00] = 0x8E; c[0x01] = 0x10; c[0x02] = 0x00; c[0x03] = 0x11;
        c[0x04] = 0x07; c[0x0A] = 0x80; c[0x0B] = 0x06;
        c[0x10] = 0x00; c[0x11] = 0x00; c[0x12] = 0x00; c[0x13] = 0xF0;
        c[0x14] = 0x00; c[0x15] = 0x00; c[0x16] = 0x00; c[0x17] = 0xF1;
    }
    /* 0:12.1 Sun ERI 10/100 Ethernet (108e:1101) */
    {
        uint8 *c = sabre.pci_cfg[12][1];
        c[0x00] = 0x8E; c[0x01] = 0x10; c[0x02] = 0x01; c[0x03] = 0x11;
        c[0x04] = 0x06; c[0x0A] = 0x00; c[0x0B] = 0x02;
        c[0x10] = 0x00; c[0x11] = 0x00; c[0x12] = 0x00; c[0x13] = 0xF2;
        c[0x3D] = 0x01;
    }
    /* 0:12.3 OHCI USB (10b9:5237) */
    {
        uint8 *c = sabre.pci_cfg[12][3];
        c[0x00] = 0xB9; c[0x01] = 0x10; c[0x02] = 0x37; c[0x03] = 0x52;
        c[0x0A] = 0x03; c[0x0B] = 0x0C;
    }
    /* 0:13.0 ALi M5229 PCI IDE (10b9:5229) */
    {
        uint8 *c = sabre.pci_cfg[13][0];
        c[0x00] = 0xB9; c[0x01] = 0x10; c[0x02] = 0x29; c[0x03] = 0x52;
        c[0x04] = 0x05; c[0x09] = 0x8F; c[0x0A] = 0x01; c[0x0B] = 0x01;
        c[0x10] = 0xF1; c[0x11] = 0x01;
        c[0x14] = 0xF5; c[0x15] = 0x03;
        c[0x18] = 0x71; c[0x19] = 0x01;
        c[0x1C] = 0x75; c[0x1D] = 0x03;
        c[0x20] = 0x01; c[0x21] = 0xC0;
        c[0x3D] = 0x01;
    }
#endif
}

static t_stat sabre_reset(DEVICE *dptr)
{
    (void)dptr;
    memset(&sabre, 0, sizeof(sabre));
    sabre.ign = 0x1Fu;
    init_pci_cfg();
    return SCPE_OK;
}

static const char *sabre_description(DEVICE *dptr)
{
    (void)dptr;
    return SPARC_MACH_BUS_DESC;
}

static MTAB sabre_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, SPARC_MACH_BUS_DESC, NULL, NULL, NULL, NULL, "Display bus bridge configuration" },
    { 0 }
};

UNIT sabre_unit = { UDATA(NULL, 0, 0) };
DEVICE sabre_dev = {
    "SABRE", &sabre_unit, NULL, sabre_mod,
    1, 16, 41, 4, 16, 64,
    NULL, NULL, &sabre_reset,
    NULL, NULL, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &sabre_description
};

void ultra5_set_irq(uint32 ino, t_bool level)
{
    uint32 idx = ino & 0x3Fu;
    if (level)
        sabre.irq_pending[idx >> 5] |= (1u << (idx & 31u));
    else
        sabre.irq_pending[idx >> 5] &= ~(1u << (idx & 31u));
}

void sparc_check_irqs(SPARC_CPU *cpu)
{
    uint32 i;
    if (cpu->intr_rx_reg & (1ULL << 5))
        return;
    for (i = 0; i < 64; i++) {
        if ((sabre.irq_pending[i >> 5] & (1u << (i & 31u))) &&
            (sabre.imr[i] & (1ULL << 31)) &&
            ((sabre.icr[i] & 3ULL) == 0)) {
            sabre.icr[i] = 3ULL; /* pending */
            cpu->intr_data[0] = ((t_uint64)sabre.ign << 6) | i;
            cpu->intr_data[1] = 0;
            cpu->intr_data[2] = 0;
            cpu->intr_rx_reg |= (1ULL << 5);
            return;
        }
    }
}

t_bool ultra5_iommu_translate(t_uint64 dma_addr, t_uint64 *pa)
{
    if (!(sabre.iommu_ctrl & 1ULL)) {
        *pa = dma_addr & 0xFFFFFFFFULL;
        return TRUE;
    }
    {
        t_uint64 tsb = sabre.tsb_base & ~0x1FFFULL;
        t_uint64 idx = (dma_addr >> 13) & 0x1FFFFULL;
        t_uint64 tte = 0;
        if (!sparc_phys_read(tsb + (idx << 3), 8, &tte))
            return FALSE;
        if (!(tte & (1ULL << 63)))
            return FALSE;
        *pa = (tte & 0x000001FFFFFFE000ULL) | (dma_addr & 0x1FFFULL);
        return TRUE;
    }
}

/* ==================== M48T59 NVRAM / RTC ==================== */
static uint8 nvram[8192];

static uint8 to_bcd(int v)
{
    return (uint8)(((v / 10) << 4) | (v % 10));
}

static t_stat rtc_reset(DEVICE *dptr)
{
    uint8 csum = 0;
    int i;
    (void)dptr;
    memset(nvram, 0, sizeof(nvram));
    /* Sun sun4u IDPROM at 0x1FD8..0x1FF7 */
    nvram[0x1FD8] = 0x01; /* format */
    nvram[0x1FD9] = 0x80; /* Ultra 5/10 sun4u machine type */
    nvram[0x1FDA] = 0x08; nvram[0x1FDB] = 0x00; nvram[0x1FDC] = 0x20;
    nvram[0x1FDD] = 0xAA; nvram[0x1FDE] = 0x55; nvram[0x1FDF] = SPARC_MACH_IDPROM_MAC5;
    nvram[0x1FE4] = 0x80; nvram[0x1FE5] = 0xAA; nvram[0x1FE6] = 0x55; nvram[0x1FE7] = SPARC_MACH_IDPROM_MAC5;
    for (i = 0; i < 15; i++)
        csum ^= nvram[0x1FD8 + i];
    nvram[0x1FE7] = csum;
    return SCPE_OK;
}

static const char *rtc_description(DEVICE *dptr)
{
    (void)dptr;
    return SPARC_MACH_RTC_DESC;
}

static MTAB rtc_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, SPARC_MACH_RTC_DESC, NULL, NULL, NULL, NULL, "Display RTC/IDPROM configuration" },
    { 0 }
};

UNIT rtc_unit = { UDATA(NULL, 0, 8192) };
DEVICE rtc_dev = {
    "RTC", &rtc_unit, NULL, rtc_mod,
    1, 16, 13, 1, 16, 8,
    NULL, NULL, &rtc_reset,
    NULL, NULL, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &rtc_description
};

static uint8 rtc_read(uint32 off)
{
    off &= 0x1FFFu;
    if (off >= 0x1FF8u) {
        time_t now = time(NULL);
        struct tm *tm = gmtime(&now);
        switch (off) {
        case 0x1FF9: return to_bcd(tm->tm_sec);
        case 0x1FFA: return to_bcd(tm->tm_min);
        case 0x1FFB: return to_bcd(tm->tm_hour);
        case 0x1FFC: return (uint8)(tm->tm_wday + 1);
        case 0x1FFD: return to_bcd(tm->tm_mday);
        case 0x1FFE: return to_bcd(tm->tm_mon + 1);
        case 0x1FFF: return to_bcd(tm->tm_year % 100);
        default: break;
        }
    }
    return nvram[off];
}

/* ==================== SAB82532 (se) & NS16550 (su) Serial ==================== */
static t_stat se_svc(UNIT *uptr);
static t_stat se_reset(DEVICE *dptr);

static const char *se_description(DEVICE *dptr)
{
    (void)dptr;
    return SPARC_MACH_SER_DESC;
}

static MTAB se_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, SPARC_MACH_SER_DESC, NULL, NULL, NULL, NULL, "Display serial configuration" },
    { 0 }
};

UNIT se_unit = { UDATA(&se_svc, 0, 0), 10000 };
DEVICE se_dev = {
    "SE", &se_unit, NULL, se_mod,
    1, 16, 8, 1, 16, 8,
    NULL, NULL, &se_reset,
    NULL, NULL, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &se_description
};

static uint8 se_rx_buf = 0;
static t_bool se_rx_ready = FALSE;

static t_stat se_svc(UNIT *uptr)
{
    int32 c = sim_poll_kbd();
    if (c > 0) {
        se_rx_buf = (uint8)(c & 0xFF);
        se_rx_ready = TRUE;
        ultra5_set_irq(U5_INO_SE, TRUE);
    }
    sim_activate(uptr, uptr->wait);
    return SCPE_OK;
}

static t_stat se_reset(DEVICE *dptr)
{
    (void)dptr;
    se_rx_ready = FALSE;
    sim_activate(&se_unit, se_unit.wait);
    return SCPE_OK;
}

static uint8 se_read(uint32 off)
{
    uint32 reg = off & 0x3Fu;
    if (reg == 0x00) { /* RFIFO */
        uint8 c = se_rx_buf;
        se_rx_ready = FALSE;
        ultra5_set_irq(U5_INO_SE, FALSE);
        return c;
    }
    if (reg == 0x20) /* STAR: XFW (bit 6) | RFNE (bit 5) */
        return (uint8)(0x40u | (se_rx_ready ? 0x20u : 0x00u));
    if (reg == 0x28) /* ISR0 */
        return se_rx_ready ? 0x01u : 0x00u;
    return 0;
}

static void se_write(uint32 off, uint8 val)
{
    uint32 reg = off & 0x3Fu;
    if (reg == 0x00) { /* XFIFO */
        sim_putchar(val);
    }
}

/* ==================== EBus2 & HME Stubs ==================== */
static const char *ebus_description(DEVICE *dptr)
{
    (void)dptr;
    return SPARC_MACH_EBUS_DESC;
}

static const char *hme_description(DEVICE *dptr)
{
    (void)dptr;
    return SPARC_MACH_NET_DESC;
}

static MTAB ebus_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, SPARC_MACH_EBUS_DESC, NULL, NULL, NULL, NULL, "Display EBus/SBus configuration" },
    { 0 }
};

static MTAB hme_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, SPARC_MACH_NET_DESC, NULL, NULL, NULL, NULL, "Display network configuration" },
    { 0 }
};

UNIT ebus_unit = { UDATA(NULL, 0, 0) };
DEVICE ebus_dev = {
    "EBUS", &ebus_unit, NULL, ebus_mod, 1, 16, 24, 1, 16, 8,
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &ebus_description
};

UNIT hme_unit = { UDATA(NULL, 0, 0) };
DEVICE hme_dev = {
    "HME", &hme_unit, NULL, hme_mod, 1, 16, 16, 4, 16, 32,
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &hme_description
};

/* ==================== CMD646 PCI IDE / ATAPI ==================== */
#define IDE_DATA_MAX 65536

static struct {
    uint8  status[2];
    uint8  error[2];
    uint8  feat[2];
    uint8  nsect[2];
    uint8  lba0[2];
    uint8  lba1[2];
    uint8  lba2[2];
    uint8  dev[2];
    uint8  cmd[2];
    uint8  buf[2][IDE_DATA_MAX];
    uint32 buf_pos[2];
    uint32 buf_len[2];
    t_bool atapi_pkt[2];
    uint8  pkt_cmd[2][12];
} ide_ch;

static t_stat ide_reset(DEVICE *dptr);
static t_stat ide_attach(UNIT *uptr, CONST char *cptr);

UNIT ide_units[4] = {
    { UDATA(NULL, UNIT_FIX | UNIT_ATTABLE | UNIT_DISABLE, 0) },
    { UDATA(NULL, UNIT_FIX | UNIT_ATTABLE | UNIT_DISABLE, 0) },
    { UDATA(NULL, UNIT_FIX | UNIT_ATTABLE | UNIT_ROABLE | UNIT_DISABLE, 0) },
    { UDATA(NULL, UNIT_FIX | UNIT_ATTABLE | UNIT_DISABLE, 0) }
};

static const char *ide_description(DEVICE *dptr)
{
    (void)dptr;
    return SPARC_MACH_STOR_DESC;
}

static t_stat ide_boot(int32 unitno, DEVICE *dptr)
{
    (void)dptr;
    return ultra5_prom_boot_device(unitno);
}

static MTAB ide_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, SPARC_MACH_STOR_DESC, NULL, NULL, NULL, NULL, "Display storage controller configuration" },
    { 0 }
};

DEVICE ide_dev = {
    "IDE", ide_units, NULL, ide_mod,
    4, 16, 32, 1, 16, 8,
    NULL, NULL, &ide_reset,
    &ide_boot, &ide_attach, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &ide_description
};

static t_stat ide_attach(UNIT *uptr, CONST char *cptr)
{
    t_stat st = attach_unit(uptr, cptr);
    if (st == SCPE_OK && fseek(uptr->fileref, 0, SEEK_END) == 0) {
        uptr->capac = (uint32)(ftell(uptr->fileref) / 512);
        fseek(uptr->fileref, 0, SEEK_SET);
    }
    return st;
}

static t_stat ide_reset(DEVICE *dptr)
{
    (void)dptr;
    memset(&ide_ch, 0, sizeof(ide_ch));
    ide_ch.status[0] = 0x50;
    ide_ch.status[1] = 0x50;
    return SCPE_OK;
}

t_bool ultra5_ide_is_attached(int unit)
{
    return (unit >= 0 && unit < 4 && (ide_units[unit].flags & UNIT_ATT) != 0);
}

t_bool ultra5_ide_is_cdrom(int unit)
{
    return (unit == 2);
}

t_bool ultra5_ide_read_sectors(int unit, t_uint64 lba, uint32 count, uint8 *buf)
{
    UNIT *uptr;
    if (unit < 0 || unit >= 4)
        return FALSE;
    uptr = &ide_units[unit];
    if (!(uptr->flags & UNIT_ATT) || !uptr->fileref)
        return FALSE;
    if (fseeko(uptr->fileref, (off_t)(lba * 512ULL), SEEK_SET) != 0)
        return FALSE;
    return fread(buf, 512, count, uptr->fileref) == count;
}

static void ide_build_identify(int ch, int drv, t_bool atapi)
{
    uint8 *b = ide_ch.buf[ch];
    uint32 secs = ide_units[ch * 2 + drv].capac;
    memset(b, 0, 512);
    b[0] = atapi ? 0x80 : 0x40;
    b[1] = atapi ? 0x85 : 0x00;
    b[98] = 0x00; b[99] = 0x02; /* LBA supported */
    b[120] = (uint8)(secs & 0xFF);
    b[121] = (uint8)((secs >> 8) & 0xFF);
    b[122] = (uint8)((secs >> 16) & 0xFF);
    b[123] = (uint8)((secs >> 24) & 0xFF);
    ide_ch.buf_pos[ch] = 0;
    ide_ch.buf_len[ch] = 512;
    ide_ch.status[ch] = 0x58; /* DRDY | DSC | DRQ */
}

static void ide_exec_cmd(int ch, uint8 cmd)
{
    int drv = (ide_ch.dev[ch] >> 4) & 1;
    int unit = ch * 2 + drv;
    ide_ch.error[ch] = 0;

    switch (cmd) {
    case 0xEC: /* IDENTIFY DEVICE */
        if (unit == 2) {
            ide_ch.lba1[ch] = 0x14; ide_ch.lba2[ch] = 0xEB;
            ide_ch.error[ch] = 0x04;
            ide_ch.status[ch] = 0x41;
        } else {
            ide_build_identify(ch, drv, FALSE);
        }
        break;
    case 0xA1: /* IDENTIFY PACKET DEVICE */
        if (unit == 2) ide_build_identify(ch, drv, TRUE);
        else { ide_ch.error[ch] = 0x04; ide_ch.status[ch] = 0x41; }
        break;
    case 0x20: { /* READ SECTORS */
        t_uint64 lba = ((t_uint64)(ide_ch.dev[ch] & 0x0F) << 24) |
                       ((t_uint64)ide_ch.lba2[ch] << 16) |
                       ((t_uint64)ide_ch.lba1[ch] << 8) | ide_ch.lba0[ch];
        uint32 cnt = ide_ch.nsect[ch] ? ide_ch.nsect[ch] : 256u;
        if (cnt * 512u > IDE_DATA_MAX) cnt = IDE_DATA_MAX / 512u;
        if (ultra5_ide_read_sectors(unit, lba, cnt, ide_ch.buf[ch])) {
            ide_ch.buf_pos[ch] = 0;
            ide_ch.buf_len[ch] = cnt * 512u;
            ide_ch.status[ch] = 0x58;
        } else {
            ide_ch.error[ch] = 0x10;
            ide_ch.status[ch] = 0x51;
        }
        break;
    }
    case 0xA0: /* ATAPI PACKET */
        ide_ch.atapi_pkt[ch] = TRUE;
        ide_ch.buf_pos[ch] = 0;
        ide_ch.buf_len[ch] = 12;
        ide_ch.status[ch] = 0x58;
        break;
    default:
        ide_ch.status[ch] = 0x50;
        break;
    }
}

static uint32 ide_io_read(int ch, uint32 reg, uint32 size)
{
    if (reg == 0) {
        uint32 val = 0, i;
        for (i = 0; i < size && ide_ch.buf_pos[ch] < ide_ch.buf_len[ch]; i++)
            val |= ((uint32)ide_ch.buf[ch][ide_ch.buf_pos[ch]++]) << (i * 8u);
        if (ide_ch.buf_pos[ch] >= ide_ch.buf_len[ch])
            ide_ch.status[ch] = 0x50;
        return val;
    }
    switch (reg) {
    case 1: return ide_ch.error[ch];
    case 2: return ide_ch.nsect[ch];
    case 3: return ide_ch.lba0[ch];
    case 4: return ide_ch.lba1[ch];
    case 5: return ide_ch.lba2[ch];
    case 6: return ide_ch.dev[ch];
    case 7: return ide_ch.status[ch];
    default: return 0;
    }
}

static void ide_io_write(int ch, uint32 reg, uint32 size, uint32 val)
{
    if (reg == 0 && ide_ch.atapi_pkt[ch]) {
        uint32 i;
        for (i = 0; i < size && ide_ch.buf_pos[ch] < 12; i++)
            ide_ch.pkt_cmd[ch][ide_ch.buf_pos[ch]++] = (uint8)(val >> (i * 8u));
        if (ide_ch.buf_pos[ch] >= 12) {
            ide_ch.atapi_pkt[ch] = FALSE;
            ide_ch.status[ch] = 0x50;
        }
        return;
    }
    switch (reg) {
    case 1: ide_ch.feat[ch] = (uint8)val; break;
    case 2: ide_ch.nsect[ch] = (uint8)val; break;
    case 3: ide_ch.lba0[ch] = (uint8)val; break;
    case 4: ide_ch.lba1[ch] = (uint8)val; break;
    case 5: ide_ch.lba2[ch] = (uint8)val; break;
    case 6: ide_ch.dev[ch] = (uint8)val; break;
    case 7: ide_exec_cmd(ch, (uint8)val); break;
    default: break;
    }
}

/* ==================== Physical Memory / I/O Decode ==================== */
t_bool sparc_phys_read(t_uint64 pa, uint32 size, t_uint64 *val)
{
    if (pa + size <= sparc_mem_size && sparc_mem != NULL) {
        t_uint64 v = 0;
        uint32 i;
        for (i = 0; i < size; i++)
            v = (v << 8) | sparc_mem[pa + i];
        *val = v;
        return TRUE;
    }

    if (pa >= U5_PHYS_PROM && pa + size - 1ULL <= U5_PHYS_PROM_END) {
        t_uint64 off = pa - U5_PHYS_PROM;
        t_uint64 v = 0;
        uint32 i;
        for (i = 0; i < size; i++)
            v = (v << 8) | prom_buf[off + i];
        *val = v;
        return TRUE;
    }

    if (pa >= U5_PHYS_SABRE_PBM && pa <= U5_PHYS_SABRE_END) {
        t_uint64 off = pa - U5_PHYS_SABRE_PBM;
        if (off == 0x0000) { *val = sabre.pbm_ctrl; return TRUE; }
        if (off == 0x0200) { *val = sabre.iommu_ctrl; return TRUE; }
        if (off == 0x0208) { *val = sabre.tsb_base; return TRUE; }
        if (off >= 0x0C00 && off < 0x1000) {
            *val = sabre.imr[(off - 0x0C00) >> 3];
            return TRUE;
        }
        if (off >= 0x1400 && off < 0x1800) {
            *val = sabre.icr[(off - 0x1400) >> 3];
            return TRUE;
        }
        *val = 0;
        return TRUE;
    }

    if (pa >= U5_PHYS_PCI_CFG && pa <= U5_PHYS_PCI_CFG_END) {
        t_uint64 off = pa - U5_PHYS_PCI_CFG;
        uint32 bus = (uint32)((off >> 16) & 0xFFu);
        uint32 dev = (uint32)((off >> 11) & 0x1Fu);
        uint32 fn  = (uint32)((off >> 8) & 0x7u);
        uint32 reg = (uint32)(off & 0xFFu);
        if (bus < 8 && reg + size <= 256) {
            const uint8 *c = sabre.pci_cfg[bus * 32 + dev][fn];
            if (c[0] == 0 && c[1] == 0) {
                *val = ~0ULL;
            } else {
                t_uint64 v = 0;
                uint32 i;
                for (i = 0; i < size; i++)
                    v |= ((t_uint64)c[reg + i]) << (i * 8u);
                *val = v;
            }
            return TRUE;
        }
        *val = ~0ULL;
        return TRUE;
    }

    if (pa >= U5_PHYS_PCI_IO && pa <= U5_PHYS_PCI_IO_END) {
        uint32 port = (uint32)(pa - U5_PHYS_PCI_IO);
        if (port >= 0x1F0 && port <= 0x1F7) { *val = ide_io_read(0, port - 0x1F0, size); return TRUE; }
        if (port >= 0x170 && port <= 0x177) { *val = ide_io_read(1, port - 0x170, size); return TRUE; }
        if (port >= 0x3F8 && port <= 0x3FF) {
            uint32 r = port - 0x3F8;
            if (r == 0) { uint8 c = se_rx_buf; se_rx_ready = FALSE; *val = c; return TRUE; }
            if (r == 5) { *val = 0x60u | (se_rx_ready ? 1u : 0u); return TRUE; }
        }
        *val = 0;
        return TRUE;
    }

    if (pa >= U5_PHYS_PCI_MEM && pa <= U5_PHYS_PCI_MEM_END) {
        uint32 addr = (uint32)(pa - U5_PHYS_PCI_MEM);
#if SPARC_MACH_BUS == SPARC_BUS_SBUS
        if (addr >= 0xF1100000u && addr < 0xF1100020u) {
            uint32 zreg = addr & 0x0Fu;
            if (zreg == 0 || zreg == 4) { *val = 0x04u | (se_rx_ready ? 1u : 0u); return TRUE; }
            if (zreg == 2 || zreg == 6) { uint8 c = se_rx_buf; se_rx_ready = FALSE; *val = c; return TRUE; }
            *val = 0;
            return TRUE;
        }
        if (addr >= 0xF1200000u && addr < 0xF1202000u) {
            *val = rtc_read(addr - 0xF1200000u);
            return TRUE;
        }
#else
        if (addr >= U5_EBUS_BAR1_BASE && addr < U5_EBUS_BAR1_BASE + 0x01000000u) {
            uint32 eoff = addr - U5_EBUS_BAR1_BASE;
            if (eoff < 0x2000u) { *val = rtc_read(eoff); return TRUE; }
            if (eoff >= 0x400000u && eoff < 0x400100u) { *val = se_read(eoff - 0x400000u); return TRUE; }
            if ((eoff >= 0x3062F8u && eoff <= 0x3062FFu) || (eoff >= 0x3003F8u && eoff <= 0x3003FFu)) {
                uint32 r = eoff & 7u;
                if (r == 0) { uint8 c = se_rx_buf; se_rx_ready = FALSE; *val = c; return TRUE; }
                if (r == 5) { *val = 0x60u | (se_rx_ready ? 1u : 0u); return TRUE; }
            }
        }
#endif
        *val = 0;
        return TRUE;
    }

    return FALSE;
}

t_bool sparc_phys_write(t_uint64 pa, uint32 size, t_uint64 val)
{
    if (pa + size <= sparc_mem_size && sparc_mem != NULL) {
        uint32 i;
        for (i = 0; i < size; i++)
            sparc_mem[pa + i] = (uint8)(val >> ((size - 1u - i) * 8u));
        return TRUE;
    }

    if (pa >= U5_PHYS_PROM && pa + size - 1ULL <= U5_PHYS_PROM_END)
        return TRUE;

    if (pa >= U5_PHYS_SABRE_PBM && pa <= U5_PHYS_SABRE_END) {
        t_uint64 off = pa - U5_PHYS_SABRE_PBM;
        if (off == 0x0000) sabre.pbm_ctrl = val;
        else if (off == 0x0200) sabre.iommu_ctrl = val;
        else if (off == 0x0208) sabre.tsb_base = val;
        else if (off >= 0x0C00 && off < 0x1000) sabre.imr[(off - 0x0C00) >> 3] = val;
        else if (off >= 0x1400 && off < 0x1800) sabre.icr[(off - 0x1400) >> 3] = val;
        return TRUE;
    }

    if (pa >= U5_PHYS_PCI_CFG && pa <= U5_PHYS_PCI_CFG_END) {
        t_uint64 off = pa - U5_PHYS_PCI_CFG;
        uint32 bus = (uint32)((off >> 16) & 0xFFu);
        uint32 dev = (uint32)((off >> 11) & 0x1Fu);
        uint32 fn  = (uint32)((off >> 8) & 0x7u);
        uint32 reg = (uint32)(off & 0xFFu);
        if (bus < 8 && reg + size <= 256 && reg >= 0x04) {
            uint8 *c = sabre.pci_cfg[bus * 32 + dev][fn];
            uint32 i;
            for (i = 0; i < size; i++)
                c[reg + i] = (uint8)(val >> (i * 8u));
        }
        return TRUE;
    }

    if (pa >= U5_PHYS_PCI_IO && pa <= U5_PHYS_PCI_IO_END) {
        uint32 port = (uint32)(pa - U5_PHYS_PCI_IO);
        if (port >= 0x1F0 && port <= 0x1F7) { ide_io_write(0, port - 0x1F0, size, (uint32)val); return TRUE; }
        if (port >= 0x170 && port <= 0x177) { ide_io_write(1, port - 0x170, size, (uint32)val); return TRUE; }
        if (port == 0x3F8) { sim_putchar((uint8)val); return TRUE; }
        return TRUE;
    }

    if (pa >= U5_PHYS_PCI_MEM && pa <= U5_PHYS_PCI_MEM_END) {
        uint32 addr = (uint32)(pa - U5_PHYS_PCI_MEM);
#if SPARC_MACH_BUS == SPARC_BUS_SBUS
        if (addr >= 0xF1100000u && addr < 0xF1100020u) {
            uint32 zreg = addr & 0x0Fu;
            if (zreg == 2 || zreg == 6) sim_putchar((uint8)val);
            return TRUE;
        }
        if (addr >= 0xF1200000u && addr < 0xF1201FF8u) {
            nvram[addr - 0xF1200000u] = (uint8)val;
            return TRUE;
        }
#else
        if (addr >= U5_EBUS_BAR1_BASE && addr < U5_EBUS_BAR1_BASE + 0x01000000u) {
            uint32 eoff = addr - U5_EBUS_BAR1_BASE;
            if (eoff < 0x1FF8u) { nvram[eoff] = (uint8)val; return TRUE; }
            if (eoff >= 0x400000u && eoff < 0x400100u) { se_write(eoff - 0x400000u, (uint8)val); return TRUE; }
            if (eoff == 0x3062F8u || eoff == 0x3003F8u) { sim_putchar((uint8)val); return TRUE; }
        }
#endif
        return TRUE;
    }

    return FALSE;
}
