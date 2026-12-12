/* mips_tc_fb.c: TURBOchannel framebuffers (PMAG-AA, PMAG-BA, PMAGB-BA, PMAG-JA)

   Copyright (c) 2026, Richard Fogle
   SPDX-License-Identifier: BSD-3-Clause

   Permission is hereby granted, free of charge, to any person obtaining a
   copy of this software and associated documentation files (the "Software"),
   to deal in the Software without restriction, including without limitation
   the rights to use, copy, modify, merge, publish, distribute, sublicense,
   and/or sell copies of the Software, and to permit persons to whom the
   Software is furnished to do so, subject to the following conditions:

   The above copyright notice and this permission notice shall be included in
   all copies or substantial portions of the Software.

   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
   THE AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
   IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
   CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

   Except as contained in this notice, the name of the authors shall not be
   used in advertising or otherwise to promote the sale, use or other dealings
   in this Software without prior written authorization from the authors.

   Clean-room implementation based on:
   - [TCFW]   DEC TURBOchannel Firmware Specification (EK-TCFW-OM-001).
   - [TCHW]   DEC TURBOchannel Hardware Specification (EK-TCHW-OM-001).
   - [BT459]  Brooktree Bt459 135 MHz Monolithic CMOS 256x24 Color Palette RAMDAC.
   - [PMAG]   DEC PMAG-AA/BA/B-BA/JA Framebuffer Functional Specifications.
   - [NETBSD] NetBSD sys/dev/tc/mfb.c, cfb.c, sfb.c, tfb.c (cross-check only).
*/

#include "mips_defs.h"
#include "kn05/kn05_defs.h"
#include "sim_video.h"

#define FB_TYPE_PMAG_AA     0   /* MFB: 1280x1024x1 monochrome */
#define FB_TYPE_PMAG_BA     1   /* CFB: 1024x864x8 color */
#define FB_TYPE_PMAGB_BA    2   /* SFB: 1280x1024x8 smart framebuffer */
#define FB_TYPE_PMAG_JA     3   /* TFB: 1280x1024x24 true color */

static uint32 fb_type = FB_TYPE_PMAG_BA;
static uint8 *fb_vram = NULL;
static uint32 fb_vram_size = 0x200000u; /* 2 MB */
static uint32 fb_cmap[256];
static uint8  fb_dac_addr_lo = 0;
static uint8  fb_dac_addr_hi = 0;
static uint8  fb_dac_rgb_idx = 0;
static t_bool fb_vid_open = FALSE;

static t_stat fb_reset(DEVICE *dptr);
static t_stat fb_svc(UNIT *uptr);
static t_stat fb_set_type(UNIT *uptr, int32 val, CONST char *cptr, void *desc);
static t_stat fb_show_type(FILE *st, UNIT *uptr, int32 val, CONST void *desc);

static UNIT fb_unit = { UDATA(&fb_svc, 0, 0), 33000 };

static REG fb_reg[] = {
    { DRDATA(TYPE, fb_type, 32) },
    { NULL }
};

static const char *fb_description(DEVICE *dptr)
{
    (void)dptr;
    return "TURBOchannel Framebuffer: PMAG-AA MX / PMAG-BA CX / PMAGB-BA HX-SFB / PMAG-JA TX, Brooktree Bt455/Bt459/Bt463 RAMDAC";
}

static MTAB fb_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, "TURBOchannel Framebuffer (PMAG-AA/BA/B-BA/JA)", NULL, NULL, NULL, NULL, "Display framebuffer capabilities" },
    { MTAB_XTD | MTAB_VDV, FB_TYPE_PMAG_AA,  NULL, "PMAG-AA",  &fb_set_type, NULL, NULL },
    { MTAB_XTD | MTAB_VDV, FB_TYPE_PMAG_BA,  NULL, "PMAG-BA",  &fb_set_type, NULL, NULL },
    { MTAB_XTD | MTAB_VDV, FB_TYPE_PMAGB_BA, NULL, "PMAGB-BA", &fb_set_type, NULL, NULL },
    { MTAB_XTD | MTAB_VDV, FB_TYPE_PMAG_JA,  NULL, "PMAG-JA",  &fb_set_type, NULL, NULL },
    { MTAB_XTD | MTAB_VDV, 0, "TYPE", NULL, NULL, &fb_show_type, NULL },
    { 0 }
};

static DEBTAB fb_debug[] = {
    { "REG", 0x0001, "RAMDAC & register accesses" },
    { 0 }
};

DEVICE fb_dev = {
    "FB", &fb_unit, fb_reg, fb_mod,
    1, 16, 24, 1, 16, 8,
    NULL, NULL, &fb_reset,
    NULL, NULL, NULL,
    NULL, DEV_DISABLE | DEV_DIS | DEV_DISPLAY | DEV_DEBUG, 0, fb_debug,
    NULL, NULL, NULL, NULL, NULL, &fb_description
};

const char *mips_tc_fb_rom_name(void)
{
    switch (fb_type) {
    case FB_TYPE_PMAG_AA:  return "PMAG-AA ";
    case FB_TYPE_PMAG_BA:  return "PMAG-BA ";
    case FB_TYPE_PMAGB_BA: return "PMAGB-BA";
    case FB_TYPE_PMAG_JA:  return "PMAG-JA ";
    default:               return "PMAG-BA ";
    }
}

