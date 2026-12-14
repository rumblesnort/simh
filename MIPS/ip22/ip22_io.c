/* ip22_io.c: SGI Indy / Indigo2 / Challenge S (IP22 / IP24) System I/O & ARCS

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
     [SGI-IP22]   Silicon Graphics, Inc., Indy / Indigo2 / Challenge S
                  (IP22 / IP24) Hardware Architecture & Technical Reference
     [SGI-MC]     Silicon Graphics, Inc., MC / IMC Specification (0x1FA00000)
     [SGI-HPC3]   Silicon Graphics, Inc., HPC3 Specification (0x1FB80000)
     [SGI-ARCS]   Silicon Graphics, Inc., ARCS Firmware Specification
     [DS1286]     Dallas Semiconductor DS1286 Watchdog Timekeeper Data Sheet
     [Z8530]      Zilog Z8530 / Z85C30 SCC Technical Manual
     [NETBSD-SGI] NetBSD 11.1/sgimips (ip22.c, imcreg.h, hpcreg.h, int2reg.h,
                  iocreg.h, arcbios.h) - factual register offsets, bitmasks,
                  and ARCS ABI verification only; no code copied
     [IRIX65]     SGI IRIX 6.5.22 (sashARCS) - black-box boot testing only
*/

#include "ip22_defs.h"
#include "sim_disk.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern UNIT cpu_unit;
extern DEVICE rz_dev;

/* ======================================================================
   1. IP22 / IP24 Hardware Model Profiles
   ====================================================================== */

const IP22_MODEL ip22_models[IP22_MOD_MAX] = {
    { "INDY-R4400", "SGI Indy R4400SC 200MHz (IP24 Guinness)", "SGI-IP22",
      MIPS_PRID_R4400, MIPS_FIR_R4400, 0x0004E463u, 200, 1024, 256,
      FALSE, FALSE, FALSE, 0x25u, 0x05u },
    { "INDY-R4600", "SGI Indy R4600SC 133MHz (IP24 Guinness)", "SGI-IP22",
      MIPS_PRID_R4600, MIPS_FIR_R4600, 0x0004E463u, 133, 512, 256,
      FALSE, FALSE, FALSE, 0x25u, 0x05u },
    { "INDY-R5000", "SGI Indy R5000SC 180MHz (IP24 Guinness)", "SGI-IP22",
      MIPS_PRID_R5000, MIPS_FIR_R5000, 0x0004E463u, 180, 512, 256,
      FALSE, FALSE, FALSE, 0x25u, 0x05u },
    { "INDY-R4000", "SGI Indy R4000SC 100MHz (IP24 Guinness)", "SGI-IP22",
      MIPS_PRID_R4000, MIPS_FIR_R4400, 0x0004E463u, 100, 1024, 256,
      FALSE, FALSE, FALSE, 0x25u, 0x05u },
    { "INDIGO2-R4400", "SGI Indigo2 R4400SC 250MHz (IP22 Fullhouse)", "SGI-IP22",
      MIPS_PRID_R4400, MIPS_FIR_R4400, 0x0004E463u, 250, 2048, 512,
      TRUE, FALSE, TRUE, 0x15u, 0x15u },
    { "INDIGO2-R4000", "SGI Indigo2 R4000SC 100MHz (IP22 Fullhouse)", "SGI-IP22",
      MIPS_PRID_R4000, MIPS_FIR_R4400, 0x0004E463u, 100, 1024, 512,
      TRUE, FALSE, TRUE, 0x15u, 0x15u },
    { "CHALLENGES-R4400", "SGI Challenge S R4400SC 200MHz (IP24 Server)", "SGI-IP22",
      MIPS_PRID_R4400, MIPS_FIR_R4400, 0x0004E463u, 200, 1024, 256,
      FALSE, TRUE, TRUE, 0x25u, 0x05u },
    { "CHALLENGES-R4600", "SGI Challenge S R4600SC 133MHz (IP24 Server)", "SGI-IP22",
      MIPS_PRID_R4600, MIPS_FIR_R4600, 0x0004E463u, 133, 512, 256,
      FALSE, TRUE, TRUE, 0x25u, 0x05u },
    { "CHALLENGES-R5000", "SGI Challenge S R5000SC 180MHz (IP24 Server)", "SGI-IP22",
      MIPS_PRID_R5000, MIPS_FIR_R5000, 0x0004E463u, 180, 512, 256,
      FALSE, TRUE, TRUE, 0x25u, 0x05u }
};

uint32 ip22_model_idx = IP22_MOD_INDY_R4400;

t_stat ip22_set_model(UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
    (void)uptr; (void)cptr; (void)desc;
    if (val >= 0 && val < IP22_MOD_MAX) {
        ip22_model_idx = (uint32)val;
        if (cpu_unit.capac > (t_addr)ip22_models[ip22_model_idx].max_ram_mb * 1024u * 1024u)
            cpu_unit.capac = (t_addr)ip22_models[ip22_model_idx].max_ram_mb * 1024u * 1024u;
    }
    return cpu_dev.reset(&cpu_dev);
}

t_stat ip22_show_model(FILE *st, UNIT *uptr, int32 val, CONST void *desc)
{
    (void)uptr; (void)val; (void)desc;
    fprintf(st, "model=%s (%s)",
            ip22_models[ip22_model_idx].name,
            ip22_models[ip22_model_idx].desc);
    return SCPE_OK;
}

void ip22_cpu_config_init(MIPS_CPU *c)
{
    const IP22_MODEL *m = &ip22_models[ip22_model_idx];
    c->is_r3000 = FALSE;
    c->cp0[CP0_PRID] = m->prid;
    c->cp0[CP0_CONFIG] = m->cp0_config;
    c->fir = m->fir;
}

/* ======================================================================
   2. Memory, ROM, IMC, INT2/INT3, IOC2, DS1286 State
   ====================================================================== */

static uint8 *ip22_ram = NULL;
static t_addr ip22_ram_size = 0;
static uint8 ip22_rom[IP22_ROM_SIZE];

static uint32 imc_cpuctrl0 = 0x00000000u;
static uint32 imc_cpuctrl1 = 0x00000010u;
static uint32 imc_gio64arb = 0x00000000u;
static uint32 imc_rpss_div = 0x00000100u;
static uint32 imc_rpss_t0 = 0;

static uint8 int_local0_stat = 0;
static uint8 int_local0_mask = 0;
static uint8 int_local1_stat = 0;
static uint8 int_local1_mask = 0;
static uint8 int_map_stat = 0;
static uint8 int_map_mask0 = 0;
static uint8 int_map_mask1 = 0;
static uint8 int_map_pol = 0;

