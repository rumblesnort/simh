/* ip22_newport.c: SGI Indy / Indigo2 Newport (NG1 / XL) GIO64 Graphics Board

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
     [SGI-NEWPORT] Silicon Graphics, Inc., Newport (NG1 / XL) Graphics
                   Hardware Architecture (REX3, VC2, CMAP, XMAP9, BT445)
     [SGI-IP22]    Silicon Graphics, Inc., Indy / Indigo2 Hardware Technical
                   Reference (GIO64 slot PA 0x1F0F0000)
     [NETBSD-SGI]  NetBSD 11.1/sgimips (newportreg.h, newport.c) - factual
                   register offsets and bitmasks only; no code copied
     [LINUX-SGI]   Linux (include/video/newport.h, newport_con.c) - factual
                   register offsets and bitmasks only; no code copied
*/

#include "ip22_defs.h"
#ifdef USE_SIM_VIDEO
#include "sim_video.h"
#endif

#define NG1_W               1280u
#define NG1_H               1024u

/* REX3 Drawmode0 bits */
#define REX3_DM0_OP_MASK    0x00000003u
#define REX3_DM0_NOP        0u
#define REX3_DM0_READ       1u
#define REX3_DM0_DRAW       2u
#define REX3_DM0_SCR2SCR    3u
#define REX3_DM0_ADDR_MASK  0x0000001Cu
#define REX3_DM0_BLOCK      (1u << 2)
#define REX3_DM0_HOSTDATA   (1u << 6)
#define REX3_DM0_L32        (1u << 15)
#define REX3_DM0_ZOPQ       (1u << 16)

/* REX3 Drawmode1 bits [SGI-NEWPORT] [LINUX-SGI] */
#define REX3_DM1_PLANES_MASK 0x00000007u
#define REX3_DM1_DD_MASK     0x00000018u
#define REX3_DM1_DD4         0x00000000u
#define REX3_DM1_DD8         0x00000008u
#define REX3_DM1_DD12        0x00000010u
#define REX3_DM1_DD24        0x00000018u
#define REX3_DM1_RWDBL       (1u << 10)
#define REX3_DM1_PACKED      (1u << 11)
#define REX3_DM1_RGBMODE     (1u << 15)
#define REX3_DM1_FASTCLEAR   (1u << 17)
#define REX3_DM1_LO_SHIFT    28u
#define REX3_DM1_LO_MASK     0xF0000000u

/* VC2 indirect registers & control bits [SGI-NEWPORT] [LINUX-SGI] */
#define VC2_IREG_VIDEO_ENTRY 0x00u
#define VC2_IREG_CENTRY      0x01u
#define VC2_IREG_CURSX       0x02u
#define VC2_IREG_CURSY       0x03u
#define VC2_IREG_RADDR       0x07u
#define VC2_IREG_CONTROL     0x10u
#define VC2_IREG_CONFIG      0x1Fu

#define VC2_CTRL_ECURS       0x0010u
#define VC2_CTRL_ECDISP      0x0080u
#define VC2_CTRL_ECG64       0x0200u

/* DCB slave addresses */
#define DCB_VC2             0u
#define DCB_CMAPALL         1u
#define DCB_CMAP0           2u
#define DCB_CMAP1           3u
#define DCB_XMAPALL         4u
#define DCB_XMAP0           5u
#define DCB_XMAP1           6u
#define DCB_BT445           7u

typedef struct {
    uint32 *vram;               /* 1280 * 1024 * 4 bytes (0x00RRGGBB or 8-bit CI) */
    uint8  *cid;                /* 1280 * 1024 * 1 byte (5-bit DID/CID per pixel) */
    uint8  *pup;                /* 1280 * 1024 * 1 byte (2-bit popup planes) */
    uint32 cmap[8192];
    uint8  vc2_ram[32768];
    uint16 vc2_regs[64];
    uint8  vc2_reg_idx;
    uint16 vc2_ram_addr;
    uint16 cmap_idx;
    uint8  cmap_rgb_byte;
    uint32 cmap_rgb_accum;
    uint8  xmap_mode_idx;
    uint32 xmap_modes[32];
    uint8  xmap_cfg;
    uint8  xmap_curs_cmap_msb;
    uint8  xmap_pup_cmap_msb;
    uint8  bt445_addr;
    uint8  bt445_regs[256];

    /* REX3 registers */
    uint32 drawmode1;
    uint32 drawmode0;
    uint32 lsmode;
    uint32 lspattern;
    uint32 lspatsave;
    uint32 zpattern;
    uint32 colorback;
    uint32 colorvram;
    uint32 alpharef;
    uint32 smask0x;
    uint32 smask0y;
    uint32 xstart;
    uint32 xstart_raw;
    uint32 ystart;
    uint32 xend;
    uint32 yend;
    uint32 xsave;
    uint32 xymove;
    uint32 colorred;
    uint32 coloralpha;
    uint32 colorgrn;
    uint32 colorblue;
    uint32 wrmask;
    uint32 colori;
    uint32 colorx;
    uint32 dcbmode;
    uint32 dcbdata0;
    uint32 dcbdata1;
    uint32 hostrw1;

    uint32 topscan;
    uint32 xywin;
    uint32 clipmode;
    uint32 config;
    uint32 status;
    uint32 ustat;

    /* PIO cursor */
    int32  pio_x;
    int32  pio_y;
    int32  pio_x0;
    int32  pio_y0;
    int32  pio_x1;
    int32  pio_y1;
    t_bool pio_active;

    /* Stats & display state */
    uint32 draw_ops;
    uint32 pixels_written;
    uint32 dbg_cnt;
    t_bool is_8bit;
    t_bool window_en;
    t_bool capture_en;
    t_bool vid_open;
    t_bool dirty[NG1_H];
#ifdef USE_SIM_VIDEO
    uint32 scan_buf[NG1_W * NG1_H];
#endif
} NG1_STATE;

static NG1_STATE ng1;

static t_stat ng1_reset(DEVICE *dptr);
static t_stat ng1_svc(UNIT *uptr);
static t_stat ng1_set_display(UNIT *uptr, int32 val, CONST char *cptr, void *desc);
static t_stat ng1_show_display(FILE *st, UNIT *uptr, int32 val, CONST void *desc);
static t_stat ng1_set_depth(UNIT *uptr, int32 val, CONST char *cptr, void *desc);
static t_stat ng1_show_depth(FILE *st, UNIT *uptr, int32 val, CONST void *desc);
static t_stat ng1_set_capture(UNIT *uptr, int32 val, CONST char *cptr, void *desc);
static t_stat ng1_set_snapshot(UNIT *uptr, int32 val, CONST char *cptr, void *desc);

static UNIT ng1_unit = { UDATA(&ng1_svc, 0, 0), 16667 };

static REG ng1_reg[] = {
    { FLDATA(WINDOW, ng1.window_en, 0) },
    { FLDATA(CAPTURE, ng1.capture_en, 0) },
    { FLDATA(8BIT, ng1.is_8bit, 0) },
    { DRDATA(DRAW_OPS, ng1.draw_ops, 32) },
    { DRDATA(PIXELS, ng1.pixels_written, 32) },
    { HRDATA(VC2_CENTRY, ng1.vc2_regs[VC2_IREG_CENTRY], 16) },
    { HRDATA(VC2_CTRL, ng1.vc2_regs[VC2_IREG_CONTROL], 16) },
    { HRDATA(VC2_CURSX, ng1.vc2_regs[VC2_IREG_CURSX], 16) },
    { HRDATA(VC2_CURSY, ng1.vc2_regs[VC2_IREG_CURSY], 16) },
    { HRDATA(VC2_RADDR, ng1.vc2_regs[VC2_IREG_RADDR], 16) },
    { NULL }
};

static const char *ng1_description(DEVICE *dptr)
{
    (void)dptr;
    return "SGI Newport (NG1 / XL) 24-bit GIO64 Graphics Board (REX3/VC2/CMAP/XMAP9, PA 0x1F0F0000, S/N NG1-XL24)";
}

