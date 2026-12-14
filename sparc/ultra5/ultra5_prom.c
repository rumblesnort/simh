/* ultra5_prom.c: Clean-room IEEE 1275 Open Firmware PROM & UFS/ELF Bootloader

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
     [IEEE1275] IEEE Std 1275-1994 Standard for Boot Firmware
     [OBP3]     OpenBoot 3.x Command Reference Manual (Sun Part Nos. 802-3242 / 802-5837)
     [US2I]     UltraSPARC-IIi User's Manual (Sun Microsystems, Part No. 805-0087-01)
*/

#include "ultra5_defs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OF_MAX_NODES    32
#define OF_MAX_PROPS    16
#define OF_MAX_IHANDLES 32

#define OF_IH_BASE      0xE0000000u
#define OF_IH_STDIN     0xE0000001u
#define OF_IH_STDOUT    0xE0000002u
#define OF_IH_MEMORY    0xE0000003u
#define OF_IH_MMU       0xE0000004u
#define OF_IH_DYN_START 5

typedef struct {
    char   name[32];
    uint8  data[128];
    uint32 len;
} OF_PROP;

typedef struct {
    uint32  phandle;
    uint32  parent;
    uint32  child;
    uint32  peer;
    char    name[48];
    char    path[128];
    OF_PROP props[OF_MAX_PROPS];
    uint32  nprops;
} OF_NODE;

typedef struct {
    t_bool   used;
    uint32   phandle;
    int      ide_unit;
    t_uint64 part_offset;
    t_uint64 seek_pos;
    char     path[128];
} OF_IHANDLE;

static OF_NODE of_nodes[OF_MAX_NODES];
static uint32  of_nnodes = 0;
static OF_IHANDLE of_ihandles[OF_MAX_IHANDLES];
static t_bool  of_initialized = FALSE;
static t_uint64 of_claim_next = 0x01000000ULL;
static uint32  of_chosen_id = 0;
static uint32  of_stdout_ph = 0;
static uint32  of_mem_ph = 0;
static uint32  of_vmem_ph = 0;
static uint32  of_cd_ph = 0;
static uint32  of_disk_ph = 0;
static uint32  of_unknown_log_cnt = 0;

static uint16 be16(const uint8 *p)
{
    return (uint16)(((uint16)p[0] << 8) | p[1]);
}

static uint32 be32(const uint8 *p)
{
    return ((uint32)p[0] << 24) | ((uint32)p[1] << 16) | ((uint32)p[2] << 8) | p[3];
}

static t_uint64 be64(const uint8 *p)
{
    return ((t_uint64)be32(p) << 32) | be32(p + 4);
}

static uint32 of_add_node(uint32 parent, const char *name, const char *path)
{
    uint32 id = of_nnodes++;
    OF_NODE *n = &of_nodes[id];
    memset(n, 0, sizeof(*n));
    n->phandle = 0xF0000000u + id;
    n->parent = parent ? of_nodes[parent].phandle : 0;
    snprintf(n->name, sizeof(n->name), "%s", name);
    snprintf(n->path, sizeof(n->path), "%s", path);
    if (parent != 0 || id != 0) {
        if (of_nodes[parent].child == 0) {
            of_nodes[parent].child = n->phandle;
        } else {
            uint32 cur = of_nodes[parent].child - 0xF0000000u;
            while (of_nodes[cur].peer != 0)
                cur = of_nodes[cur].peer - 0xF0000000u;
            of_nodes[cur].peer = n->phandle;
        }
    }
    return id;
}

static void of_set_prop(uint32 node_id, const char *name, const void *data, uint32 len)
{
    OF_NODE *n = &of_nodes[node_id];
    uint32 i;
    if (len > 128) len = 128;
    for (i = 0; i < n->nprops; i++) {
        if (strcmp(n->props[i].name, name) == 0) {
            if (len > 0 && data) memcpy(n->props[i].data, data, len);
            n->props[i].len = len;
            return;
        }
    }
    if (n->nprops < OF_MAX_PROPS) {
        OF_PROP *p = &n->props[n->nprops++];
        snprintf(p->name, sizeof(p->name), "%s", name);
        if (len > 0 && data) memcpy(p->data, data, len);
        p->len = len;
    }
}

static void of_set_str(uint32 node_id, const char *name, const char *val)
{
    of_set_prop(node_id, name, val, (uint32)strlen(val) + 1u);
}

static void of_set_u32(uint32 node_id, const char *name, uint32 val)
{
    uint8 b[4];
    b[0] = (uint8)(val >> 24); b[1] = (uint8)(val >> 16);
    b[2] = (uint8)(val >> 8);  b[3] = (uint8)val;
    of_set_prop(node_id, name, b, 4);
}