static uint16 pit_count[3];
static uint16 pit_latch[3];
static uint8 pit_latched[3];
static uint8 pit_rw[3];
static uint8 pit_msb[3];

static uint8 ioc_write_reg = 0xFFu;
static uint8 ds1286_nvram[64];

static t_stat rom_reset(DEVICE *dptr);
static t_stat ip22_reset(DEVICE *dptr);

static UNIT rom_unit = { UDATA(NULL, UNIT_FIX, IP22_ROM_SIZE) };
static UNIT ip22_unit = { UDATA(NULL, UNIT_IDLE, 0) };

static const char *rom_description(DEVICE *dptr)
{
    (void)dptr;
    return "SGI IP22/IP24 512KB Clean-Room ARCS PROM, PA 0x1FC00000 (S/N IP22ARCS)";
}

static const char *ip22_description(DEVICE *dptr)
{
    (void)dptr;
    return "SGI IP22/IP24 IMC, HPC3, IOC2, INT2/INT3, DS1286 RTC (S/N IP22SYS1)";
}

DEVICE rom_dev = {
    "ROM", &rom_unit, NULL, NULL,
    1, 16, 19, 1, 16, 8,
    NULL, NULL, &rom_reset,
    NULL, NULL, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &rom_description
};

DEVICE ip22_dev = {
    "IP22", &ip22_unit, NULL, NULL,
    1, 16, 16, 4, 16, 32,
    NULL, NULL, &ip22_reset,
    NULL, NULL, NULL, NULL, 0, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &ip22_description
};

static t_uint64 be_load(const uint8 *buf, uint32 off, uint32 width)
{
    t_uint64 v = 0;
    uint32 i;
    for (i = 0; i < width; i++)
        v = (v << 8) | buf[off + i];
    return v;
}

static void be_store(uint8 *buf, uint32 off, uint32 width, t_uint64 val)
{
    uint32 i;
    for (i = 0; i < width; i++)
        buf[off + i] = (uint8)(val >> ((width - 1u - i) * 8u));
}

static void ram_be_store32(uint32 ram_off, uint32 val)
{
    if (ip22_ram != NULL && (t_addr)ram_off + 4u <= ip22_ram_size)
        be_store(ip22_ram, ram_off, 4, val);
}

static uint32 ram_be_load32(uint32 ram_off)
{
    if (ip22_ram != NULL && (t_addr)ram_off + 4u <= ip22_ram_size)
        return (uint32)be_load(ip22_ram, ram_off, 4);
    return 0;
}

static void ensure_ram(void)
{
    if (ip22_ram == NULL || ip22_ram_size != cpu_unit.capac) {
        free(ip22_ram);
        ip22_ram_size = cpu_unit.capac;
        ip22_ram = (uint8 *)calloc(1, (size_t)ip22_ram_size);
        mips_board_ram_set(ip22_ram, IP22_RAM_BASE, ip22_ram_size);
    }
}

uint8 *mips_ram_ptr(t_addr *ram_size)
{
    ensure_ram();
    if (ram_size != NULL)
        *ram_size = ip22_ram_size;
    return ip22_ram;
}

/* ======================================================================
   3. Interrupt Routing (INT2 / INT3)
   ====================================================================== */

static void ip22_update_irqs(void)
{
    if ((int_local0_stat & int_local0_mask) != 0)
        mips_irq_set(0, CAUSE_IP2);
    else
        mips_irq_clr(0, CAUSE_IP2);

    if ((int_local1_stat & int_local1_mask) != 0)
        mips_irq_set(0, CAUSE_IP3);
    else
        mips_irq_clr(0, CAUSE_IP3);

    if ((int_map_stat & (int_map_mask0 | int_map_mask1)) != 0)
        mips_irq_set(0, CAUSE_IP2);
}

void ip22_int_set_local0(uint8 bit)
{
    int_local0_stat |= bit;
    ip22_update_irqs();
}

void ip22_int_clr_local0(uint8 bit)
{
    int_local0_stat &= ~bit;
    ip22_update_irqs();
}

void ip22_int_set_map(uint8 bit)
{
    int_map_stat |= bit;
    ip22_update_irqs();
}

void ip22_int_clr_map(uint8 bit)
{
    int_map_stat &= ~bit;
    ip22_update_irqs();
}

void ioasic_irq_set(uint32 bit)
{
    (void)bit;
    ip22_int_set_map(INT2_MAP_SERIAL);
}

void ioasic_irq_clr(uint32 bit)
{
    (void)bit;
    ip22_int_clr_map(INT2_MAP_SERIAL);
}

t_bool ioasic_scc1_rx_dma_put(uint8 ch)
{
    (void)ch;
    return FALSE;
}

/* ======================================================================
   4. Clean-Room ARCS Firmware Engine (SPB, FVT, Components, Env, VH)
   ====================================================================== */

#define ARCS_SPB_VA         0x88001000u
#define ARCS_FVT_VA         0x88001800u
#define ARCS_PVT_VA         0x88001900u
#define ARCS_SYSID_VA       0x88001980u
#define ARCS_MEMDESC_VA     0x880019A0u
#define ARCS_COMP_VA        0x88001A00u
#define ARCS_STRINGS_VA     0x88001D00u
#define ARCS_SCRATCH_VA     0x88001E00u
#define ARCS_ARGV_VA        0x88001F00u
#define ARCS_TRAMP_BASE     0xBFC01000u

typedef struct {
    char name[32];
    char val[128];
} ARCS_ENV;

static ARCS_ENV arcs_env[16];
static uint32 arcs_env_count = 0;

typedef struct {
    t_bool open;
    uint32 unit;
    uint32 lbn_start;
    uint32 size;
    uint32 pos;
} ARCS_FD;

static ARCS_FD arcs_fds[16];
static uint32 arcs_boot_entry = 0;

static void arcs_setenv_c(const char *k, const char *v)
{
    uint32 i;
    for (i = 0; i < arcs_env_count; i++) {
        if (strcmp(arcs_env[i].name, k) == 0) {
            strncpy(arcs_env[i].val, v, sizeof(arcs_env[i].val) - 1);
            arcs_env[i].val[sizeof(arcs_env[i].val) - 1] = '\0';
            return;
        }
    }
    if (arcs_env_count < 16) {
        strncpy(arcs_env[arcs_env_count].name, k, 31);
        strncpy(arcs_env[arcs_env_count].val, v, 127);
        arcs_env_count++;
    }
}

static const char *arcs_getenv_c(const char *k)
{
    uint32 i;
    for (i = 0; i < arcs_env_count; i++) {
        if (strcmp(arcs_env[i].name, k) == 0)
            return arcs_env[i].val;
    }
    return NULL;
}