static MTAB ng1_mod[] = {
    { MTAB_XTD | MTAB_VDV, 0, "DISPLAY", NULL, NULL, &ng1_show_display, NULL, "Show video window status" },
    { MTAB_XTD | MTAB_VDV, 1, NULL, "WINDOW",   &ng1_set_display, NULL, NULL, "Enable SDL2 display window" },
    { MTAB_XTD | MTAB_VDV, 0, NULL, "HEADLESS", &ng1_set_display, NULL, NULL, "Use headless framebuffer" },
    { MTAB_XTD | MTAB_VDV, 1, NULL, "CAPTURE",  &ng1_set_capture, NULL, NULL, "Capture mouse/keyboard in SDL2 window" },
    { MTAB_XTD | MTAB_VDV, 0, NULL, "NOCAPTURE",&ng1_set_capture, NULL, NULL, "Do not capture mouse in SDL2 window" },
    { MTAB_XTD | MTAB_VDV, 1, NULL, "8BIT",     &ng1_set_depth,   NULL, NULL, "Configure as Indy 8-bit" },
    { MTAB_XTD | MTAB_VDV, 0, NULL, "24BIT",    &ng1_set_depth,   NULL, NULL, "Configure as Indy 24-bit" },
    { MTAB_XTD | MTAB_VDV, 0, "DEPTH", NULL, NULL, &ng1_show_depth, NULL, "Show color depth" },
    { MTAB_XTD | MTAB_VDV | MTAB_VALR, 0, NULL, "SNAPSHOT", &ng1_set_snapshot, NULL, NULL, "Save VRAM+cursor PPM snapshot" },
    { 0 }
};

static DEBTAB ng1_deb[] = {
    { "NG1", 0x01, "REX3/DCB/VC2/CMAP/XMAP9 register accesses" },
    { NULL, 0 }
};

DEVICE ng1_dev = {
    "NG1", &ng1_unit, ng1_reg, ng1_mod,
    1, 16, 32, 1, 16, 8,
    NULL, NULL, &ng1_reset,
    NULL, NULL, NULL,
    NULL, DEV_DISABLE | DEV_DEBUG, 0, ng1_deb,
    NULL, NULL, NULL, NULL, NULL, &ng1_description
};

static void ng1_ensure_vram(void)
{
    if (ng1.vram == NULL)
        ng1.vram = (uint32 *)calloc(NG1_W * NG1_H, sizeof(uint32));
    if (ng1.cid == NULL)
        ng1.cid = (uint8 *)calloc(NG1_W * NG1_H, sizeof(uint8));
    if (ng1.pup == NULL)
        ng1.pup = (uint8 *)calloc(NG1_W * NG1_H, sizeof(uint8));
}

static int32 ng1_sx(uint32 reg)
{
    int32 v = (int32)(int16)((reg >> 16) & 0xFFFFu);
    int32 wx = (int32)(int16)((ng1.xywin >> 16) & 0xFFFFu);
    int32 base = (wx >= 0x1008) ? 0x1008 : 0x1000;
    return v + (wx - base);
}

static int32 ng1_sy(uint32 reg)
{
    int32 v = (int32)(int16)(reg & 0xFFFFu);
    int32 wy = (int32)(int16)(ng1.xywin & 0xFFFFu);
    return v + (wy - 0x1000);
}

static uint32 ng1_bbggrr_to_rgb(uint32 v)
{
    return 0x80000000u | ((v & 0xFFu) << 16) | (v & 0x0000FF00u) | ((v >> 16) & 0xFFu);
}

static uint32 ng1_logicop(uint32 lo, uint32 s, uint32 d)
{
    switch (lo & 0x0Fu) {
    case 0u:  return 0u;
    case 1u:  return s & d;
    case 2u:  return s & ~d;
    case 3u:  return s;
    case 4u:  return ~s & d;
    case 5u:  return d;
    case 6u:  return s ^ d;
    case 7u:  return s | d;
    case 8u:  return ~(s | d);
    case 9u:  return ~(s ^ d);
    case 10u: return ~d;
    case 11u: return s | ~d;
    case 12u: return ~s;
    case 13u: return ~s | d;
    case 14u: return ~(s & d);
    default:  return ~0u;
    }
}

static uint32 ng1_depth_mask(void)
{
    if (ng1.drawmode1 & REX3_DM1_RGBMODE)
        return 0x00FFFFFFu;
    switch (ng1.drawmode1 & REX3_DM1_DD_MASK) {
    case REX3_DM1_DD4:  return 0x0000000Fu;
    case REX3_DM1_DD8:  return 0x000000FFu;
    case REX3_DM1_DD12: return 0x00000FFFu;
    default:            return 0x00FFFFFFu;
    }
}

static uint32 ng1_apply_vram(uint32 dst, uint32 src, t_bool preserve_src_tag)
{
    t_bool rgb_mode;
    uint32 dmask, eff_mask, lo, d, s, r, out, tag;

    if (ng1.drawmode1 & REX3_DM1_FASTCLEAR)
        return src;

    rgb_mode = ((ng1.drawmode1 & REX3_DM1_RGBMODE) != 0u);
    dmask = ng1_depth_mask();
    eff_mask = ng1.wrmask & dmask;
    if (eff_mask == 0u)
        return dst;

    lo = (ng1.drawmode1 >> REX3_DM1_LO_SHIFT) & 0x0Fu;
    if (lo == 3u && eff_mask == dmask) {
        if (preserve_src_tag && !rgb_mode && dmask == 0x00FFFFFFu)
            return src;
        return (rgb_mode ? 0x80000000u : 0u) | (src & dmask);
    }

    d = dst & dmask;
    s = src & dmask;
    r = ng1_logicop(lo, s, d);
    out = (d & ~eff_mask) | (r & eff_mask);
    tag = rgb_mode ? 0x80000000u : ((eff_mask != dmask && (dst & 0x80000000u)) ? 0x80000000u : 0u);
    return tag | (out & dmask);
}

static uint8 ng1_apply_byte(uint8 dst, uint8 src, uint8 mask_limit)
{
    uint8 eff = (uint8)(ng1.wrmask & mask_limit);
    uint32 lo;
    uint8 r;

    if (eff == 0u)
        return dst;
    if (ng1.drawmode1 & REX3_DM1_FASTCLEAR)
        return (uint8)((dst & ~eff) | (src & eff));
    lo = (ng1.drawmode1 >> REX3_DM1_LO_SHIFT) & 0x0Fu;
    r = (uint8)ng1_logicop(lo, src, dst);
    return (uint8)((dst & ~eff) | (r & eff));
}

static uint32 ng1_cur_color(void)
{
    if (ng1.drawmode1 & REX3_DM1_FASTCLEAR) {
        if (ng1.drawmode1 & REX3_DM1_RGBMODE)
            return ng1_bbggrr_to_rgb(ng1.colorvram);
        return ng1.colorvram & 0x1FFFu;
    }
    if (ng1.drawmode1 & REX3_DM1_RGBMODE) {
        uint32 r = (ng1.colorred >> 11) & 0xFFu;
        uint32 g = (ng1.colorgrn >> 11) & 0xFFu;
        uint32 b = (ng1.colorblue >> 11) & 0xFFu;
        return 0x80000000u | (r << 16) | (g << 8) | b;
    }
    return ng1.colori & 0x1FFFu;
}