static void of_build_tree(void)
{
    uint32 root, cpu_n, mem_n, vmem_n, chosen_n, aliases_n, opts_n, oprom_n;

    of_nnodes = 0;
    memset(of_ihandles, 0, sizeof(of_ihandles));

    root = of_add_node(0, SPARC_MACH_OFW_NAME, "/");
    of_set_str(root, "name", SPARC_MACH_OFW_NAME);
    of_set_str(root, "compatible", SPARC_MACH_OFW_NAME);
    of_set_str(root, "model", SPARC_MACH_OFW_MODEL);
    of_set_str(root, "device_type", "upa");
    of_set_u32(root, "#address-cells", 2);
    of_set_u32(root, "#size-cells", 2);
    of_set_u32(root, "clock-frequency", SPARC_MACH_CLOCK_HZ);

    cpu_n = of_add_node(root, SPARC_MACH_CPU_NAME, "/" SPARC_MACH_CPU_NAME);
    of_set_str(cpu_n, "name", SPARC_MACH_CPU_NAME);
    of_set_str(cpu_n, "device_type", "cpu");
    of_set_u32(cpu_n, "upa-portid", 0);
    of_set_u32(cpu_n, "clock-frequency", SPARC_MACH_CLOCK_HZ);

    mem_n = of_add_node(root, "memory", "/memory");
    of_mem_ph = of_nodes[mem_n].phandle;
    of_set_str(mem_n, "name", "memory");
    of_set_str(mem_n, "device_type", "memory");
    {
        uint32 reg[4] = { 0, 0, 0, (uint32)sparc_mem_size };
        uint8 b[16];
        int i;
        for (i = 0; i < 4; i++) {
            b[i*4+0] = (uint8)(reg[i] >> 24); b[i*4+1] = (uint8)(reg[i] >> 16);
            b[i*4+2] = (uint8)(reg[i] >> 8);  b[i*4+3] = (uint8)reg[i];
        }
        of_set_prop(mem_n, "reg", b, 16);
        of_set_prop(mem_n, "available", b, 16);
    }

    vmem_n = of_add_node(root, "virtual-memory", "/virtual-memory");
    of_vmem_ph = of_nodes[vmem_n].phandle;
    of_set_str(vmem_n, "name", "virtual-memory");

    chosen_n = of_add_node(root, "chosen", "/chosen");
    of_chosen_id = chosen_n;
    of_set_str(chosen_n, "name", "chosen");
    of_set_str(chosen_n, "bootargs", "");
    of_set_u32(chosen_n, "stdin", OF_IH_STDIN);
    of_set_u32(chosen_n, "stdout", OF_IH_STDOUT);
    of_set_u32(chosen_n, "memory", OF_IH_MEMORY);
    of_set_u32(chosen_n, "mmu", OF_IH_MMU);

    aliases_n = of_add_node(root, "aliases", "/aliases");
    of_set_str(aliases_n, "name", "aliases");

    opts_n = of_add_node(root, "options", "/options");
    of_set_str(opts_n, "name", "options");
    of_set_str(opts_n, "input-device", "ttya");
    of_set_str(opts_n, "output-device", "ttya");
    of_set_str(opts_n, "boot-device", "disk net");

    oprom_n = of_add_node(root, "openprom", "/openprom");
    of_set_str(oprom_n, "name", "openprom");
    of_set_str(oprom_n, "model", "SUNW,3.11");
    of_set_prop(oprom_n, "aligned-allocator", NULL, 0);

#if SPARC_MACH_BUS == SPARC_BUS_SBUS
    {
        uint32 sbus_n, zs_n, eeprom_n, scsi_n, sd_n, net_n;
        sbus_n = of_add_node(root, "sbus", "/sbus@1f,0");
        of_set_str(sbus_n, "name", "sbus");
        of_set_str(sbus_n, "device_type", "sbus");

        zs_n = of_add_node(sbus_n, "zs", "/sbus@1f,0/zs@f,1100000");
        of_stdout_ph = of_nodes[zs_n].phandle;
        of_set_str(zs_n, "name", "zs");
        of_set_str(zs_n, "device_type", "serial");

        eeprom_n = of_add_node(sbus_n, "eeprom", "/sbus@1f,0/eeprom@f,1200000");
        of_set_str(eeprom_n, "name", "eeprom");

#if SPARC_MACH_HAS_FAS
        scsi_n = of_add_node(sbus_n, "SUNW,fas", "/sbus@1f,0/SUNW,fas@e,8800000");
        of_set_str(scsi_n, "name", "SUNW,fas");
        sd_n = of_add_node(scsi_n, "sd", "/sbus@1f,0/SUNW,fas@e,8800000/sd");
        of_set_str(chosen_n, "bootpath", "/sbus@1f,0/SUNW,fas@e,8800000/sd@6,0:f");
        of_set_str(aliases_n, "disk", "/sbus@1f,0/SUNW,fas@e,8800000/sd@0,0");
        of_set_str(aliases_n, "cdrom", "/sbus@1f,0/SUNW,fas@e,8800000/sd@6,0:f");
#else
        scsi_n = of_add_node(sbus_n, "SUNW,esp", "/sbus@1f,0/SUNW,esp@e,8800000");
        of_set_str(scsi_n, "name", "SUNW,esp");
        sd_n = of_add_node(scsi_n, "sd", "/sbus@1f,0/SUNW,esp@e,8800000/sd");
        of_set_str(chosen_n, "bootpath", "/sbus@1f,0/SUNW,esp@e,8800000/sd@6,0:f");
        of_set_str(aliases_n, "disk", "/sbus@1f,0/SUNW,esp@e,8800000/sd@0,0");
        of_set_str(aliases_n, "cdrom", "/sbus@1f,0/SUNW,esp@e,8800000/sd@6,0:f");
#endif
        of_cd_ph = of_nodes[sd_n].phandle;
        of_disk_ph = of_nodes[sd_n].phandle;
        of_set_str(scsi_n, "device_type", "scsi");
        of_set_str(sd_n, "name", "sd");
        of_set_str(sd_n, "device_type", "block");

#if SPARC_MACH_HAS_HME
        net_n = of_add_node(sbus_n, "SUNW,hme", "/sbus@1f,0/SUNW,hme@e,8c00000");
        of_set_str(net_n, "name", "SUNW,hme");
        of_set_str(aliases_n, "net", "/sbus@1f,0/SUNW,hme@e,8c00000");
#else
        net_n = of_add_node(sbus_n, "le", "/sbus@1f,0/le@e,c00000");
        of_set_str(net_n, "name", "le");
        of_set_str(aliases_n, "net", "/sbus@1f,0/le@e,c00000");
#endif
        of_set_str(net_n, "device_type", "network");
        of_set_str(aliases_n, "ttya", "/sbus@1f,0/zs@f,1100000:a");
    }
#elif SPARC_MACH_BUS == SPARC_BUS_HUMMINGBIRD
    {
        uint32 pci_n, ebus_n, net_n, isa_n, ser_n, rtc_n, ide_n, disk_n, cd_n;
        pci_n = of_add_node(root, "pci", "/pci@1f,0");
        of_set_str(pci_n, "name", "pci");
        of_set_str(pci_n, "device_type", "pci");
        of_set_str(pci_n, "compatible", "pci108e,a001");

        ebus_n = of_add_node(pci_n, "ebus", "/pci@1f,0/ebus@c");
        of_set_str(ebus_n, "name", "ebus");
        of_set_str(ebus_n, "compatible", "pci108e,1100");

        net_n = of_add_node(pci_n, "network", "/pci@1f,0/network@c,1");
        of_set_str(net_n, "name", "network");
        of_set_str(net_n, "device_type", "network");
        of_set_str(net_n, "compatible", "SUNW,eri");

        isa_n = of_add_node(pci_n, "isa", "/pci@1f,0/isa@7");
        of_set_str(isa_n, "name", "isa");
        of_set_str(isa_n, "compatible", "pci10b9,1533");

        ser_n = of_add_node(isa_n, "serial", "/pci@1f,0/isa@7/serial@0,3f8");
        of_stdout_ph = of_nodes[ser_n].phandle;
        of_set_str(ser_n, "name", "serial");
        of_set_str(ser_n, "device_type", "serial");

        rtc_n = of_add_node(isa_n, "rtc", "/pci@1f,0/isa@7/rtc@0,70");
        of_set_str(rtc_n, "name", "rtc");

        ide_n = of_add_node(pci_n, "ide", "/pci@1f,0/ide@d");
        of_set_str(ide_n, "name", "ide");
        of_set_str(ide_n, "device_type", "ide");
        of_set_str(ide_n, "compatible", "pci10b9,5229");

        disk_n = of_add_node(ide_n, "disk", "/pci@1f,0/ide@d/disk");
        of_disk_ph = of_nodes[disk_n].phandle;
        of_set_str(disk_n, "name", "disk");
        of_set_str(disk_n, "device_type", "block");

        cd_n = of_add_node(ide_n, "cdrom", "/pci@1f,0/ide@d/cdrom");
        of_cd_ph = of_nodes[cd_n].phandle;
        of_set_str(cd_n, "name", "cdrom");
        of_set_str(cd_n, "device_type", "block");

        of_set_str(chosen_n, "bootpath", "/pci@1f,0/ide@d/cdrom@2,0:f");
        of_set_str(aliases_n, "disk", "/pci@1f,0/ide@d/disk@0,0");
        of_set_str(aliases_n, "cdrom", "/pci@1f,0/ide@d/cdrom@2,0:f");
        of_set_str(aliases_n, "ttya", "/pci@1f,0/isa@7/serial@0,3f8");
        of_set_str(aliases_n, "net", "/pci@1f,0/network@c,1");
    }
#else /* SPARC_BUS_SABRE (Ultra 5) */
    {
        uint32 pci_n, simba_b, ebus_n, eeprom_n, se_n, ide_n, disk_n, cd_n, net_n;
        pci_n = of_add_node(root, "pci", "/pci@1f,0");
        of_set_str(pci_n, "name", "pci");
        of_set_str(pci_n, "device_type", "pci");
        of_set_str(pci_n, "compatible", "pci108e,a000");

        simba_b = of_add_node(pci_n, "pci", "/pci@1f,0/pci@1,1");
        of_set_str(simba_b, "name", "pci");
        of_set_str(simba_b, "device_type", "pci");
        of_set_str(simba_b, "compatible", "pci108e,5000");

        ebus_n = of_add_node(simba_b, "ebus", "/pci@1f,0/pci@1,1/ebus@1");
        of_set_str(ebus_n, "name", "ebus");
        of_set_str(ebus_n, "compatible", "pci108e,1000");

        eeprom_n = of_add_node(ebus_n, "eeprom", "/pci@1f,0/pci@1,1/ebus@1/eeprom@14,0");
        of_set_str(eeprom_n, "name", "eeprom");

        se_n = of_add_node(ebus_n, "se", "/pci@1f,0/pci@1,1/ebus@1/se@14,400000");
        of_stdout_ph = of_nodes[se_n].phandle;
        of_set_str(se_n, "name", "se");
        of_set_str(se_n, "device_type", "serial");

        ide_n = of_add_node(simba_b, "ide", "/pci@1f,0/pci@1,1/ide@3");
        of_set_str(ide_n, "name", "ide");
        of_set_str(ide_n, "device_type", "ide");
        of_set_str(ide_n, "compatible", "pci1095,646");

        disk_n = of_add_node(ide_n, "disk", "/pci@1f,0/pci@1,1/ide@3/disk");
        of_disk_ph = of_nodes[disk_n].phandle;
        of_set_str(disk_n, "name", "disk");
        of_set_str(disk_n, "device_type", "block");

        cd_n = of_add_node(ide_n, "cdrom", "/pci@1f,0/pci@1,1/ide@3/cdrom");
        of_cd_ph = of_nodes[cd_n].phandle;
        of_set_str(cd_n, "name", "cdrom");
        of_set_str(cd_n, "device_type", "block");

        net_n = of_add_node(simba_b, "network", "/pci@1f,0/pci@1,1/network@1,1");
        of_set_str(net_n, "name", "network");
        of_set_str(net_n, "device_type", "network");
        of_set_str(net_n, "compatible", "SUNW,hme");

        of_set_str(chosen_n, "bootpath", "/pci@1f,0/pci@1,1/ide@3/cdrom@2,0:f");
        of_set_str(aliases_n, "disk", "/pci@1f,0/pci@1,1/ide@3/disk@0,0");
        of_set_str(aliases_n, "cdrom", "/pci@1f,0/pci@1,1/ide@3/cdrom@2,0:f");
        of_set_str(aliases_n, "ttya", "/pci@1f,0/pci@1,1/ebus@1/se@14,400000:a");
        of_set_str(aliases_n, "net", "/pci@1f,0/pci@1,1/network@1,1");
    }
#endif

    of_ihandles[1].used = TRUE; of_ihandles[1].phandle = of_stdout_ph; of_ihandles[1].ide_unit = -1;
    of_ihandles[2].used = TRUE; of_ihandles[2].phandle = of_stdout_ph; of_ihandles[2].ide_unit = -1;
    of_ihandles[3].used = TRUE; of_ihandles[3].phandle = of_mem_ph;    of_ihandles[3].ide_unit = -1;
    of_ihandles[4].used = TRUE; of_ihandles[4].phandle = of_vmem_ph;   of_ihandles[4].ide_unit = -1;
    of_initialized = TRUE;
}