static void arcs_init_state(void)
{
    const IP22_MODEL *m = &ip22_models[ip22_model_idx];
    uint32 i;
    uint32 str_off = ARCS_STRINGS_VA - 0x88000000u;

    ensure_ram();
    memset(arcs_fds, 0, sizeof(arcs_fds));
    arcs_fds[0].open = TRUE; /* stdin */
    arcs_fds[1].open = TRUE; /* stdout */

    arcs_env_count = 0;
    arcs_setenv_c("SystemPartition", "scsi(0)disk(1)rdisk(0)partition(0)");
    arcs_setenv_c("OSLoadPartition", "scsi(0)disk(1)rdisk(0)partition(0)");
    arcs_setenv_c("OSLoader", "netbsd");
    arcs_setenv_c("OSLoadFilename", "/netbsd");
    arcs_setenv_c("ConsoleIn", "serial(0)");
    arcs_setenv_c("ConsoleOut", "serial(0)");
    arcs_setenv_c("nogfxkbd", "1");
    arcs_setenv_c("eaddr", "08:00:69:12:34:56");

    /* Populate ARCS SPB at 0x88001000 ([SGI-ARCS], [NETBSD-SGI] arcbios.h) */
    {
        uint32 spb = ARCS_SPB_VA - 0x88000000u;
        memset(ip22_ram + spb, 0, 0x800u);
        ram_be_store32(spb + 0x00u, 0x53435241u); /* Signature "ARCS" */
        ram_be_store32(spb + 0x04u, 0x00000038u); /* Length */
        be_store(ip22_ram, spb + 0x08u, 2, 1u);   /* Version */
        be_store(ip22_ram, spb + 0x0Au, 2, 10u);  /* Revision */
        ram_be_store32(spb + 0x1Cu, 37u * 4u);    /* FirmwareVectorLength */
        ram_be_store32(spb + 0x20u, ARCS_FVT_VA); /* FirmwareVector */
        ram_be_store32(spb + 0x24u, 16u * 4u);    /* PrivateVectorLength */
        ram_be_store32(spb + 0x28u, ARCS_PVT_VA); /* PrivateVector */
    }

    /* Populate 37-entry FirmwareVector table */
    for (i = 0; i < 40u; i++)
        ram_be_store32((ARCS_FVT_VA - 0x88000000u) + i * 4u, ARCS_TRAMP_BASE + i * 16u);

    /* Populate SystemId at ARCS_SYSID_VA */
    {
        uint32 sid = ARCS_SYSID_VA - 0x88000000u;
        memcpy(ip22_ram + sid, "SGI     IP22    ", 16);
    }

    /* Populate Component Tree: System -> CPU -> ICache -> DCache -> SCache */
    {
        uint32 sys = ARCS_COMP_VA - 0x88000000u;
        uint32 cpu = sys + 0x40u;
        uint32 ic  = sys + 0x80u;
        uint32 dc  = sys + 0xC0u;
        uint32 sc  = sys + 0x100u;
        size_t slen = strlen(m->arcs_sysid) + 1u;
        memcpy(ip22_ram + str_off, m->arcs_sysid, slen);
        /* SystemClass = 0 */
        ram_be_store32(sys + 0x00u, 0u);
        ram_be_store32(sys + 0x04u, 0u);
        ram_be_store32(sys + 0x1Cu, (uint32)slen);
        ram_be_store32(sys + 0x20u, ARCS_STRINGS_VA);
        /* CPU: ProcessorClass = 1, CentralProcessor = 1 */
        ram_be_store32(cpu + 0x00u, 1u);
        ram_be_store32(cpu + 0x04u, 1u);
        /* ICache: CacheClass = 2, PrimaryICache = 3, Key = 0x00020504 (16KB, 32B line) */
        ram_be_store32(ic + 0x00u, 2u);
        ram_be_store32(ic + 0x04u, 3u);
        ram_be_store32(ic + 0x10u, 0x00020504u);
        /* DCache: CacheClass = 2, PrimaryDCache = 4, Key = 0x00020504 (16KB, 32B line) */
        ram_be_store32(dc + 0x00u, 2u);
        ram_be_store32(dc + 0x04u, 4u);
        ram_be_store32(dc + 0x10u, 0x00020504u);
        /* SCache: CacheClass = 2, SecondaryCache = 5, Key = 0x0002050A (1MB) */
        ram_be_store32(sc + 0x00u, 2u);
        ram_be_store32(sc + 0x04u, 5u);
        ram_be_store32(sc + 0x10u, 0x0002050Au);
    }

    /* Populate SGI ARCS MemoryDescriptors (7=FirmwarePermanent, 3=FreeMemory) */
    {
        uint32 md = ARCS_MEMDESC_VA - 0x88000000u;
        ram_be_store32(md + 0x00u, 7u); /* FirmwarePermanent */
        ram_be_store32(md + 0x04u, 0x08000u);
        ram_be_store32(md + 0x08u, 0x00002u); /* 8 KB */

        ram_be_store32(md + 0x10u, 3u); /* FreeMemory */
        ram_be_store32(md + 0x14u, 0x08002u);
        ram_be_store32(md + 0x18u, (uint32)((ip22_ram_size >> 12) - 2u));
    }
}

static uint32 arcs_read_guest_str(uint32 va, char *out, uint32 max_len)
{
    uint32 pa = va & 0x1FFFFFFFu;
    uint32 i;
    for (i = 0; i + 1 < max_len; i++) {
        t_uint64 v = 0;
        mips_phys_read_debug(pa + i, 1, &v);
        out[i] = (char)(v & 0xFFu);
        if (out[i] == '\0')
            return i;
    }
    out[max_len - 1] = '\0';
    return max_len - 1;
}

static t_bool arcs_read_unit_bytes(UNIT *u, uint32 byte_off, uint8 *dst, uint32 len)
{
    uint32 done = 0;
    if (u == NULL || !(u->flags & UNIT_ATT))
        return FALSE;
    while (done < len) {
        uint8 sec[512];
        uint32 lbn = (byte_off + done) / 512u;
        uint32 in_sec = (byte_off + done) % 512u;
        uint32 chunk = 512u - in_sec;
        t_seccnt sects = 0;
        if (chunk > len - done)
            chunk = len - done;
        if (sim_disk_rdsect(u, (t_lba)lbn, sec, &sects, 1) != SCPE_OK || sects == 0)
            return FALSE;
        memcpy(dst + done, sec + in_sec, chunk);
        done += chunk;
    }
    return TRUE;
}