static uint32 ng1_resolve_pixel(uint32 pix, uint8 cid, uint8 pup)
{
    uint32 idx;
    if (pup != 0u) {
        uint8 pval = (pup & 0x03u) ? (pup & 0x03u) : ((pup >> 2) & 0x03u);
        if (pval == 0u)
            pval = (pup >> 6) & 0x03u;
        if (pval != 0u) {
            uint32 pidx = (((uint32)ng1.xmap_pup_cmap_msb << 5) | (uint32)pval) & 0x1FFFu;
            uint32 prgb = ng1.cmap[pidx];
            if (prgb == 0u)
                prgb = ng1.cmap[pval];
            return prgb;
        }
    }
    if (pix & 0x80000000u)
        return pix & 0x00FFFFFFu;
    idx = pix & 0x1FFFu;
    {
        uint32 mode = ng1.xmap_modes[cid & 0x1Fu];
        /* XMAP9 mode bits [7:3] select the 256-entry CMAP bank (0..31) */
        uint32 bank = (mode >> 3) & 0x1Fu;
        if (bank != 0u) {
            uint32 bidx = ((bank << 8) | (pix & 0xFFu)) & 0x1FFFu;
            if (ng1.cmap[bidx] != 0u || (pix & 0xFFu) == 0u)
                return ng1.cmap[bidx];
        }
        if ((mode & 0x00FF0000u) != 0u &&
            ng1.cmap[idx] == 0u && ng1.cmap[0x1200u | (pix & 0xFFu)] != 0u)
            return ng1.cmap[0x1200u | (pix & 0xFFu)];
    }
    return ng1.cmap[idx];
}

static uint32 ng1_cursor_rgb(uint8 cval)
{
    uint32 cidx = (((uint32)ng1.xmap_curs_cmap_msb << 5) | (uint32)cval) & 0x1FFFu;
    uint32 crgb = ng1.cmap[cidx];
    if (crgb == 0u && cval != 3u)
        crgb = (cval == 1u) ? 0xFF0000u : 0xFFFFFFu;
    return crgb;
}

static t_bool ng1_clipped(int32 x, int32 y)
{
    if ((ng1.clipmode & 0x01u) == 0u)
        return FALSE;
    if (ng1.smask0x != 0u) {
        int32 xmin = (int32)(int16)((ng1.smask0x >> 16) & 0xFFFFu);
        int32 xmax = (int32)(int16)(ng1.smask0x & 0xFFFFu);
        if (x < xmin || x > xmax)
            return TRUE;
    }
    if (ng1.smask0y != 0u) {
        int32 ymin = (int32)(int16)((ng1.smask0y >> 16) & 0xFFFFu);
        int32 ymax = (int32)(int16)(ng1.smask0y & 0xFFFFu);
        if (y < ymin || y > ymax)
            return TRUE;
    }
    return FALSE;
}

static void ng1_plot(int32 x, int32 y, uint32 pix)
{
    uint32 planes = ng1.drawmode1 & REX3_DM1_PLANES_MASK;
    uint32 idx;
    if (x < 0 || x >= (int32)NG1_W || y < 0 || y >= (int32)NG1_H || ng1_clipped(x, y))
        return;
    ng1_ensure_vram();
    if (ng1.vram == NULL)
        return;
    idx = (uint32)y * NG1_W + (uint32)x;
    if (planes == 6u) {
        if (ng1.cid != NULL)
            ng1.cid[idx] = ng1_apply_byte(ng1.cid[idx], (uint8)(pix & 0xFFu), 0xFFu);
    } else if (planes == 5u) {
        if (ng1.pup != NULL)
            ng1.pup[idx] = ng1_apply_byte(ng1.pup[idx], (uint8)(pix & 0xFFu), 0xFFu);
    } else if (planes == 1u || planes == 2u) {
        ng1.vram[idx] = ng1_apply_vram(ng1.vram[idx], pix, FALSE);
    }
    ng1.dirty[y] = TRUE;
    ng1.pixels_written++;
}