static OF_NODE *of_find_by_phandle(uint32 ph)
{
    uint32 idx;
    if (ph < 0xF0000000u)
        return NULL;
    idx = ph - 0xF0000000u;
    if (idx >= of_nnodes)
        return NULL;
    return &of_nodes[idx];
}

static OF_IHANDLE *of_find_ihandle(uint32 ih)
{
    uint32 idx;
    if (ih < OF_IH_BASE)
        return NULL;
    idx = ih - OF_IH_BASE;
    if (idx >= OF_MAX_IHANDLES || !of_ihandles[idx].used)
        return NULL;
    return &of_ihandles[idx];
}

static OF_NODE *of_find_by_path(const char *path)
{
    uint32 i;
    char clean[128];
    size_t len;
    if (!path || !*path)
        return NULL;
    snprintf(clean, sizeof(clean), "%s", path);
    {
        char *colon = strchr(clean, ':');
        if (colon) *colon = '\0';
    }
    len = strlen(clean);
    if (len > 1 && clean[len - 1] == '/')
        clean[len - 1] = '\0';
    for (i = 0; i < of_nnodes; i++) {
        if (strcmp(of_nodes[i].path, clean) == 0)
            return &of_nodes[i];
    }
    /* Fallback: match without @unit suffix on last component */
    {
        char *at = strrchr(clean, '@');
        if (at) {
            *at = '\0';
            for (i = 0; i < of_nnodes; i++) {
                if (strcmp(of_nodes[i].path, clean) == 0)
                    return &of_nodes[i];
            }
        }
    }
    return NULL;
}