static t_bool arcs_open_vh_file(uint32 unit_id, const char *fname, uint32 *fd_out)
{
    UNIT *u = rz_dev.units + unit_id;
    uint8 vh[512];
    uint32 magic, i;

    if (unit_id >= 7 || !(u->flags & UNIT_ATT))
        return FALSE;

    if (!arcs_read_unit_bytes(u, 0, vh, 512))
        return FALSE;
    magic = (uint32)be_load(vh, 0, 4);
    if (magic != 0x0BE5A941u)
        return FALSE;

    for (i = 0; i < 15u; i++) {
        uint32 off = 72u + i * 16u;
        char entry[16];
        uint32 lbn, nbytes;
        memcpy(entry, vh + off, 8);
        entry[8] = '\0';
        lbn = (uint32)be_load(vh, off + 8u, 4);
        nbytes = (uint32)be_load(vh, off + 12u, 4);
        if (nbytes > 0 && strcmp(entry, fname) == 0) {
            uint32 fd;
            for (fd = 2; fd < 16u; fd++) {
                if (!arcs_fds[fd].open) {
                    arcs_fds[fd].open = TRUE;
                    arcs_fds[fd].unit = unit_id;
                    arcs_fds[fd].lbn_start = lbn;
                    arcs_fds[fd].size = nbytes;
                    arcs_fds[fd].pos = 0;
                    *fd_out = fd;
                    return TRUE;
                }
            }
        }
    }
    return FALSE;
}

static t_bool arcs_open_raw_part(uint32 unit_id, uint32 part_num, uint32 *fd_out)
{
    UNIT *u = rz_dev.units + unit_id;
    uint8 vh[512];
    uint32 magic, lbn = 0, nblocks = 0, fd;

    if (unit_id >= 7 || !(u->flags & UNIT_ATT) || part_num >= 16u)
        return FALSE;

    if (arcs_read_unit_bytes(u, 0, vh, 512)) {
        magic = (uint32)be_load(vh, 0, 4);
        if (magic == 0x0BE5A941u) {
            uint32 off = 312u + part_num * 12u;
            nblocks = (uint32)be_load(vh, off + 0u, 4);
            lbn = (uint32)be_load(vh, off + 4u, 4);
        }
    }
    if (nblocks == 0) {
        nblocks = (uint32)(u->capac);
        lbn = 0;
    }
    for (fd = 2; fd < 16u; fd++) {
        if (!arcs_fds[fd].open) {
            arcs_fds[fd].open = TRUE;
            arcs_fds[fd].unit = unit_id;
            arcs_fds[fd].lbn_start = lbn;
            arcs_fds[fd].size = nblocks * 512u;
            arcs_fds[fd].pos = 0;
            *fd_out = fd;
            return TRUE;
        }
    }
    return FALSE;
}