static void ng1_exec_go(void)
{
    uint32 op = ng1.drawmode0 & REX3_DM0_OP_MASK;
    uint32 planes = ng1.drawmode1 & REX3_DM1_PLANES_MASK;
    int32 x0 = (int32)(int16)(ng1.xstart & 0xFFFFu);
    int32 y0 = (int32)(int16)(ng1.ystart & 0xFFFFu);
    int32 x1 = (int32)(int16)(ng1.xend & 0xFFFFu);
    int32 y1 = (int32)(int16)(ng1.yend & 0xFFFFu);
    int32 x, y;

    ng1.draw_ops++;
    if (planes != 1u && planes != 2u && planes != 5u && planes != 6u)
        return;
    ng1_ensure_vram();
    if (ng1.vram == NULL || ng1.cid == NULL || ng1.pup == NULL)
        return;

    if (op == REX3_DM0_DRAW) {
        if (ng1.drawmode0 & REX3_DM0_HOSTDATA) {
            ng1.pio_x0 = (x0 < x1) ? x0 : x1;
            ng1.pio_y0 = (y0 < y1) ? y0 : y1;
            ng1.pio_x1 = (x0 > x1) ? x0 : x1;
            ng1.pio_y1 = (y0 > y1) ? y0 : y1;
            ng1.pio_x = ng1.pio_x0;
            ng1.pio_y = ng1.pio_y0;
            ng1.pio_active = TRUE;
            return;
        }
        if ((ng1.drawmode0 & REX3_DM0_L32) &&
            ((ng1.drawmode0 & REX3_DM0_ADDR_MASK) == REX3_DM0_BLOCK ||
             (ng1.drawmode0 & REX3_DM0_ADDR_MASK) == 0u)) {
            uint32 fg = ng1_cur_color();
            uint32 bg = (ng1.drawmode1 & REX3_DM1_RGBMODE)
                ? ng1_bbggrr_to_rgb(ng1.colorback)
                : (ng1.colorback & 0x1FFFu);
            t_bool zopq = ((ng1.drawmode0 & REX3_DM0_ZOPQ) != 0u);
            int32 lx0 = (x0 < x1) ? x0 : x1;
            int32 lx1 = (x0 > x1) ? x0 : x1;
            int32 bit = 31;
            for (x = lx0; x <= lx1 && bit >= 0; x++, bit--) {
                if ((ng1.zpattern >> bit) & 1u)
                    ng1_plot(x, y0, fg);
                else if (zopq)
                    ng1_plot(x, y0, bg);
            }
            if (lx0 + 31 < lx1) {
                ng1.xstart = (uint32)(lx0 + 32);
            } else {
                ng1.xstart = ng1.xsave;
                ng1.ystart = (uint32)(y0 + 1);
            }
            return;
        }
        if ((ng1.drawmode0 & REX3_DM0_ADDR_MASK) == REX3_DM0_BLOCK) {
            uint32 rgb = ng1_cur_color();
            int32 lx0 = (x0 < x1) ? x0 : x1;
            int32 lx1 = (x0 > x1) ? x0 : x1;
            int32 ly0 = (y0 < y1) ? y0 : y1;
            int32 ly1 = (y0 > y1) ? y0 : y1;
            if (lx0 < 0) lx0 = 0;
            if (ly0 < 0) ly0 = 0;
            if (lx1 >= (int32)NG1_W) lx1 = (int32)NG1_W - 1;
            if (ly1 >= (int32)NG1_H) ly1 = (int32)NG1_H - 1;
            if (planes == 6u) {
                uint8 cid_val = (uint8)(rgb & 0x1Fu);
                for (y = ly0; y <= ly1; y++) {
                    uint8 *crow = &ng1.cid[(uint32)y * NG1_W];
                    for (x = lx0; x <= lx1; x++)
                        crow[x] = ng1_apply_byte(crow[x], cid_val, 0xFFu);
                    ng1.dirty[y] = TRUE;
                }
            } else if (planes == 5u) {
                uint8 pup_val = (uint8)(rgb & 0xFFu);
                for (y = ly0; y <= ly1; y++) {
                    uint8 *prow = &ng1.pup[(uint32)y * NG1_W];
                    for (x = lx0; x <= lx1; x++)
                        prow[x] = ng1_apply_byte(prow[x], pup_val, 0xFFu);
                    ng1.dirty[y] = TRUE;
                }
            } else {
                uint32 dmask = ng1_depth_mask();
                uint32 lo = (ng1.drawmode1 >> REX3_DM1_LO_SHIFT) & 0x0Fu;
                t_bool fast_src = ((ng1.drawmode1 & REX3_DM1_FASTCLEAR) != 0u) ||
                                  (lo == 3u && (ng1.wrmask & dmask) == dmask);
                uint32 fast_pix = ((ng1.drawmode1 & REX3_DM1_FASTCLEAR) != 0u)
                    ? rgb : (((ng1.drawmode1 & REX3_DM1_RGBMODE) ? 0x80000000u : 0u) | (rgb & dmask));
                for (y = ly0; y <= ly1; y++) {
                    uint32 *row = &ng1.vram[(uint32)y * NG1_W];
                    if (fast_src) {
                        for (x = lx0; x <= lx1; x++)
                            row[x] = fast_pix;
                    } else {
                        for (x = lx0; x <= lx1; x++)
                            row[x] = ng1_apply_vram(row[x], rgb, FALSE);
                    }
                    ng1.dirty[y] = TRUE;
                    if (lx1 >= lx0)
                        ng1.pixels_written += (uint32)(lx1 - lx0 + 1);
                }
            }
        } else if ((ng1.drawmode0 & REX3_DM0_ADDR_MASK) == 0u) {
            /* Horizontal SPAN at y0 */
            uint32 rgb = ng1_cur_color();
            int32 lx0 = (x0 < x1) ? x0 : x1;
            int32 lx1 = (x0 > x1) ? x0 : x1;
            if (y0 >= 0 && y0 < (int32)NG1_H) {
                if (lx0 < 0) lx0 = 0;
                if (lx1 >= (int32)NG1_W) lx1 = (int32)NG1_W - 1;
                if (planes == 6u) {
                    uint8 cid_val = (uint8)(rgb & 0x1Fu);
                    uint8 *crow = &ng1.cid[(uint32)y0 * NG1_W];
                    for (x = lx0; x <= lx1; x++)
                        crow[x] = ng1_apply_byte(crow[x], cid_val, 0xFFu);
                    ng1.dirty[y0] = TRUE;
                } else if (planes == 5u) {
                    uint8 pup_val = (uint8)(rgb & 0xFFu);
                    uint8 *prow = &ng1.pup[(uint32)y0 * NG1_W];
                    for (x = lx0; x <= lx1; x++)
                        prow[x] = ng1_apply_byte(prow[x], pup_val, 0xFFu);
                    ng1.dirty[y0] = TRUE;
                } else {
                    uint32 *row = &ng1.vram[(uint32)y0 * NG1_W];
                    for (x = lx0; x <= lx1; x++)
                        row[x] = ng1_apply_vram(row[x], rgb, FALSE);
                    ng1.dirty[y0] = TRUE;
                    if (lx1 >= lx0)
                        ng1.pixels_written += (uint32)(lx1 - lx0 + 1);
                }
            }
        } else {
            /* Bresenham / vector line */
            uint32 rgb = ng1_cur_color();
            int32 dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
            int32 dy = (y1 > y0) ? (y1 - y0) : (y0 - y1);
            int32 sx = (x0 < x1) ? 1 : -1;
            int32 sy = (y0 < y1) ? 1 : -1;
            int32 err = dx - dy;
            int32 steps = 0;
            x = x0;
            y = y0;
            while (steps++ < 4096) {
                int32 e2;
                ng1_plot(x, y, rgb);
                if (x == x1 && y == y1)
                    break;
                e2 = 2 * err;
                if (e2 > -dy) { err -= dy; x += sx; }
                if (e2 < dx)  { err += dx; y += sy; }
            }
        }
    } else if (op == REX3_DM0_READ) {
        ng1.pio_x0 = (x0 < x1) ? x0 : x1;
        ng1.pio_y0 = (y0 < y1) ? y0 : y1;
        ng1.pio_x1 = (x0 > x1) ? x0 : x1;
        ng1.pio_y1 = (y0 > y1) ? y0 : y1;
        ng1.pio_x = ng1.pio_x0;
        ng1.pio_y = ng1.pio_y0;
        ng1.pio_active = TRUE;
    } else if (op == REX3_DM0_SCR2SCR) {
        int32 dx = (int32)(int16)((ng1.xymove >> 16) & 0xFFFFu);
        int32 dy = (int32)(int16)(ng1.xymove & 0xFFFFu);
        int32 lx0 = (x0 < x1) ? x0 : x1;
        int32 lx1 = (x0 > x1) ? x0 : x1;
        int32 ly0 = (y0 < y1) ? y0 : y1;
        int32 ly1 = (y0 > y1) ? y0 : y1;
        int32 y_start = (dy > 0) ? ly1 : ly0;
        int32 y_end   = (dy > 0) ? (ly0 - 1) : (ly1 + 1);
        int32 y_step  = (dy > 0) ? -1 : 1;
        int32 x_start = (dx > 0) ? lx1 : lx0;
        int32 x_end   = (dx > 0) ? (lx0 - 1) : (lx1 + 1);
        int32 x_step  = (dx > 0) ? -1 : 1;

        for (y = y_start; y != y_end; y += y_step) {
            int32 sy_dst = y + dy;
            if (y < 0 || y >= (int32)NG1_H || sy_dst < 0 || sy_dst >= (int32)NG1_H)
                continue;
            for (x = x_start; x != x_end; x += x_step) {
                int32 sx_dst = x + dx;
                if (x < 0 || x >= (int32)NG1_W || sx_dst < 0 || sx_dst >= (int32)NG1_W)
                    continue;
                if (planes == 6u) {
                    uint32 dst_idx = (uint32)sy_dst * NG1_W + (uint32)sx_dst;
                    ng1.cid[dst_idx] = ng1_apply_byte(ng1.cid[dst_idx],
                        ng1.cid[(uint32)y * NG1_W + (uint32)x], 0xFFu);
                } else if (planes == 5u) {
                    uint32 dst_idx = (uint32)sy_dst * NG1_W + (uint32)sx_dst;
                    ng1.pup[dst_idx] = ng1_apply_byte(ng1.pup[dst_idx],
                        ng1.pup[(uint32)y * NG1_W + (uint32)x], 0xFFu);
                } else {
                    uint32 dst_idx = (uint32)sy_dst * NG1_W + (uint32)sx_dst;
                    ng1.vram[dst_idx] = ng1_apply_vram(ng1.vram[dst_idx],
                        ng1.vram[(uint32)y * NG1_W + (uint32)x], TRUE);
                    ng1.pixels_written++;
                }
            }
            ng1.dirty[sy_dst] = TRUE;
        }
    }
}

static void ng1_host_write(uint32 val)
{
    uint32 fg = ng1_cur_color();
    uint32 bg = ng1.colorback & 0x00FFFFFFu;
    int32 i;

    if (!ng1.pio_active)
        return;

    if ((ng1.drawmode1 & REX3_DM1_PACKED) || (ng1.drawmode0 & REX3_DM0_HOSTDATA)) {
        /* 8-bit or 24-bit pixel data */
        if (ng1.drawmode1 & REX3_DM1_RGBMODE) {
            ng1_plot(ng1.pio_x, ng1.pio_y, ng1_bbggrr_to_rgb(val));
            if (++ng1.pio_x > ng1.pio_x1) {
                ng1.pio_x = ng1.pio_x0;
                if (++ng1.pio_y > ng1.pio_y1)
                    ng1.pio_active = FALSE;
            }
        } else {
            for (i = 24; i >= 0 && ng1.pio_active; i -= 8) {
                uint8 idx = (uint8)((val >> i) & 0xFFu);
                ng1_plot(ng1.pio_x, ng1.pio_y, (uint32)idx);
                if (++ng1.pio_x > ng1.pio_x1) {
                    ng1.pio_x = ng1.pio_x0;
                    if (++ng1.pio_y > ng1.pio_y1)
                        ng1.pio_active = FALSE;
                    break;
                }
            }
        }
    } else {
        /* 1-bit monochrome bitmap/font expansion */
        for (i = 31; i >= 0 && ng1.pio_active; i--) {
            uint32 bit = (val >> i) & 1u;
            ng1_plot(ng1.pio_x, ng1.pio_y, bit ? fg : bg);
            if (++ng1.pio_x > ng1.pio_x1) {
                ng1.pio_x = ng1.pio_x0;
                if (++ng1.pio_y > ng1.pio_y1)
                    ng1.pio_active = FALSE;
                break;
            }
        }
    }
}