/* ==================== Sun VTOC & Big-Endian UFS Reader ==================== */
static t_bool vtoc_slice_offset(int ide_unit, int slice, t_uint64 *byte_off)
{
    uint8 s0[512];
    uint16 magic, nhead, nsect;
    uint32 cyl, nblk;
    if (slice < 0 || slice > 7)
        return FALSE;
    if (!ultra5_ide_read_sectors(ide_unit, 0, 1, s0))
        return FALSE;
    magic = be16(s0 + 508);
    if (magic != 0xDABE) {
        *byte_off = 0;
        return TRUE;
    }
    nhead = be16(s0 + 436);
    nsect = be16(s0 + 438);
    cyl = be32(s0 + 444 + slice * 8);
    nblk = be32(s0 + 444 + slice * 8 + 4);
    if (nblk == 0)
        return FALSE;
    *byte_off = (t_uint64)cyl * (t_uint64)nhead * (t_uint64)nsect * 512ULL;
    return TRUE;
}

static t_bool ufs_read_bytes(int ide_unit, t_uint64 part_off, t_uint64 off, uint32 len, uint8 *out)
{
    uint8 sec[512];
    t_uint64 cur = 0;
    while (cur < len) {
        t_uint64 lba = (part_off + off + cur) / 512ULL;
        uint32 soff = (uint32)((part_off + off + cur) % 512ULL);
        uint32 chunk = 512u - soff;
        if (chunk > len - (uint32)cur)
            chunk = len - (uint32)cur;
        if (!ultra5_ide_read_sectors(ide_unit, lba, 1, sec))
            return FALSE;
        memcpy(out + cur, sec + soff, chunk);
        cur += chunk;
    }
    return TRUE;
}

typedef struct {
    int      ide_unit;
    t_uint64 part_off;
    uint32   bsize;
    uint32   fsize;
    uint32   iblkno;
    uint32   cgoffset;
    uint32   cgmask;
    uint32   ipg;
    uint32   fpg;
} UFS_FS;

static t_bool ufs_mount(int ide_unit, t_uint64 part_off, UFS_FS *fs)
{
    uint8 sb[1536];
    if (!ufs_read_bytes(ide_unit, part_off, 8192, sizeof(sb), sb))
        return FALSE;
    if (be32(sb + 1372) != 0x00011954u)
        return FALSE;
    fs->ide_unit = ide_unit;
    fs->part_off = part_off;
    fs->iblkno   = be32(sb + 16);
    fs->cgoffset = be32(sb + 24);
    fs->cgmask   = be32(sb + 28);
    fs->bsize    = be32(sb + 48);
    fs->fsize    = be32(sb + 52);
    fs->ipg      = be32(sb + 184);
    fs->fpg      = be32(sb + 188);
    return (fs->bsize >= 4096 && fs->fsize >= 512 && fs->ipg > 0);
}