static void arcs_handle_fv_call(uint32 vec_idx)
{
    MIPS_CPU *c = &mips_cpu[0];
    uint32 a0 = (uint32)c->gpr[4];
    uint32 a1 = (uint32)c->gpr[5];
    uint32 a2 = (uint32)c->gpr[6];
    uint32 a3 = (uint32)c->gpr[7];
    uint32 ret = 0;

    switch (vec_idx) {
    case 3: /* Halt */
    case 4: /* PowerDown */
    case 5: /* Restart */
    case 6: /* Reboot */
    case 7: /* EnterInteractiveMode */
    case 8: /* ReturnFromMain */
        c->halted = TRUE;
        break;
    case 9: /* GetPeer */
        if (a0 == ARCS_COMP_VA + 0x80u) ret = ARCS_COMP_VA + 0xC0u;      /* ICache -> DCache */
        else if (a0 == ARCS_COMP_VA + 0xC0u) ret = ARCS_COMP_VA + 0x100u; /* DCache -> SCache */
        else ret = 0;
        break;
    case 10: /* GetChild */
        if (a0 == 0) ret = ARCS_COMP_VA;
        else if (a0 == ARCS_COMP_VA) ret = ARCS_COMP_VA + 0x40u;        /* System -> CPU */
        else if (a0 == ARCS_COMP_VA + 0x40u) ret = ARCS_COMP_VA + 0x80u;/* CPU -> ICache */
        else ret = 0;
        break;
    case 11: /* GetParent */
        if (a0 == ARCS_COMP_VA + 0x40u) ret = ARCS_COMP_VA;
        else if (a0 >= ARCS_COMP_VA + 0x80u && a0 <= ARCS_COMP_VA + 0x100u) ret = ARCS_COMP_VA + 0x40u;
        else ret = 0;
        break;
    case 17: /* GetSystemId */
        ret = ARCS_SYSID_VA;
        break;
    case 18: /* GetMemoryDescriptor */
        if (a0 == 0)
            ret = ARCS_MEMDESC_VA;
        else if (a0 == ARCS_MEMDESC_VA)
            ret = ARCS_MEMDESC_VA + 0x10u;
        else
            ret = 0;
        break;
    case 21: /* GetRelativeTime */
        ret = (sim_os_msec() - imc_rpss_t0) / 1000u;
        break;
    case 23: /* Open(path, mode, &fd) */
    {
        char path[128];
        uint32 fd = 0;
        arcs_read_guest_str(a0, path, sizeof(path));
        if (strstr(path, "serial") != NULL || strstr(path, "console") != NULL) {
            ret = 0;
            mips_phys_write_debug((a2 & 0x1FFFFFFFu), 4, (a1 == 0) ? 0u : 1u);
        } else {
            const char *slash = strrchr(path, '/');
            uint32 unit_id = 4;
            uint32 part_num = 0;
            const char *cd = strstr(path, "cdrom(");
            const char *dk = strstr(path, "disk(");
            const char *pt = strstr(path, "partition(");
            if (cd != NULL) unit_id = (uint32)atoi(cd + 6);
            else if (dk != NULL) unit_id = (uint32)atoi(dk + 5);
            if (pt != NULL) part_num = (uint32)atoi(pt + 10);
            if (slash != NULL && slash[1] != '\0') {
                if (arcs_open_vh_file(unit_id, slash + 1, &fd)) {
                    mips_phys_write_debug((a2 & 0x1FFFFFFFu), 4, fd);
                    ret = 0;
                } else {
                    ret = 2; /* ENOENT */
                }
            } else {
                if (arcs_open_raw_part(unit_id, part_num, &fd)) {
                    mips_phys_write_debug((a2 & 0x1FFFFFFFu), 4, fd);
                    ret = 0;
                } else {
                    ret = 2; /* ENOENT */
                }
            }
        }
        break;
    }
    case 24: /* Close */
        if (a0 >= 2 && a0 < 16)
            arcs_fds[a0].open = FALSE;
        ret = 0;
        break;
    case 25: /* Read */
    {
        uint32 i;
        if (a0 == 0) {
            int32 ch = sim_poll_kbd();
            uint32 cnt = 0;
            if (ch >= SCPE_KFLAG && a2 > 0) {
                mips_phys_write_debug((a1 & 0x1FFFFFFFu), 1, (uint8)(ch & 0xFFu));
                cnt = 1;
            }
            mips_phys_write_debug((a3 & 0x1FFFFFFFu), 4, cnt);
            ret = 0;
        } else if (a0 < 16 && arcs_fds[a0].open) {
            ARCS_FD *f = &arcs_fds[a0];
            UNIT *u = rz_dev.units + f->unit;
            uint32 rem = (f->pos < f->size) ? (f->size - f->pos) : 0;
            uint32 cnt = (a2 < rem) ? a2 : rem;
            if (cnt > 0) {
                uint8 *tmp = (uint8 *)malloc(cnt);
                if (tmp != NULL) {
                    if (arcs_read_unit_bytes(u, f->lbn_start * 512u + f->pos, tmp, cnt)) {
                        for (i = 0; i < cnt; i++)
                            mips_phys_write_debug((a1 & 0x1FFFFFFFu) + i, 1, tmp[i]);
                        mips_ifetch_invalidate_phys((a1 & 0x1FFFFFFFu), cnt);
                        f->pos += cnt;
                    } else {
                        cnt = 0;
                    }
                    free(tmp);
                } else {
                    cnt = 0;
                }
            }
            mips_phys_write_debug((a3 & 0x1FFFFFFFu), 4, cnt);
            ret = 0;
        } else {
            ret = 9; /* EBADF */
        }
        break;
    }
    case 26: /* GetReadStatus */
        ret = (a0 == 0) ? 11u : 0u; /* EAGAIN for console */
        break;
    case 27: /* Write */
    {
        uint32 i;
        if (a0 == 1 || a0 == 2) {
            for (i = 0; i < a2; i++) {
                t_uint64 v = 0;
                mips_phys_read_debug((a1 & 0x1FFFFFFFu) + i, 1, &v);
                sim_putchar((int)(v & 0xFFu));
            }
            mips_phys_write_debug((a3 & 0x1FFFFFFFu), 4, a2);
            ret = 0;
        } else {
            ret = 9;
        }
        break;
    }
    case 28: /* Seek(fd, &large_int_offset, mode) */
        if (a0 >= 2 && a0 < 16 && arcs_fds[a0].open) {
            t_uint64 lo = 0;
            mips_phys_read_debug((a1 & 0x1FFFFFFFu) + 4u, 4, &lo);
            if (a2 == 0)
                arcs_fds[a0].pos = (uint32)lo;
            else if (a2 == 1)
                arcs_fds[a0].pos += (uint32)lo;
            ret = 0;
        } else {
            ret = 9;
        }
        break;
    case 30: /* GetEnvironmentVariable */
    {
        char key[64];
        const char *val;
        arcs_read_guest_str(a0, key, sizeof(key));
        val = arcs_getenv_c(key);
        if (val != NULL) {
            uint32 s_va = ARCS_SCRATCH_VA;
            size_t len = strlen(val) + 1u;
            memcpy(ip22_ram + (s_va - 0x88000000u), val, len);
            ret = s_va;
        } else {
            ret = 0;
        }
        break;
    }
    case 31: /* SetEnvironmentVariable */
    {
        char key[64], val[128];
        arcs_read_guest_str(a0, key, sizeof(key));
        arcs_read_guest_str(a1, val, sizeof(val));
        arcs_setenv_c(key, val);
        ret = 0;
        break;
    }
    case 32: /* GetFileInformation(fd, &info) */
        if (a0 >= 2 && a0 < 16 && arcs_fds[a0].open) {
            uint32 pa = a1 & 0x1FFFFFFFu;
            mips_phys_write_debug(pa + 0u, 4, 0u);
            mips_phys_write_debug(pa + 4u, 4, 0u);
            mips_phys_write_debug(pa + 8u, 4, 0u);
            mips_phys_write_debug(pa + 12u, 4, arcs_fds[a0].size);
            mips_phys_write_debug(pa + 16u, 4, 0u);
            mips_phys_write_debug(pa + 20u, 4, arcs_fds[a0].pos);
            ret = 0;
        } else {
            ret = 9;
        }
        break;
    case 34: /* FlushAllCaches */
        mips_ifetch_invalidate_all();
        ret = 0;
        break;
    default:
        ret = 0;
        break;
    }
    c->gpr[2] = SEXT32(ret);
}

static void arcs_puts(const char *s)
{
    while (*s) {
        if (*s == '\n')
            sim_putchar('\r');
        sim_putchar(*s++);
    }
}