static uint32 ng1_dcb_read(void)
{
    uint32 crs = (ng1.dcbmode >> 4) & 0x07u;
    uint32 addr = (ng1.dcbmode >> 7) & 0x0Fu;
    uint32 v = 0;

    if (addr == DCB_VC2) {
        if (crs == 0)
            v = ng1.vc2_reg_idx;
        else if (crs == 1) {
            uint8 r = ng1.vc2_reg_idx & 0x3Fu;
            v = ng1.vc2_regs[r];
            if (r == 0x1Fu)
                v = (v & ~0x00E0u) | 0x0020u;
        } else if (crs == 3) {
            uint16 raddr = ng1.vc2_regs[VC2_IREG_RADDR];
            v = ((uint32)ng1.vc2_ram[(raddr * 2u) & 0x7FFEu] << 8) |
                 (uint32)ng1.vc2_ram[(raddr * 2u + 1u) & 0x7FFFu];
            ng1.vc2_regs[VC2_IREG_RADDR] = (uint16)(raddr + 1u);
        }
    } else if (addr == DCB_CMAP0 || addr == DCB_CMAP1 || addr == DCB_CMAPALL) {
        if (crs == 0 || crs == 4) v = 0x08u; /* CMAP_STATUS_READY */
        else if (crs == 6) v = ng1.is_8bit ? 0xB5u : 0x35u; /* Board rev 3, bit7=8bit, CMAP rev 5 */
        else if (crs == 3) v = ng1.cmap[ng1.cmap_idx & 0x1FFFu];
    } else if (addr == DCB_XMAP0 || addr == DCB_XMAP1 || addr == DCB_XMAPALL) {
        if (crs == 0)      v = ng1.xmap_cfg;
        else if (crs == 1) v = 0x05u; /* Rev 5 */
        else if (crs == 2) v = 0x02u; /* XM9_FIFO_EMPTY */
        else if (crs == 3) v = ng1.xmap_curs_cmap_msb;
        else if (crs == 4) v = ng1.xmap_pup_cmap_msb;
        else if (crs >= 5) v = ng1.xmap_modes[ng1.xmap_mode_idx & 0x1Fu];
    } else if (addr == DCB_BT445) {
        v = ng1.bt445_regs[ng1.bt445_addr];
    }
    {
        uint32 dw = ng1.dcbmode & 3u;
        if (dw == 1u) {
            uint32 b = v & 0xFFu;
            v = (b << 24) | (b << 16) | (b << 8) | b;
        } else if (dw == 2u) {
            uint32 h = v & 0xFFFFu;
            v = (h << 16) | h;
        }
    }
    return v;
}

static void ng1_dcb_write(uint32 val, uint32 access_width)
{
    uint32 crs = (ng1.dcbmode >> 4) & 0x07u;
    uint32 addr = (ng1.dcbmode >> 7) & 0x0Fu;
    uint32 dw = ng1.dcbmode & 3u;
    uint32 width = (dw == 0u) ? 4u : dw;

    if (addr == DCB_VC2) {
        if (crs == 0) {
            if (access_width == 1u)
                ng1.vc2_reg_idx = (uint8)(val & 0x3Fu);
            else if (width == 1u)
                ng1.vc2_reg_idx = (uint8)(((val & 0xFF000000u) ? (val >> 24) : val) & 0x3Fu);
            else if (width == 3u) {
                ng1.vc2_reg_idx = (uint8)((val >> 24) & 0x3Fu);
                ng1.vc2_regs[ng1.vc2_reg_idx & 0x3Fu] = (uint16)((val >> 8) & 0xFFFFu);
            } else {
                ng1.vc2_reg_idx = (uint8)((val >> 16) & 0x3Fu);
                ng1.vc2_regs[ng1.vc2_reg_idx & 0x3Fu] = (uint16)(val & 0xFFFFu);
            }
            if ((ng1.vc2_reg_idx & 0x3Fu) == 0x1Fu)
                ng1.vc2_regs[0x1Fu] = (ng1.vc2_regs[0x1Fu] & ~0x00E0u) | 0x0020u;
        } else if (crs == 1) {
            uint8 r = ng1.vc2_reg_idx & 0x3Fu;
            uint16 wv = (access_width == 4u && width == 2u && (val & 0xFFFF0000u) != 0u)
                ? (uint16)((val >> 16) & 0xFFFFu) : (uint16)(val & 0xFFFFu);
            if (r == 0x1Fu)
                wv = (wv & ~0x00E0u) | 0x0020u;
            ng1.vc2_regs[r] = wv;
        } else if (crs == 3) {
            uint16 raddr = ng1.vc2_regs[VC2_IREG_RADDR];
            uint16 wv = (access_width == 4u && width == 2u && (val & 0xFFFF0000u) != 0u)
                ? (uint16)((val >> 16) & 0xFFFFu) : (uint16)(val & 0xFFFFu);
            uint32 a = (raddr * 2u) & 0x7FFEu;
            ng1.vc2_ram[a] = (uint8)((wv >> 8) & 0xFFu);
            ng1.vc2_ram[a + 1u] = (uint8)(wv & 0xFFu);
            ng1.vc2_regs[VC2_IREG_RADDR] = (uint16)(raddr + 1u);
        }
    } else if (addr == DCB_CMAP0 || addr == DCB_CMAP1 || addr == DCB_CMAPALL) {
        if (crs == 0) {
            uint16 idx = (access_width == 4u && width == 2u && (val & 0xFFFF0000u) != 0u)
                ? (uint16)((val >> 16) & 0x1FFFu) : (uint16)(val & 0x1FFFu);
            ng1.cmap_idx = idx;
            ng1.cmap_rgb_byte = 0;
        } else if (crs == 2) {
            if (width >= 3u) {
                uint32 rgb = (width == 3u) ? ((val >> 8) & 0x00FFFFFFu) : (val & 0x00FFFFFFu);
                ng1.cmap[ng1.cmap_idx & 0x1FFFu] = rgb;
                ng1.cmap_idx++;
            } else {
                ng1.cmap_rgb_accum = (ng1.cmap_rgb_accum << 8) | (val & 0xFFu);
                if (++ng1.cmap_rgb_byte >= 3u) {
                    ng1.cmap[ng1.cmap_idx & 0x1FFFu] = ng1.cmap_rgb_accum & 0x00FFFFFFu;
                    ng1.cmap_idx++;
                    ng1.cmap_rgb_byte = 0;
                }
            }
            memset(ng1.dirty, 1, sizeof(ng1.dirty));
        }
    } else if (addr == DCB_XMAP0 || addr == DCB_XMAP1 || addr == DCB_XMAPALL) {
        static uint32 xmap_dbg_cnt = 0;
        if (xmap_dbg_cnt < 200u) {
            xmap_dbg_cnt++;
            sim_debug(0x01, &ng1_dev, "XMAP_W addr=%u crs=%u dw=%u aw=%u val=0x%08X mode_idx=%u\n",
                      addr, crs, dw, access_width, val, ng1.xmap_mode_idx);
        }
        if (crs == 0)      ng1.xmap_cfg = (uint8)(val & 0xFFu);
        else if (crs == 3) ng1.xmap_curs_cmap_msb = (uint8)(val & 0xFFu);
        else if (crs == 4) ng1.xmap_pup_cmap_msb = (uint8)(val & 0xFFu);
        else if (crs == 5) {
            if (width == 4u || access_width == 4u) {
                uint8 idx = (uint8)((val >> 24) & 0x1Fu);
                ng1.xmap_modes[idx] = val & 0x00FFFFFFu;
            } else {
                ng1.xmap_modes[ng1.xmap_mode_idx & 0x1Fu] = val & 0x00FFFFFFu;
            }
            memset(ng1.dirty, 1, sizeof(ng1.dirty));
        } else if (crs == 7) {
            ng1.xmap_mode_idx = (uint8)((val >> 2) & 0x1Fu);
        }
    } else if (addr == DCB_BT445) {
        if (crs == 0)      ng1.bt445_addr = (uint8)(val & 0xFFu);
        else               ng1.bt445_regs[ng1.bt445_addr++] = (uint8)(val & 0xFFu);
    }
}