static uint32 fb_tc_rom_read(uint32 off)
{
    const char *name = mips_tc_fb_rom_name();
    /* TURBOchannel option ROM header: 4-byte stride per byte */
    uint32 roff = off & 0x3FFFFu;
    uint32 idx = (roff >> 2) & 0x3FFu;
    if (idx == 0x3E0 / 4) return 0x01; /* width = 1 */
    if (idx == 0x3E4 / 4) return 0x04; /* stride = 4 */
    if (idx == 0x3E8 / 4) return 0x01; /* rom size = 1 */
    if (idx == 0x3EC / 4) return 0x01; /* slot size = 4MB */
    if (idx == 0x3F0 / 4) return 0x55;
    if (idx == 0x3F4 / 4) return 0x00;
    if (idx == 0x3F8 / 4) return 0xAA;
    if (idx == 0x3FC / 4) return 0xFF;
    if (idx >= 0x400 / 4 && idx < 0x420 / 4)
        return (uint32)(uint8)"V1.0    "[idx - (0x400 / 4)];
    if (idx >= 0x420 / 4 && idx < 0x440 / 4)
        return (uint32)(uint8)"DEC     "[idx - (0x420 / 4)];
    if (idx >= 0x440 / 4 && idx < 0x460 / 4)
        return (uint32)(uint8)name[idx - (0x440 / 4)];
    if (idx >= 0x460 / 4 && idx < 0x470 / 4)
        return (uint32)(uint8)"TCF0"[idx - (0x460 / 4)];
    return 0;
}

uint32 mips_tc_fb_read(uint32 slot_off)
{
    if (fb_dev.flags & DEV_DIS)
        return 0;
    if (slot_off < 0x040000u || (slot_off >= 0x3C0000u && slot_off < 0x400000u))
        return fb_tc_rom_read(slot_off);
    if (slot_off >= 0x200000u && slot_off < 0x400000u && fb_vram != NULL) {
        uint32 voff = slot_off - 0x200000u;
        uint32 v = 0;
        if (voff + 4 <= fb_vram_size)
            memcpy(&v, fb_vram + voff, 4);
        return v;
    }
    return 0;
}

void mips_tc_fb_write(uint32 slot_off, uint32 data)
{
    if (fb_dev.flags & DEV_DIS)
        return;
    if (slot_off >= 0x200000u && slot_off < 0x400000u && fb_vram != NULL) {
        uint32 voff = slot_off - 0x200000u;
        if (voff + 4 <= fb_vram_size)
            memcpy(fb_vram + voff, &data, 4);
        return;
    }
    if (slot_off >= 0x100000u && slot_off < 0x100020u) {
        uint32 reg = (slot_off >> 2) & 0x7u;
        if (reg == 0) {
            fb_dac_addr_lo = (uint8)(data & 0xFFu);
            fb_dac_rgb_idx = 0;
        } else if (reg == 1) {
            fb_dac_addr_hi = (uint8)(data & 0xFFu);
        } else if (reg == 3) {
            uint8 idx = fb_dac_addr_lo;
            uint32 c = fb_cmap[idx];
            uint32 b = data & 0xFFu;
            if (fb_dac_rgb_idx == 0)
                c = (c & 0x00FFFFu) | (b << 16);
            else if (fb_dac_rgb_idx == 1)
                c = (c & 0xFF00FFu) | (b << 8);
            else
                c = (c & 0xFFFF00u) | b;
            fb_cmap[idx] = c;
            fb_dac_rgb_idx++;
            if (fb_dac_rgb_idx >= 3) {
                fb_dac_rgb_idx = 0;
                fb_dac_addr_lo++;
            }
        }
    }
    (void)fb_dac_addr_hi;
}

static t_stat fb_svc(UNIT *uptr)
{
    if (!(fb_dev.flags & DEV_DIS) && fb_vid_open)
        vid_refresh();
    sim_activate(uptr, uptr->wait);
    return SCPE_OK;
}

static t_stat fb_reset(DEVICE *dptr)
{
    uint32 i;
    (void)dptr;
    if (fb_vram == NULL)
        fb_vram = (uint8 *)calloc(1, fb_vram_size);
    for (i = 0; i < 256; i++)
        fb_cmap[i] = (i << 16) | (i << 8) | i;
    if (!(fb_dev.flags & DEV_DIS) && !fb_vid_open) {
        if (vid_open(&fb_dev, "DECstation Framebuffer", 1024, 864, 0) == SCPE_OK)
            fb_vid_open = TRUE;
    }
    if (fb_dev.flags & DEV_DIS) {
        if (fb_vid_open) {
            vid_close();
            fb_vid_open = FALSE;
        }
        sim_cancel(&fb_unit);
    } else {
        sim_activate(&fb_unit, fb_unit.wait);
    }
    return SCPE_OK;
}

static t_stat fb_set_type(UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
    (void)uptr; (void)cptr; (void)desc;
    fb_type = (uint32)val;
    return SCPE_OK;
}

static t_stat fb_show_type(FILE *st, UNIT *uptr, int32 val, CONST void *desc)
{
    (void)uptr; (void)val; (void)desc;
    fprintf(st, "%s", mips_tc_fb_rom_name());
    return SCPE_OK;
}