static t_bool arcs_boot_vh(uint32 unit_id, const char *fname, const char *arg1)
{
    uint32 fd = 0;
    UNIT *u;
    uint8 *buf;
    uint32 sz, entry = 0;

    if (!arcs_open_vh_file(unit_id, fname, &fd))
        return FALSE;

    u = rz_dev.units + arcs_fds[fd].unit;
    sz = arcs_fds[fd].size;
    buf = (uint8 *)malloc(sz);
    if (buf == NULL) {
        arcs_fds[fd].open = FALSE;
        return FALSE;
    }
    if (!arcs_read_unit_bytes(u, arcs_fds[fd].lbn_start * 512u, buf, sz)) {
        free(buf);
        arcs_fds[fd].open = FALSE;
        return FALSE;
    }
    arcs_fds[fd].open = FALSE;

    /* ELF32 Big-Endian */
    if (sz >= 52 && buf[0] == 0x7Fu && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F' && buf[4] == 1 && buf[5] == 2) {
        uint32 e_phoff = (uint32)be_load(buf, 28, 4);
        uint16 e_phentsize = (uint16)be_load(buf, 42, 2);
        uint16 e_phnum = (uint16)be_load(buf, 44, 2);
        uint16 i;
        entry = (uint32)be_load(buf, 24, 4);
        for (i = 0; i < e_phnum; i++) {
            uint32 off = e_phoff + (uint32)i * e_phentsize;
            uint32 p_type = (uint32)be_load(buf, off + 0, 4);
            uint32 p_offset = (uint32)be_load(buf, off + 4, 4);
            uint32 p_vaddr = (uint32)be_load(buf, off + 8, 4);
            uint32 p_filesz = (uint32)be_load(buf, off + 16, 4);
            uint32 p_memsz = (uint32)be_load(buf, off + 20, 4);
            uint32 pa, j;
            if (p_type != 1 || p_memsz == 0)
                continue;
            pa = p_vaddr & 0x1FFFFFFFu;
            for (j = 0; j < p_filesz && p_offset + j < sz; j++)
                mips_phys_write_debug(pa + j, 1, buf[p_offset + j]);
            for (; j < p_memsz; j++)
                mips_phys_write_debug(pa + j, 1, 0);
            mips_ifetch_invalidate_phys(pa, p_memsz);
        }
    } else if (sz >= 76 && be_load(buf, 0, 2) == 0x0160u) {
        uint16 nscns = (uint16)be_load(buf, 2, 2);
        uint16 opthdr = (uint16)be_load(buf, 16, 2);
        uint16 i;
        entry = (uint32)be_load(buf, 36, 4);
        for (i = 0; i < nscns; i++) {
            uint32 off = 20u + opthdr + (uint32)i * 40u;
            uint32 s_vaddr = (uint32)be_load(buf, off + 12, 4);
            uint32 s_size = (uint32)be_load(buf, off + 16, 4);
            uint32 s_scnptr = (uint32)be_load(buf, off + 20, 4);
            uint32 pa = s_vaddr & 0x1FFFFFFFu;
            uint32 j;
            if (s_size == 0)
                continue;
            for (j = 0; j < s_size; j++)
                mips_phys_write_debug(pa + j, 1, (s_scnptr != 0 && s_scnptr + j < sz) ? buf[s_scnptr + j] : 0);
            mips_ifetch_invalidate_phys(pa, s_size);
        }
    } else {
        free(buf);
        return FALSE;
    }

    free(buf);
    {
        MIPS_CPU *c = &mips_cpu[0];
        uint32 argv_va = ARCS_ARGV_VA;
        uint32 envp_va = ARCS_ARGV_VA + 0x20u;
        uint32 str_va  = ARCS_ARGV_VA + 0x40u;
        char part[64];
        snprintf(part, sizeof(part), "scsi(0)cdrom(%u)rdisk(0)partition(0)", unit_id);
        arcs_setenv_c("OSLoadPartition", part);
        arcs_setenv_c("OSLoadFilename", "ip2x");
        memcpy(ip22_ram + (str_va - 0x88000000u), fname, strlen(fname) + 1u);
        ram_be_store32(argv_va - 0x88000000u, str_va);
        ram_be_store32((argv_va - 0x88000000u) + 4u, 0u);
        ram_be_store32(envp_va - 0x88000000u, 0u);
        (void)arg1;
        c->gpr[4] = 1;
        c->gpr[5] = SEXT32(argv_va);
        c->gpr[6] = SEXT32(envp_va);
        c->gpr[29] = SEXT32(0x88000000u + (uint32)ip22_ram_size - 0x4000u);
        arcs_boot_entry = entry;
    }
    return TRUE;
}

static void arcs_exec_cmd(uint32 line_va)
{
    char line[128];
    arcs_boot_entry = 0;
    arcs_read_guest_str(line_va, line, sizeof(line));
    if (line[0] == '\0')
        return;

    if (strcmp(line, "hinv") == 0) {
        const IP22_MODEL *m = &ip22_models[ip22_model_idx];
        char msg[256];
        snprintf(msg, sizeof(msg),
                 "System: %s\nMemory size: %u Mbytes\n",
                 m->desc, (uint32)(ip22_ram_size >> 20));
        arcs_puts(msg);
    } else if (strcmp(line, "printenv") == 0) {
        uint32 i;
        for (i = 0; i < arcs_env_count; i++) {
            char msg[192];
            snprintf(msg, sizeof(msg), "%s=%s\n", arcs_env[i].name, arcs_env[i].val);
            arcs_puts(msg);
        }
    } else if (strncmp(line, "setenv ", 7) == 0) {
        char *sp = strchr(line + 7, ' ');
        if (sp != NULL) {
            *sp = '\0';
            arcs_setenv_c(line + 7, sp + 1);
        }
    } else if (strcmp(line, "halt") == 0) {
        mips_cpu[0].halted = TRUE;
    } else if (strncmp(line, "boot", 4) == 0) {
        const char *arg = line + 4;
        while (*arg == ' ') arg++;
        if (*arg == '\0') {
            if (!arcs_boot_vh(4, "ip2xboot", NULL) &&
                !arcs_boot_vh(1, "ip2xboot", NULL) &&
                !arcs_boot_vh(4, "sashARCS", NULL)) {
                arcs_puts("Unable to boot: no ip2xboot or sashARCS found in volume header\n");
            }
        } else {
            const char *slash = strrchr(arg, '/');
            const char *fname = slash ? slash + 1 : arg;
            uint32 unit_id = 4;
            const char *cd = strstr(arg, "cdrom(");
            const char *dk = strstr(arg, "disk(");
            if (cd != NULL) unit_id = (uint32)atoi(cd + 6);
            else if (dk != NULL) unit_id = (uint32)atoi(dk + 5);
            if (!arcs_boot_vh(unit_id, fname, NULL))
                arcs_puts("Boot failed\n");
        }
    } else {
        arcs_puts("Commands: boot [path], hinv, printenv, setenv <k> <v>, halt\n");
    }
}

/* ======================================================================
   5. Physical Bus Read / Write
   ====================================================================== */