static uint32 ng1_host_read(void)
{
    uint32 v = 0;
    if (!ng1.pio_active || ng1.vram == NULL)
        return 0;
    if (ng1.pio_x >= 0 && ng1.pio_x < (int32)NG1_W &&
        ng1.pio_y >= 0 && ng1.pio_y < (int32)NG1_H) {
        uint32 pix = ng1.vram[(uint32)ng1.pio_y * NG1_W + (uint32)ng1.pio_x];
        if (ng1.drawmode1 & REX3_DM1_RGBMODE)
            v = ((pix & 0xFFu) << 16) | (pix & 0x0000FF00u) | ((pix >> 16) & 0xFFu);
        else
            v = pix & 0x1FFFu;
    }
    if (++ng1.pio_x > ng1.pio_x1) {
        ng1.pio_x = ng1.pio_x0;
        if (++ng1.pio_y > ng1.pio_y1)
            ng1.pio_active = FALSE;
    }
    return v;
}

uint32 ip22_ng1_read(uint32 off, uint32 width)
{
    uint32 reg = off & 0xFFFCu;
    uint32 v = 0;
    (void)width;

    switch (reg) {
    case 0x0000u: v = ng1.drawmode1; break;
    case 0x0004u: v = ng1.drawmode0; break;
    case 0x0100u:
    case 0x0148u: v = ng1.xstart_raw; break;
    case 0x0230u:
    case 0x0234u: v = ng1_host_read(); break;
    case 0x0238u:
    case 0x1340u: v = ng1.dcbmode; break;
    case 0x0240u:
    case 0x1348u: v = ng1_dcb_read(); break;
    case 0x0244u:
    case 0x134Cu: v = ng1.dcbdata1; break;
    case 0x1320u: v = ng1.topscan; break;
    case 0x1324u: v = ng1.xywin; break;
    case 0x1328u: v = ng1.clipmode; break;
    case 0x1330u: v = ng1.config; break;
    case 0x1338u: v = ng1.status; break;
    case 0x133Cu: v = ng1.ustat; break;
    default:
        v = 0;
        break;
    }

    if (width == 1u) {
        if (reg == 0x0240u || reg == 0x1348u)
            v = v & 0xFFu;
        else
            v = (v >> (24u - 8u * (off & 3u))) & 0xFFu;
    } else if (width == 2u) {
        if (reg == 0x0240u || reg == 0x1348u)
            v = v & 0xFFFFu;
        else
            v = (off & 2u) ? (v & 0xFFFFu) : ((v >> 16) & 0xFFFFu);
    }

    if (ng1.dbg_cnt < 400u) {
        ng1.dbg_cnt++;
        sim_debug(0x01, &ng1_dev, "NG1 R off=0x%04X w=%u -> 0x%08X\n", reg, width, v);
    }
    return v;
}

void ip22_ng1_write(uint32 off, uint32 width, uint32 val)
{
    t_bool is_go = ((off & 0x0800u) != 0);
    uint32 reg = off & 0x17FCu;
    (void)width;

    if (ng1.dbg_cnt < 2000u) {
        ng1.dbg_cnt++;
        sim_debug(0x01, &ng1_dev, "NG1 W off=0x%04X%s val=0x%08X\n",
                  reg, is_go ? " (GO)" : "", val);
    }

    switch (reg) {
    case 0x0000u: ng1.drawmode1 = val; break;
    case 0x0004u: ng1.drawmode0 = val; ng1.pio_active = FALSE; break;
    case 0x0008u: ng1.lsmode = val; break;
    case 0x000Cu: ng1.lspattern = val; break;
    case 0x0010u: ng1.lspatsave = val; break;
    case 0x0014u: ng1.zpattern = val; break;
    case 0x0018u: ng1.colorback = val; break;
    case 0x001Cu: ng1.colorvram = val; break;
    case 0x0020u: ng1.alpharef = val; break;
    case 0x0028u: ng1.smask0x = val; break;
    case 0x002Cu: ng1.smask0y = val; break;
    case 0x0100u: ng1.xstart_raw = val; ng1.xstart = (val >> 11) & 0xFFFFu; ng1.xsave = ng1.xstart; ng1.pio_active = FALSE; break;
    case 0x0148u: ng1.xstart = val & 0xFFFFu; ng1.xsave = ng1.xstart; ng1.xstart_raw = (val & 0xFFFFu) << 11; ng1.pio_active = FALSE; break;
    case 0x0104u: ng1.ystart = (val >> 11) & 0xFFFFu; ng1.pio_active = FALSE; break;
    case 0x0108u: ng1.xend = (val >> 11) & 0xFFFFu; ng1.pio_active = FALSE; break;
    case 0x010Cu: ng1.yend = (val >> 11) & 0xFFFFu; ng1.pio_active = FALSE; break;
    case 0x0110u: ng1.xsave = val; break;
    case 0x0114u: ng1.xymove = val; break;
    case 0x0150u:
        ng1.xstart = (uint32)ng1_sx(val);
        ng1.xsave = ng1.xstart;
        ng1.ystart = (uint32)ng1_sy(val);
        ng1.pio_active = FALSE;
        break;
    case 0x0154u:
        ng1.xend   = (uint32)ng1_sx(val);
        ng1.yend   = (uint32)ng1_sy(val);
        ng1.pio_active = FALSE;
        break;
    case 0x0200u: ng1.colorred = val; break;
    case 0x0204u: ng1.coloralpha = val; break;
    case 0x0208u: ng1.colorgrn = val; break;
    case 0x020Cu: ng1.colorblue = val; break;
    case 0x0220u: ng1.wrmask = val; break;
    case 0x0224u: ng1.colori = val; break;
    case 0x0228u: ng1.colorx = val; break;
    case 0x0234u: /* hostrw1: latch low 32 bits; only emit if go */
        ng1.hostrw1 = val;
        if (!is_go)
            return;
        /* fall through */
    case 0x0230u: /* hostrw0: emit high 32 bits, then latched hostrw1 when RWDBL */
        if (!ng1.pio_active && (ng1.drawmode0 & REX3_DM0_HOSTDATA)) {
            int32 x0 = (int32)(int16)(ng1.xstart & 0xFFFFu);
            int32 y0 = (int32)(int16)(ng1.ystart & 0xFFFFu);
            int32 x1 = (int32)(int16)(ng1.xend & 0xFFFFu);
            int32 y1 = (int32)(int16)(ng1.yend & 0xFFFFu);
            ng1.pio_x0 = (x0 < x1) ? x0 : x1;
            ng1.pio_y0 = (y0 < y1) ? y0 : y1;
            ng1.pio_x1 = (x0 > x1) ? x0 : x1;
            ng1.pio_y1 = (y0 > y1) ? y0 : y1;
            ng1.pio_x = ng1.pio_x0;
            ng1.pio_y = ng1.pio_y0;
            ng1.pio_active = TRUE;
        }
        {
            int32 start_y = ng1.pio_y;
            ng1_host_write(val);
            if (reg == 0x0230u && (ng1.drawmode1 & REX3_DM1_RWDBL) &&
                ng1.pio_active && ng1.pio_y == start_y) {
                ng1_host_write(ng1.hostrw1);
            }
        }
        return;
    case 0x0238u:
    case 0x1340u:
        ng1.dcbmode = val;
        break;
    case 0x0240u:
    case 0x1348u:
        ng1.dcbdata0 = val;
        ng1_dcb_write(val, width);
        break;
    case 0x0244u:
    case 0x134Cu:
        ng1.dcbdata1 = val;
        break;
    case 0x1320u: ng1.topscan = val; break;
    case 0x1324u: ng1.xywin = val; break;
    case 0x1328u: ng1.clipmode = val; break;
    case 0x1330u: ng1.config = val; break;
    case 0x1338u: ng1.status &= ~(val & 0x03u); break;
    default: break;
    }

    if (is_go)
        ng1_exec_go();
}