static t_bool ufs_read_inode_data(const UFS_FS *fs, uint32 ino, uint8 **buf_out, uint32 *sz_out)
{
    uint32 cg = ino / fs->ipg;
    uint32 idx = ino % fs->ipg;
    uint32 cgstart = fs->fpg * cg + fs->cgoffset * (cg & ~fs->cgmask);
    t_uint64 ioff = (t_uint64)(cgstart + fs->iblkno) * fs->fsize + (t_uint64)idx * 128ULL;
    uint8 raw[128];
    uint32 sz, pos = 0, i;
    uint8 *buf;

    if (!ufs_read_bytes(fs->ide_unit, fs->part_off, ioff, 128, raw))
        return FALSE;
    sz = (uint32)be64(raw + 8);
    if (sz > 16u * 1024u * 1024u)
        return FALSE;
    buf = (uint8 *)calloc(1, sz + fs->bsize);
    if (!buf)
        return FALSE;

    for (i = 0; i < 12 && pos < sz; i++) {
        uint32 blk = be32(raw + 40 + i * 4);
        uint32 chunk = (sz - pos < fs->bsize) ? (sz - pos) : fs->bsize;
        if (blk)
            ufs_read_bytes(fs->ide_unit, fs->part_off, (t_uint64)blk * fs->fsize, chunk, buf + pos);
        pos += chunk;
    }
    if (pos < sz) {
        uint32 ib0 = be32(raw + 88);
        if (ib0) {
            uint8 *ptrs = (uint8 *)malloc(fs->bsize);
            if (ptrs) {
                if (ufs_read_bytes(fs->ide_unit, fs->part_off, (t_uint64)ib0 * fs->fsize, fs->bsize, ptrs)) {
                    uint32 nptrs = fs->bsize / 4u;
                    for (i = 0; i < nptrs && pos < sz; i++) {
                        uint32 blk = be32(ptrs + i * 4);
                        uint32 chunk = (sz - pos < fs->bsize) ? (sz - pos) : fs->bsize;
                        if (blk)
                            ufs_read_bytes(fs->ide_unit, fs->part_off, (t_uint64)blk * fs->fsize, chunk, buf + pos);
                        pos += chunk;
                    }
                }
                free(ptrs);
            }
        }
    }

    *buf_out = buf;
    *sz_out = sz;
    return TRUE;
}

static t_bool ufs_lookup(const UFS_FS *fs, const char *path, uint32 *ino_out)
{
    uint32 ino = 2;
    char tmp[256];
    char *p, *tok;
    snprintf(tmp, sizeof(tmp), "%s", path);
    p = tmp;
    while (*p == '/') p++;
    while (*p) {
        uint8 *dir = NULL;
        uint32 dsz = 0, pos = 0;
        t_bool found = FALSE;
        tok = p;
        while (*p && *p != '/') p++;
        if (*p == '/') *p++ = '\0';
        while (*p == '/') p++;
        if (!*tok) continue;
        if (!ufs_read_inode_data(fs, ino, &dir, &dsz))
            return FALSE;
        while (pos + 8 <= dsz) {
            uint32 d_ino = be32(dir + pos);
            uint16 reclen = be16(dir + pos + 4);
            uint16 namlen = be16(dir + pos + 6);
            if (reclen == 0) break;
            if (d_ino != 0 && namlen == strlen(tok) && memcmp(dir + pos + 8, tok, namlen) == 0) {
                ino = d_ino;
                found = TRUE;
                break;
            }
            pos += reclen;
        }
        free(dir);
        if (!found)
            return FALSE;
    }
    *ino_out = ino;
    return TRUE;
}

/* ==================== PROM Bootloader ==================== */
static void install_locked_4m_tte(t_uint64 va, t_uint64 pa, t_bool exec_ok)
{
    t_uint64 tag = (va & ~0x1FFFULL);
    t_uint64 tte = (1ULL << 63) | (3ULL << 61) | (pa & 0x000001FFFFFFE000ULL) |
                   (1ULL << 6) | (1ULL << 2) | (1ULL << 1) | (1ULL << 0);
    if (exec_ok) {
        sparc_cpu.immu.tag_access = tag;
        sparc_asi_store(&sparc_cpu, 0, ASI_ITLB_DATA_IN, 8, tte);
    }
    sparc_cpu.dmmu.tag_access = tag;
    sparc_asi_store(&sparc_cpu, 0, ASI_DTLB_DATA_IN, 8, tte);
}

static void prom_puts(const char *s)
{
    while (*s) {
        if (*s == '\n')
            sim_putchar('\r');
        sim_putchar(*s++);
    }
}