static t_bool ip22_phys_rw(t_uint64 pa, uint32 width, t_uint64 *val, t_bool is_write)
{
    const IP22_MODEL *m = &ip22_models[ip22_model_idx];

    /* Main RAM at 0x08000000 */
    if (pa >= IP22_RAM_BASE && pa + width <= IP22_RAM_BASE + ip22_ram_size) {
        uint32 off = (uint32)(pa - IP22_RAM_BASE);
        if (is_write) {
            be_store(ip22_ram, off, width, *val);
            mips_ifetch_invalidate_phys(pa, width);
        } else {
            *val = be_load(ip22_ram, off, width);
        }
        return TRUE;
    }

    /* MC Low-Memory Alias: 0x00000000..0x0007FFFF -> RAM[0..512KB] */
    if (pa + width <= IP22_LOW_ALIAS_SIZE && ip22_ram != NULL) {
        uint32 off = (uint32)pa;
        if (is_write) {
            be_store(ip22_ram, off, width, *val);
            mips_ifetch_invalidate_phys(IP22_RAM_BASE + off, width);
        } else {
            *val = be_load(ip22_ram, off, width);
        }
        return TRUE;
    }

    /* Boot PROM: 0x1FC00000..0x1FC7FFFF */
    if (pa >= IP22_PHYS_ROM_BASE && pa + width <= IP22_PHYS_ROM_END) {
        uint32 off = (uint32)(pa - IP22_PHYS_ROM_BASE);
        if (is_write)
            be_store(ip22_rom, off, width, *val);
        else
            *val = be_load(ip22_rom, off, width);
        return TRUE;
    }

    /* IMC: 0x1FA00000..0x1FA01FFF */
    if (pa >= IP22_PHYS_IMC_BASE && pa < IP22_PHYS_IMC_END) {
        uint32 off = (uint32)(pa - IP22_PHYS_IMC_BASE);
        if (is_write) {
            switch (off) {
            case IMC_CPUCTRL0: imc_cpuctrl0 = (uint32)*val; break;
            case IMC_CPUCTRL1: imc_cpuctrl1 = (uint32)*val; break;
            case IMC_GIO64ARB: imc_gio64arb = (uint32)*val; break;
            case IMC_RPSS_DIV: imc_rpss_div = (uint32)*val; break;
            default: break;
            }
        } else {
            uint32 v = 0;
            switch (off) {
            case IMC_CPUCTRL0: v = imc_cpuctrl0; break;
            case IMC_CPUCTRL1: v = imc_cpuctrl1; break;
            case IMC_SYSID:    v = m->imc_sysid; break;
            case IMC_RPSS_DIV: v = imc_rpss_div; break;
            case IMC_GIO64ARB: v = imc_gio64arb; break;
            case IMC_MEMCFG0:
            {
                uint32 mb = (uint32)(ip22_ram_size >> 20);
                uint32 units = (mb > 256u) ? 256u : mb;
                uint32 sz_code = (units / 4u) - 1u;
                v = 0x2000u | (sz_code & 0x3Fu); /* Bank 0 valid, base 0x08000000 */
                break;
            }
            case IMC_MEMCFG1:
                v = 0;
                break;
            case IMC_RPSS:
                v = (sim_os_msec() - imc_rpss_t0) * 10000u;
                break;
            default: break;
            }
            *val = v;
        }
        return TRUE;
    }

    /* Clean-room ARCS Doorbell */
    if (pa >= IP22_PHYS_ARCS_DOORBELL && pa < IP22_PHYS_ARCS_DOORBELL + 0x10u) {
        if (is_write) {
            uint32 off = (uint32)(pa - IP22_PHYS_ARCS_DOORBELL);
            if (off == 0x00u)
                arcs_init_state();
            else if (off == 0x04u)
                arcs_handle_fv_call((uint32)*val);
            else if (off == 0x08u)
                arcs_exec_cmd((uint32)*val);
        } else {
            uint32 off = (uint32)(pa - IP22_PHYS_ARCS_DOORBELL);
            if (off == 0x08u) {
                *val = arcs_boot_entry;
                arcs_boot_entry = 0;
            } else {
                *val = 0;
            }
        }
        return TRUE;
    }

    /* HPC3 SCSI0/1 DMA */
    if (pa >= IP22_PHYS_SCSI0_DMA && pa < IP22_PHYS_SCSI0_DMA + 0x2000u) {
        uint32 off = (uint32)(pa - IP22_PHYS_SCSI0_DMA);
        if (is_write) ip22_wdsc_dma_write(0, off, (uint32)*val);
        else *val = ip22_wdsc_dma_read(0, off);
        return TRUE;
    }
    if (pa >= IP22_PHYS_SCSI1_DMA && pa < IP22_PHYS_SCSI1_DMA + 0x2000u) {
        uint32 off = (uint32)(pa - IP22_PHYS_SCSI1_DMA);
        if (is_write) ip22_wdsc_dma_write(1, off, (uint32)*val);
        else *val = ip22_wdsc_dma_read(1, off);
        return TRUE;
    }

    /* HPC3 Ethernet DMA */
    if (pa >= IP22_PHYS_ENET_DMA && pa < IP22_PHYS_ENET_DMA + 0x2000u) {
        uint32 off = (uint32)(pa - IP22_PHYS_ENET_DMA);
        if (is_write) ip22_sq_dma_write(off, (uint32)*val);
        else *val = ip22_sq_dma_read(off);
        return TRUE;
    }

    /* WD33C93B SCSI0/1 PIO */
    if (pa >= IP22_PHYS_SCSI0_PIO && pa < IP22_PHYS_SCSI0_PIO + 0x100u) {
        uint32 off = (uint32)(pa - IP22_PHYS_SCSI0_PIO);
        if (is_write) ip22_wdsc_pio_write(0, off, (uint32)*val);
        else *val = ip22_wdsc_pio_read(0, off);
        return TRUE;
    }
    if (pa >= IP22_PHYS_SCSI1_PIO && pa < IP22_PHYS_SCSI1_PIO + 0x100u) {
        uint32 off = (uint32)(pa - IP22_PHYS_SCSI1_PIO);
        if (is_write) ip22_wdsc_pio_write(1, off, (uint32)*val);
        else *val = ip22_wdsc_pio_read(1, off);
        return TRUE;
    }

    /* SEEQ 8003 Ethernet PIO */
    if (pa >= IP22_PHYS_ENET_PIO && pa < IP22_PHYS_ENET_PIO + 0x100u) {
        uint32 off = (uint32)(pa - IP22_PHYS_ENET_PIO);
        if (is_write) ip22_sq_pio_write(off, (uint32)*val);
        else *val = ip22_sq_pio_read(off);
        return TRUE;
    }

    /* Z8530 SCC at 0x1FBD9830 (Ch B = +0x03/+0x07, Ch A = +0x0B/+0x0F) */
    if (pa >= IP22_PHYS_SCC_BASE && pa < IP22_PHYS_SCC_BASE + 0x10u) {
        uint32 off = (uint32)(pa - IP22_PHYS_SCC_BASE);
        uint32 scc_off = (off & 0x0Cu) | 1u;
        if (is_write) mips_scc_write(0, scc_off, (uint32)*val);
        else *val = mips_scc_read(0, scc_off);
        return TRUE;
    }

    /* INT2 (0x1FBD9000) / INT3 (0x1FBD9880) */
    if ((m->is_fullhouse && pa >= IP22_PHYS_INT2_BASE && pa < IP22_PHYS_INT2_BASE + 0x40u) ||
        (!m->is_fullhouse && pa >= IP22_PHYS_INT3_BASE && pa < IP22_PHYS_INT3_BASE + 0x40u)) {
        uint32 base = m->is_fullhouse ? (uint32)IP22_PHYS_INT2_BASE : (uint32)IP22_PHYS_INT3_BASE;
        uint32 off = (uint32)(pa - base);
        if (is_write) {
            uint8 v = (uint8)(*val & 0xFFu);
            switch (off) {
            case INT2_LOCAL0_MASK:  int_local0_mask = v; ip22_update_irqs(); break;
            case INT2_LOCAL1_MASK:  int_local1_mask = v; ip22_update_irqs(); break;
            case INT2_MAP_MASK0:    int_map_mask0 = v; ip22_update_irqs(); break;
            case INT2_MAP_MASK1:    int_map_mask1 = v; ip22_update_irqs(); break;
            case INT2_MAP_POL:      int_map_pol = v; break;
            case INT2_TIMER_CLEAR:
                if (v & 1u) mips_irq_clr(0, CAUSE_IP4);
                if (v & 2u) mips_irq_clr(0, CAUSE_IP5);
                break;
            case INT2_TIMER_0:
            case INT2_TIMER_1:
            case INT2_TIMER_2:
            {
                uint32 ch = (off - INT2_TIMER_0) >> 2;
                if (pit_rw[ch] == 3u) {
                    if (!pit_msb[ch]) pit_count[ch] = (pit_count[ch] & 0xFF00u) | v;
                    else pit_count[ch] = (pit_count[ch] & 0x00FFu) | ((uint16)v << 8);
                    pit_msb[ch] ^= 1u;
                }
                break;
            }
            case INT2_TIMER_CONTROL:
            {
                uint32 ch = (v >> 6) & 3u;
                uint32 rw = (v >> 4) & 3u;
                if (ch < 3u) {
                    if (rw == 0u) {
                        pit_latch[ch] = pit_count[ch];
                        pit_latched[ch] = 1u;
                    } else {
                        pit_rw[ch] = (uint8)rw;
                        pit_msb[ch] = 0;
                    }
                }
                break;
            }
            default: break;
            }
        } else {
            uint8 v = 0;
            switch (off) {
            case INT2_LOCAL0_STATUS: v = int_local0_stat; break;
            case INT2_LOCAL0_MASK:   v = int_local0_mask; break;
            case INT2_LOCAL1_STATUS: v = int_local1_stat; break;
            case INT2_LOCAL1_MASK:   v = int_local1_mask; break;
            case INT2_MAP_STATUS:    v = int_map_stat; break;
            case INT2_MAP_MASK0:     v = int_map_mask0; break;
            case INT2_MAP_MASK1:     v = int_map_mask1; break;
            case INT2_MAP_POL:       v = int_map_pol; break;
            case INT2_TIMER_0:
            case INT2_TIMER_1:
            case INT2_TIMER_2:
            {
                uint32 ch = (off - INT2_TIMER_0) >> 2;
                uint16 cur = pit_latched[ch] ? pit_latch[ch] : pit_count[ch];
                if (!pit_msb[ch]) v = (uint8)(cur & 0xFFu);
                else {
                    v = (uint8)(cur >> 8);
                    pit_latched[ch] = 0;
                }
                pit_msb[ch] ^= 1u;
                if (pit_count[ch] > 0) pit_count[ch]--;
                break;
            }
            default: break;
            }
            *val = v;
        }
        return TRUE;
    }

    /* IOC2 (0x1FBD9800..0x1FBD987F) */
    if (pa >= IP22_PHYS_IOC2_BASE && pa < IP22_PHYS_INT3_BASE) {
        uint32 off = (uint32)(pa - IP22_PHYS_IOC2_BASE);
        if (is_write) {
            if (off == 0x73u)
                ioc_write_reg = (uint8)(*val & 0xFFu);
        } else {
            if (off == 0x5Bu) *val = m->ioc_sysid;
            else if (off == 0x73u) *val = ioc_write_reg;
            else *val = 0;
        }
        return TRUE;
    }

    /* DS1286 RTC (0x1FBE0000) */
    if (pa >= IP22_PHYS_RTC_BASE && pa < IP22_PHYS_RTC_BASE + 0x100u) {
        uint32 reg = (uint32)((pa - IP22_PHYS_RTC_BASE) >> 2) & 0x3Fu;
        if (is_write) {
            ds1286_nvram[reg] = (uint8)(*val & 0xFFu);
        } else {
            time_t now = time(NULL);
            struct tm *tm = gmtime(&now);
            uint8 v = ds1286_nvram[reg];
            if (tm != NULL) {
                switch (reg) {
                case 0x01u: v = (uint8)(((tm->tm_sec / 10) << 4) | (tm->tm_sec % 10)); break;
                case 0x02u: v = (uint8)(((tm->tm_min / 10) << 4) | (tm->tm_min % 10)); break;
                case 0x04u: v = (uint8)(((tm->tm_hour / 10) << 4) | (tm->tm_hour % 10)); break;
                case 0x06u: v = (uint8)(tm->tm_wday + 1); break;
                case 0x08u: v = (uint8)(((tm->tm_mday / 10) << 4) | (tm->tm_mday % 10)); break;
                case 0x09u: v = (uint8)((((tm->tm_mon + 1) / 10) << 4) | ((tm->tm_mon + 1) % 10)); break;
                case 0x0Au:
                {
                    int y = tm->tm_year % 100;
                    v = (uint8)(((y / 10) << 4) | (y % 10));
                    break;
                }
                default: break;
                }
            }
            *val = v;
        }
        return TRUE;
    }

    if (!is_write)
        *val = 0;
    return TRUE;
}