static t_stat ng1_svc(UNIT *uptr)
{
    ng1.status ^= 0x01u; /* Toggle vertical retrace */
    sim_activate_after(uptr, uptr->wait);

#ifdef USE_SIM_VIDEO
    if (!(ng1_dev.flags & DEV_DIS) && ng1.window_en && !ng1.vid_open) {
        int flags = ng1.capture_en ? SIM_VID_INPUTCAPTURED : 0;
        if (vid_open(&ng1_dev, "SGI Indy Newport (NG1)", NG1_W, NG1_H, flags) == SCPE_OK) {
            ng1.vid_open = TRUE;
            memset(ng1.dirty, 1, sizeof(ng1.dirty));
        }
    }
    if (((ng1_dev.flags & DEV_DIS) || !ng1.window_en) && ng1.vid_open) {
        vid_close();
        ng1.vid_open = FALSE;
    }
    if (ng1.vid_open && ng1.vram != NULL) {
        uint32 y, span = 0;
        t_bool any = FALSE;
        SIM_KEY_EVENT kev;
        SIM_MOUSE_EVENT mev;

        while (vid_poll_kb(&kev) == SCPE_OK)
            ip22_kbc_key_event(kev.key, kev.state);
        {
            int32 acc_dx = 0, acc_dy = 0;
            t_bool last_b1 = FALSE, last_b2 = FALSE, last_b3 = FALSE, have_btn = FALSE;
            while (vid_poll_mouse(&mev) == SCPE_OK) {
                if (have_btn && (mev.b1_state != last_b1 || mev.b2_state != last_b2 || mev.b3_state != last_b3)) {
                    if (acc_dx != 0 || acc_dy != 0) {
                        ip22_kbc_mouse_event(acc_dx, acc_dy, last_b1, last_b2, last_b3);
                        acc_dx = 0;
                        acc_dy = 0;
                    }
                    last_b1 = mev.b1_state;
                    last_b2 = mev.b2_state;
                    last_b3 = mev.b3_state;
                    ip22_kbc_mouse_event(mev.x_rel, mev.y_rel, last_b1, last_b2, last_b3);
                } else {
                    last_b1 = mev.b1_state;
                    last_b2 = mev.b2_state;
                    last_b3 = mev.b3_state;
                    have_btn = TRUE;
                    acc_dx += mev.x_rel;
                    acc_dy += mev.y_rel;
                    if (acc_dx >= 100 || acc_dx <= -100 || acc_dy >= 100 || acc_dy <= -100) {
                        ip22_kbc_mouse_event(acc_dx, acc_dy, last_b1, last_b2, last_b3);
                        acc_dx = 0;
                        acc_dy = 0;
                    }
                }
            }
            if (acc_dx != 0 || acc_dy != 0)
                ip22_kbc_mouse_event(acc_dx, acc_dy, last_b1, last_b2, last_b3);
        }

        static int32 prev_cy = -1, prev_ch = 0;
        t_bool curs_en = ((ng1.vc2_regs[VC2_IREG_CONTROL] & VC2_CTRL_ECDISP) != 0u);
        int32 curs_sz = ((ng1.vc2_regs[VC2_IREG_CONTROL] & VC2_CTRL_ECG64) != 0u) ? 64 : 32;
        int32 cx = (int32)(int16)ng1.vc2_regs[VC2_IREG_CURSX] - (curs_sz - 1);
        int32 cy = (int32)(int16)ng1.vc2_regs[VC2_IREG_CURSY] - (curs_sz - 1);

        if (prev_cy >= 0) {
            int32 py;
            for (py = prev_cy; py < prev_cy + prev_ch; py++) {
                if (py >= 0 && py < (int32)NG1_H)
                    ng1.dirty[py] = TRUE;
            }
        }
        if (curs_en) {
            int32 ny;
            for (ny = cy; ny < cy + curs_sz; ny++) {
                if (ny >= 0 && ny < (int32)NG1_H)
                    ng1.dirty[ny] = TRUE;
            }
            prev_cy = cy;
            prev_ch = curs_sz;
        } else {
            prev_cy = -1;
            prev_ch = 0;
        }

        for (y = 0; y < NG1_H; y++) {
            if (ng1.dirty[y]) {
                uint32 x;
                const uint32 *src = &ng1.vram[y * NG1_W];
                const uint8 *csrc = (ng1.cid != NULL) ? &ng1.cid[y * NG1_W] : NULL;
                const uint8 *psrc = (ng1.pup != NULL) ? &ng1.pup[y * NG1_W] : NULL;
                uint32 *dst = &ng1.scan_buf[y * NG1_W];
                for (x = 0; x < NG1_W; x++) {
                    uint32 rgb = ng1_resolve_pixel(src[x], csrc ? csrc[x] : 0u, psrc ? psrc[x] : 0u);
                    dst[x] = vid_map_rgb((uint8)(rgb >> 16), (uint8)(rgb >> 8), (uint8)rgb);
                }
                if (curs_en && (int32)y >= cy && (int32)y < cy + curs_sz) {
                    int32 row = (int32)y - cy;
                    uint32 centry = (uint32)ng1.vc2_regs[VC2_IREG_CENTRY] * 2u;
                    uint32 row_bytes = (uint32)curs_sz / 8u;
                    uint32 plane_bytes = (uint32)curs_sz * row_bytes;
                    int32 col;
                    for (col = 0; col < curs_sz; col++) {
                        int32 sx = cx + col;
                        if (sx >= 0 && sx < (int32)NG1_W) {
                            uint32 boff = (uint32)row * row_bytes + (uint32)(col >> 3);
                            uint8 bit = (uint8)(0x80u >> (col & 7));
                            uint8 p0 = (ng1.vc2_ram[(centry + boff) & 0x7FFFu] & bit) ? 1u : 0u;
                            uint8 p1 = (ng1.vc2_ram[(centry + plane_bytes + boff) & 0x7FFFu] & bit) ? 1u : 0u;
                            uint8 cval = (uint8)((p1 << 1) | p0);
                            if (cval != 0u) {
                                uint32 crgb = ng1_cursor_rgb(cval);
                                dst[sx] = vid_map_rgb((uint8)(crgb >> 16), (uint8)(crgb >> 8), (uint8)crgb);
                            }
                        }
                    }
                }
                ng1.dirty[y] = FALSE;
                span++;
                any = TRUE;
            } else if (span > 0) {
                vid_draw(0, (int32)(y - span), NG1_W, (int32)span, &ng1.scan_buf[(y - span) * NG1_W]);
                span = 0;
            }
        }
        if (span > 0)
            vid_draw(0, (int32)(NG1_H - span), NG1_W, (int32)span, &ng1.scan_buf[(NG1_H - span) * NG1_W]);
        if (any)
            vid_refresh();
    }
#endif
    return SCPE_OK;
}

static t_stat ng1_set_display(UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
    (void)uptr; (void)cptr; (void)desc;
    ng1.window_en = (val != 0);
    return ng1_reset(&ng1_dev);
}

static t_stat ng1_set_capture(UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
    (void)uptr; (void)cptr; (void)desc;
    ng1.capture_en = (val != 0);
    return ng1_reset(&ng1_dev);
}

static t_stat ng1_show_display(FILE *st, UNIT *uptr, int32 val, CONST void *desc)
{
    (void)uptr; (void)val; (void)desc;
    fprintf(st, "%s (%s)", ng1.window_en ? "WINDOW" : "HEADLESS",
            ng1.vid_open ? "open" : "closed");
    return SCPE_OK;
}

static t_stat ng1_set_depth(UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
    (void)uptr; (void)cptr; (void)desc;
    ng1.is_8bit = (val != 0);
    ng1.xmap_cfg = ng1.is_8bit ? 0x01u : 0x00u;
    return SCPE_OK;
}