t_stat ultra5_prom_boot_device(int ide_unit)
{
    UFS_FS fs;
    t_uint64 part_off = 0;
    int slice = ultra5_ide_is_cdrom(ide_unit) ? 5 : 0;
    uint32 ino = 0;
    uint8 *elf = NULL;
    uint32 elf_sz = 0;
    t_uint64 entry = 0, phoff = 0;
    uint16 phent = 0, phnum = 0, i;

    if (!ultra5_ide_is_attached(ide_unit))
        return SCPE_UNATT;
    if (!of_initialized)
        of_build_tree();

    if (!vtoc_slice_offset(ide_unit, slice, &part_off) || !ufs_mount(ide_unit, part_off, &fs))
        return SCPE_FMT;

    /* Check .SUNW-boot-redirect on CD-ROM :f -> :b */
    if (ultra5_ide_is_cdrom(ide_unit) && ufs_lookup(&fs, "/.SUNW-boot-redirect", &ino)) {
        uint8 *redir = NULL;
        uint32 rsz = 0;
        if (ufs_read_inode_data(&fs, ino, &redir, &rsz)) {
            if (rsz > 0 && redir[0] >= '0' && redir[0] <= '7') {
                int new_slice = redir[0] - '0';
                t_uint64 new_off = 0;
                if (vtoc_slice_offset(ide_unit, new_slice, &new_off) && ufs_mount(ide_unit, new_off, &fs)) {
                    char bp[128];
                    snprintf(bp, sizeof(bp), "%s@2,0:%c",
                             (SPARC_MACH_BUS == SPARC_BUS_SBUS) ? "/sbus@1f,0/SUNW,fas@e,8800000/sd" :
                             (SPARC_MACH_BUS == SPARC_BUS_HUMMINGBIRD) ? "/pci@1f,0/ide@d/cdrom" :
                             "/pci@1f,0/pci@1,1/ide@3/cdrom", 'a' + new_slice);
                    of_set_str(of_chosen_id, "bootpath", bp);
                }
            }
            free(redir);
        }
    }

    if (!ufs_lookup(&fs, "/platform/sun4u/ufsboot", &ino) ||
        !ufs_read_inode_data(&fs, ino, &elf, &elf_sz)) {
        return SCPE_FMT;
    }

    if (elf_sz < 64 || elf[0] != 0x7F || elf[1] != 'E' || elf[2] != 'L' || elf[3] != 'F') {
        free(elf);
        return SCPE_FMT;
    }

    if (elf[4] == 2) { /* ELF64 */
        entry = be64(elf + 24);
        phoff = be64(elf + 32);
        phent = be16(elf + 54);
        phnum = be16(elf + 56);
        for (i = 0; i < phnum; i++) {
            const uint8 *ph = elf + phoff + i * phent;
            if (be32(ph) != 1) continue;
            {
                t_uint64 off = be64(ph + 8);
                t_uint64 va  = be64(ph + 16);
                t_uint64 fsz = be64(ph + 32);
                t_uint64 msz = be64(ph + 40);
                t_uint64 j;
                for (j = 0; j < fsz && off + j < elf_sz; j++)
                    sparc_phys_write(va + j, 1, elf[off + j]);
                for (; j < msz; j++)
                    sparc_phys_write(va + j, 1, 0);
            }
        }
    } else {
        free(elf);
        return SCPE_FMT;
    }
    free(elf);

    /* Reset CPU & install initial 4 MB locked TLB mappings */
    cpu_dev.reset(&cpu_dev);
    for (i = 0; i < 8; i++)
        install_locked_4m_tte((t_uint64)i * 0x400000ULL, (t_uint64)i * 0x400000ULL, TRUE);
    install_locked_4m_tte(0xF0000000ULL, U5_PHYS_PROM, TRUE);

    sparc_cpu.lsu_ctrl = LSU_IM | LSU_DM;
    sparc_cpu.tba = 0xF0000000ULL;
    sparc_cpu.pstate = PSTATE_PRIV | PSTATE_PEF;
    sparc_cpu.tl = 0;
    sparc_cpu.cwp = 0;
    sparc_cpu.cansave = 6;
    sparc_cpu.canrestore = 0;
    sparc_cpu.cleanwin = 7;
    sparc_cpu.otherwin = 0;
    sparc_cpu.wstate = 0;

    sparc_set_reg(&sparc_cpu, 8, 0);              /* %o0 = 0 */
    sparc_set_reg(&sparc_cpu, 9, 0);              /* %o1 = 0 */
    sparc_set_reg(&sparc_cpu, 10, 0);             /* %o2 = 0 */
    sparc_set_reg(&sparc_cpu, 11, 0);             /* %o3 = 0 */
    sparc_set_reg(&sparc_cpu, 12, 0xF0002000ULL); /* %o4 = cif_entry */
    sparc_set_reg(&sparc_cpu, 14, 0x000FE000ULL - 2047ULL); /* %sp (64-bit biased) */
    sparc_cpu.pc = entry;
    sparc_cpu.npc = entry + 4;

    prom_puts("Booting /platform/sun4u/ufsboot...\n");
    return SCPE_OK;
}

/* ==================== CIF Service Dispatcher ==================== */
static t_bool read_guest_str(t_uint64 va, char *buf, size_t max_len)
{
    size_t i;
    for (i = 0; i + 1 < max_len; i++) {
        t_uint64 ch = 0;
        if (!sparc_asi_load(&sparc_cpu, va + i, ASI_P, 1, &ch))
            return FALSE;
        buf[i] = (char)ch;
        if (ch == 0)
            return TRUE;
    }
    buf[max_len - 1] = '\0';
    return TRUE;
}