t_bool mips_phys_read(t_uint64 pa, uint32 width, t_uint64 *val)
{
    return ip22_phys_rw(pa, width, val, FALSE);
}

t_bool mips_phys_write(t_uint64 pa, uint32 width, t_uint64 val)
{
    return ip22_phys_rw(pa, width, &val, TRUE);
}

void mips_phys_read_debug(t_uint64 pa, uint32 width, t_uint64 *val)
{
    ip22_phys_rw(pa, width, val, FALSE);
}

void mips_phys_write_debug(t_uint64 pa, uint32 width, t_uint64 val)
{
    ip22_phys_rw(pa, width, &val, TRUE);
}

static t_stat rom_reset(DEVICE *dptr)
{
    (void)dptr;
    ensure_ram();
    return SCPE_OK;
}

static t_stat ip22_reset(DEVICE *dptr)
{
    (void)dptr;
    ensure_ram();
    int_local0_stat = 0;
    int_local0_mask = 0;
    int_local1_stat = 0;
    int_local1_mask = 0;
    int_map_stat = 0;
    int_map_mask0 = 0;
    int_map_mask1 = 0;
    imc_rpss_t0 = sim_os_msec();
    memset(pit_count, 0xFF, sizeof(pit_count));
    return SCPE_OK;
}