static t_stat ng1_show_depth(FILE *st, UNIT *uptr, int32 val, CONST void *desc)
{
    (void)uptr; (void)val; (void)desc;
    fprintf(st, "%s", ng1.is_8bit ? "8BIT" : "24BIT");
    return SCPE_OK;
}

static t_stat ng1_set_snapshot(UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
    FILE *fp;
    uint32 y, x, nz = 0, cmap_nz = 0;
    t_bool curs_en = ((ng1.vc2_regs[VC2_IREG_CONTROL] & VC2_CTRL_ECDISP) != 0u);
    int32 curs_sz = ((ng1.vc2_regs[VC2_IREG_CONTROL] & VC2_CTRL_ECG64) != 0u) ? 64 : 32;
    int32 cx = (int32)(int16)ng1.vc2_regs[VC2_IREG_CURSX] - (curs_sz - 1);
    int32 cy = (int32)(int16)ng1.vc2_regs[VC2_IREG_CURSY] - (curs_sz - 1);
    uint32 centry = (uint32)ng1.vc2_regs[VC2_IREG_CENTRY] * 2u;
    uint32 row_bytes = (uint32)curs_sz / 8u;
    uint32 plane_bytes = (uint32)curs_sz * row_bytes;
    (void)uptr; (void)val; (void)desc;

    if (cptr == NULL || *cptr == '\0')
        return SCPE_ARG;
    ng1_ensure_vram();
    if (ng1.vram == NULL)
        return SCPE_MEM;
    for (x = 0; x < 8192u; x++) {
        if (ng1.cmap[x] != 0u)
            cmap_nz++;
    }
    fp = fopen(cptr, "wb");
    if (fp == NULL)
        return SCPE_OPENERR;
    fprintf(fp, "P6\n%u %u\n255\n", NG1_W, NG1_H);
    for (y = 0; y < NG1_H; y++) {
        uint8 line[NG1_W * 3u];
        for (x = 0; x < NG1_W; x++) {
            uint32 rgb = ng1_resolve_pixel(ng1.vram[y * NG1_W + x],
                                           ng1.cid ? ng1.cid[y * NG1_W + x] : 0u,
                                           ng1.pup ? ng1.pup[y * NG1_W + x] : 0u);
            if (rgb != 0u)
                nz++;
            if (curs_en && (int32)y >= cy && (int32)y < cy + curs_sz &&
                (int32)x >= cx && (int32)x < cx + curs_sz) {
                uint32 row = (uint32)((int32)y - cy);
                uint32 col = (uint32)((int32)x - cx);
                uint32 boff = row * row_bytes + (col >> 3);
                uint8 bit = (uint8)(0x80u >> (col & 7u));
                uint8 p0 = (ng1.vc2_ram[(centry + boff) & 0x7FFFu] & bit) ? 1u : 0u;
                uint8 p1 = (ng1.vc2_ram[(centry + plane_bytes + boff) & 0x7FFFu] & bit) ? 1u : 0u;
                uint8 cval = (uint8)((p1 << 1) | p0);
                if (cval != 0u)
                    rgb = ng1_cursor_rgb(cval);
            }
            line[x * 3u + 0u] = (uint8)((rgb >> 16) & 0xFFu);
            line[x * 3u + 1u] = (uint8)((rgb >> 8) & 0xFFu);
            line[x * 3u + 2u] = (uint8)(rgb & 0xFFu);
        }
        fwrite(line, 1, sizeof(line), fp);
    }
    fclose(fp);
    sim_printf("NG1 SNAPSHOT: nz_pixels=%u cmap_nz=%u -> %s\n", nz, cmap_nz, cptr);
    {
        uint32 i, cid_cnt[32], cid_sample[32];
        memset(cid_cnt, 0, sizeof(cid_cnt));
        memset(cid_sample, 0, sizeof(cid_sample));
        for (i = 0; i < NG1_W * NG1_H; i++) {
            uint8 c = ng1.cid ? (ng1.cid[i] & 0x1Fu) : 0u;
            cid_cnt[c]++;
            if (cid_sample[c] == 0u && ng1.vram[i] != 0u)
                cid_sample[c] = ng1.vram[i];
        }
        sim_debug(0x01, &ng1_dev, "SNAP_STATE clipmode=0x%08X smask0x=0x%08X smask0y=0x%08X xywin=0x%08X dm0=0x%08X dm1=0x%08X\n",
                  ng1.clipmode, ng1.smask0x, ng1.smask0y, ng1.xywin, ng1.drawmode0, ng1.drawmode1);
        for (i = 0; i < 32u; i++) {
            if (ng1.xmap_modes[i] != 0u || cid_cnt[i] != 0u)
                sim_debug(0x01, &ng1_dev, "SNAP_CID[%u] mode=0x%06X cnt=%u sample=0x%08X\n",
                          i, ng1.xmap_modes[i], cid_cnt[i], cid_sample[i]);
        }
        for (i = 0; i < 32u; i++) {
            uint32 b, bnz = 0;
            for (b = 0; b < 256u; b++) {
                if (ng1.cmap[(i << 8) | b] != 0u)
                    bnz++;
            }
            if (bnz != 0u)
                sim_debug(0x01, &ng1_dev, "SNAP_CMAP_BANK[%u] nz=%u\n", i, bnz);
        }
    }
    return SCPE_OK;
}

static t_stat ng1_reset(DEVICE *dptr)
{
    uint32 i;
    (void)dptr;
    ng1_ensure_vram();
    if (ng1.vram != NULL)
        memset(ng1.vram, 0, NG1_W * NG1_H * sizeof(uint32));
    if (ng1.cid != NULL)
        memset(ng1.cid, 0, NG1_W * NG1_H * sizeof(uint8));
    if (ng1.pup != NULL)
        memset(ng1.pup, 0, NG1_W * NG1_H * sizeof(uint8));
    memset(ng1.xmap_modes, 0, sizeof(ng1.xmap_modes));
    ng1.xmap_curs_cmap_msb = 0;
    ng1.xmap_pup_cmap_msb = 0;
    for (i = 0; i < 256u; i++)
        ng1.cmap[i] = (i << 16) | (i << 8) | i;
    memset(ng1.dirty, 1, sizeof(ng1.dirty));
    ng1.xywin = 0x10001000u;
    ng1.status = 0x00000001u; /* REX3 rev 1, FIFO empty, not busy */
    ng1.vc2_regs[0x1Fu] = 0x0021u; /* VC2_IREG_CONFIG rev 1 */
    ng1.xmap_cfg = ng1.is_8bit ? 0x01u : 0x00u;
    ng1.wrmask = 0xFFFFFFFFu;
    ng1.draw_ops = 0;
    ng1.pixels_written = 0;
    ng1.dbg_cnt = 0;
    ng1.pio_active = FALSE;
    ng1.hostrw1 = 0;
    if (!ng1.capture_en && !ng1.vid_open)
        ng1.capture_en = TRUE;
#ifdef USE_SIM_VIDEO
    if (!(ng1_dev.flags & DEV_DIS) && ng1.window_en && !ng1.vid_open) {
        int flags = ng1.capture_en ? SIM_VID_INPUTCAPTURED : 0;
        t_stat st = vid_open(&ng1_dev, "SGI Indy Newport (NG1)", NG1_W, NG1_H, flags);
        if (st == SCPE_OK) {
            ng1.vid_open = TRUE;
            memset(ng1.dirty, 1, sizeof(ng1.dirty));
        } else {
            sim_printf("NG1: vid_open() failed (status=%d)\n", st);
        }
    }
    if (((ng1_dev.flags & DEV_DIS) || !ng1.window_en) && ng1.vid_open) {
        vid_close();
        ng1.vid_open = FALSE;
    }
#endif
    if (!(ng1_dev.flags & DEV_DIS))
        sim_activate_after(&ng1_unit, ng1_unit.wait);
    else
        sim_cancel(&ng1_unit);
    return SCPE_OK;
}