static void handle_cif(SPARC_CPU *cpu)
{
    t_uint64 args_va = sparc_get_reg(cpu, 8); /* %o0 */
    t_uint64 svc_ptr = 0, nargs = 0, nrets = 0;
    char svc[64];
    t_uint64 a[8];
    uint32 i;
    t_uint64 ret_va;

    if (!of_initialized)
        of_build_tree();

    if (!sparc_asi_load(cpu, args_va + 0, ASI_P, 8, &svc_ptr) ||
        !sparc_asi_load(cpu, args_va + 8, ASI_P, 8, &nargs) ||
        !sparc_asi_load(cpu, args_va + 16, ASI_P, 8, &nrets)) {
        sparc_set_reg(cpu, 8, (t_uint64)-1LL);
        return;
    }
    if (!read_guest_str(svc_ptr, svc, sizeof(svc))) {
        sparc_set_reg(cpu, 8, (t_uint64)-1LL);
        return;
    }

    memset(a, 0, sizeof(a));
    for (i = 0; i < (uint32)nargs && i < 8; i++)
        sparc_asi_load(cpu, args_va + 24 + i * 8ULL, ASI_P, 8, &a[i]);
    ret_va = args_va + 24 + nargs * 8ULL;

    if (strcmp(svc, "test") == 0) {
        sparc_asi_store(cpu, ret_va, ASI_P, 8, 0);
    } else if (strcmp(svc, "finddevice") == 0) {
        char path[128];
        OF_NODE *n = read_guest_str(a[0], path, sizeof(path)) ? of_find_by_path(path) : NULL;
        sparc_asi_store(cpu, ret_va, ASI_P, 8, n ? n->phandle : (t_uint64)-1LL);
    } else if (strcmp(svc, "peer") == 0) {
        OF_NODE *n = (a[0] == 0) ? &of_nodes[0] : of_find_by_phandle((uint32)a[0]);
        sparc_asi_store(cpu, ret_va, ASI_P, 8, (a[0] == 0) ? of_nodes[0].phandle : (n ? n->peer : 0));
    } else if (strcmp(svc, "child") == 0) {
        OF_NODE *n = of_find_by_phandle((uint32)a[0]);
        sparc_asi_store(cpu, ret_va, ASI_P, 8, n ? n->child : 0);
    } else if (strcmp(svc, "parent") == 0) {
        OF_NODE *n = of_find_by_phandle((uint32)a[0]);
        sparc_asi_store(cpu, ret_va, ASI_P, 8, n ? n->parent : 0);
    } else if (strcmp(svc, "instance-to-package") == 0) {
        OF_IHANDLE *ih = of_find_ihandle((uint32)a[0]);
        sparc_asi_store(cpu, ret_va, ASI_P, 8, ih ? ih->phandle : (t_uint64)-1LL);
    } else if (strcmp(svc, "package-to-path") == 0) {
        OF_NODE *n = of_find_by_phandle((uint32)a[0]);
        t_int64 res = -1;
        if (n) {
            uint32 plen = (uint32)strlen(n->path) + 1u;
            uint32 cpy = (plen < (uint32)a[2]) ? plen : (uint32)a[2];
            uint32 j;
            for (j = 0; j < cpy; j++)
                sparc_asi_store(cpu, a[1] + j, ASI_P, 1, (uint8)n->path[j]);
            res = (t_int64)(plen - 1u);
        }
        sparc_asi_store(cpu, ret_va, ASI_P, 8, (t_uint64)res);
    } else if (strcmp(svc, "instance-to-path") == 0) {
        OF_IHANDLE *ih = of_find_ihandle((uint32)a[0]);
        OF_NODE *n = ih ? of_find_by_phandle(ih->phandle) : NULL;
        t_int64 res = -1;
        if (n) {
            uint32 plen = (uint32)strlen(n->path) + 1u;
            uint32 cpy = (plen < (uint32)a[2]) ? plen : (uint32)a[2];
            uint32 j;
            for (j = 0; j < cpy; j++)
                sparc_asi_store(cpu, a[1] + j, ASI_P, 1, (uint8)n->path[j]);
            res = (t_int64)(plen - 1u);
        }
        sparc_asi_store(cpu, ret_va, ASI_P, 8, (t_uint64)res);
    } else if (strcmp(svc, "getproplen") == 0) {
        OF_NODE *n = of_find_by_phandle((uint32)a[0]);
        char pname[32];
        t_int64 res = -1;
        if (n && read_guest_str(a[1], pname, sizeof(pname))) {
            for (i = 0; i < n->nprops; i++) {
                if (strcmp(n->props[i].name, pname) == 0) {
                    res = (t_int64)n->props[i].len;
                    break;
                }
            }
        }
        sparc_asi_store(cpu, ret_va, ASI_P, 8, (t_uint64)res);
    } else if (strcmp(svc, "getprop") == 0) {
        OF_NODE *n = of_find_by_phandle((uint32)a[0]);
        char pname[32];
        t_int64 res = -1;
        if (n && read_guest_str(a[1], pname, sizeof(pname))) {
            for (i = 0; i < n->nprops; i++) {
                if (strcmp(n->props[i].name, pname) == 0) {
                    uint32 cpy = (n->props[i].len < (uint32)a[3]) ? n->props[i].len : (uint32)a[3];
                    uint32 j;
                    for (j = 0; j < cpy; j++)
                        sparc_asi_store(cpu, a[2] + j, ASI_P, 1, n->props[i].data[j]);
                    res = (t_int64)n->props[i].len;
                    break;
                }
            }
        }
        sparc_asi_store(cpu, ret_va, ASI_P, 8, (t_uint64)res);
    } else if (strcmp(svc, "nextprop") == 0) {
        OF_NODE *n = of_find_by_phandle((uint32)a[0]);
        char prev[32];
        t_int64 res = 0;
        if (n && read_guest_str(a[1], prev, sizeof(prev))) {
            const char *next_name = NULL;
            if (prev[0] == '\0' && n->nprops > 0) {
                next_name = n->props[0].name;
            } else {
                for (i = 0; i + 1 < n->nprops; i++) {
                    if (strcmp(n->props[i].name, prev) == 0) {
                        next_name = n->props[i + 1].name;
                        break;
                    }
                }
            }
            if (next_name) {
                uint32 j;
                for (j = 0; next_name[j]; j++)
                    sparc_asi_store(cpu, a[2] + j, ASI_P, 1, (uint8)next_name[j]);
                sparc_asi_store(cpu, a[2] + j, ASI_P, 1, 0);
                res = 1;
            }
        }
        sparc_asi_store(cpu, ret_va, ASI_P, 8, (t_uint64)res);
    } else if (strcmp(svc, "open") == 0) {
        char path[128];
        t_uint64 ih_ret = 0;
        if (read_guest_str(a[0], path, sizeof(path))) {
            OF_NODE *n = of_find_by_path(path);
            if (n) {
                for (i = OF_IH_DYN_START; i < OF_MAX_IHANDLES; i++) {
                    if (!of_ihandles[i].used) {
                        char *colon = strchr(path, ':');
                        int slice = (colon && colon[1] >= 'a' && colon[1] <= 'h') ? (colon[1] - 'a') : 0;
                        of_ihandles[i].used = TRUE;
                        of_ihandles[i].phandle = n->phandle;
                        of_ihandles[i].ide_unit = (n->phandle == of_cd_ph && strstr(path, "cdrom")) ? 2 :
                                                  (n->phandle == of_disk_ph) ? 0 : -1;
                        of_ihandles[i].seek_pos = 0;
                        of_ihandles[i].part_offset = 0;
                        if (of_ihandles[i].ide_unit >= 0)
                            vtoc_slice_offset(of_ihandles[i].ide_unit, slice, &of_ihandles[i].part_offset);
                        ih_ret = OF_IH_BASE + i;
                        break;
                    }
                }
            }
        }
        sparc_asi_store(cpu, ret_va, ASI_P, 8, ih_ret);
    } else if (strcmp(svc, "close") == 0) {
        OF_IHANDLE *ih = of_find_ihandle((uint32)a[0]);
        if (ih && (uint32)a[0] >= OF_IH_BASE + OF_IH_DYN_START)
            ih->used = FALSE;
    } else if (strcmp(svc, "seek") == 0) {
        OF_IHANDLE *ih = of_find_ihandle((uint32)a[0]);
        if (ih) {
            ih->seek_pos = (a[1] << 32) | (a[2] & 0xFFFFFFFFULL);
            sparc_asi_store(cpu, ret_va, ASI_P, 8, 0);
        } else {
            sparc_asi_store(cpu, ret_va, ASI_P, 8, (t_uint64)-1LL);
        }
    } else if (strcmp(svc, "read") == 0) {
        OF_IHANDLE *ih = of_find_ihandle((uint32)a[0]);
        t_int64 res = -1;
        if (ih && ih->ide_unit >= 0) {
            uint32 len = (uint32)a[2];
            uint8 *tmp = (uint8 *)malloc(len);
            if (tmp && ufs_read_bytes(ih->ide_unit, ih->part_offset, ih->seek_pos, len, tmp)) {
                uint32 j;
                for (j = 0; j < len; j++)
                    sparc_asi_store(cpu, a[1] + j, ASI_P, 1, tmp[j]);
                ih->seek_pos += len;
                res = (t_int64)len;
            }
            free(tmp);
        }
        sparc_asi_store(cpu, ret_va, ASI_P, 8, (t_uint64)res);
    } else if (strcmp(svc, "write") == 0) {
        for (i = 0; i < (uint32)a[2]; i++) {
            t_uint64 ch = 0;
            sparc_asi_load(cpu, a[1] + i, ASI_P, 1, &ch);
            sim_putchar((int32)ch);
        }
        sparc_asi_store(cpu, ret_va, ASI_P, 8, a[2]);
    } else if (strcmp(svc, "claim") == 0) {
        t_uint64 va = a[0], sz = a[1];
        if (va == 0) {
            va = of_claim_next;
            of_claim_next += (sz + 0x1FFFULL) & ~0x1FFFULL;
        }
        sparc_asi_store(cpu, ret_va, ASI_P, 8, va);
    } else if (strcmp(svc, "milliseconds") == 0) {
        sparc_asi_store(cpu, ret_va, ASI_P, 8, cpu->tick / 1000ULL);
    } else if (strcmp(svc, "SUNW,itlb-load") == 0) {
        cpu->immu.tag_access = a[2] & ~0x1FFFULL;
        sparc_asi_store(cpu, a[0] << 3, ASI_ITLB_DATA_ACCESS, 8, a[1]);
    } else if (strcmp(svc, "SUNW,dtlb-load") == 0) {
        cpu->dmmu.tag_access = a[2] & ~0x1FFFULL;
        sparc_asi_store(cpu, a[0] << 3, ASI_DTLB_DATA_ACCESS, 8, a[1]);
    } else if (strcmp(svc, "call-method") == 0) {
        char mname[64];
        if (read_guest_str(a[0], mname, sizeof(mname))) {
            sparc_asi_store(cpu, ret_va, ASI_P, 8, 0); /* catch = 0 */
            if (strcmp(mname, "block-size") == 0) {
                sparc_asi_store(cpu, ret_va + 8, ASI_P, 8, 512);
            } else if (strcmp(mname, "translate") == 0) {
                t_uint64 pa = 0;
                t_bool le = FALSE, nf = FALSE;
                t_bool ok = sparc_dmmu_translate(cpu, a[2], ASI_P, FALSE, &le, &nf, &pa);
                sparc_asi_store(cpu, ret_va + 8, ASI_P, 8, ok ? (t_uint64)-1LL : 0);
                sparc_asi_store(cpu, ret_va + 16, ASI_P, 8, pa >> 32);
                sparc_asi_store(cpu, ret_va + 24, ASI_P, 8, pa & 0xFFFFFFFFULL);
                sparc_asi_store(cpu, ret_va + 32, ASI_P, 8, 0);
            }
        }
    } else if (strcmp(svc, "SUNW,power-off") == 0 || strcmp(svc, "exit") == 0 || strcmp(svc, "enter") == 0) {
        sparc_halt_req = TRUE;
    } else {
        if (of_unknown_log_cnt < 16) {
            of_unknown_log_cnt++;
            fprintf(stderr, "[OFW] unhandled CIF '%s' (nargs=%llu)\n", svc, (unsigned long long)nargs);
        }
        if (nrets > 0)
            sparc_asi_store(cpu, ret_va, ASI_P, 8, 0);
    }

    sparc_set_reg(cpu, 8, 0); /* %o0 = 0 (success) */
}

void sparc_prom_hypercall(SPARC_CPU *cpu, uint32 imm)
{
    switch (imm) {
    case 0: /* PROM init */
        if (!of_initialized)
            of_build_tree();
        prom_puts("\n" SPARC_MACH_BANNER " Clean-Room Open Firmware\n");
        prom_puts("ok ");
        break;
    case 1: /* CIF entry */
        handle_cif(cpu);
        break;
    case 2: /* Halt / exit */
        sparc_halt_req = TRUE;
        break;
    default:
        break;
    }
}
