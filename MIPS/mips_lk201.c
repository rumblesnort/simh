/* mips_lk201.c: DEC LK201 Keyboard & VSXXX-AA Mouse Serial Protocol Engine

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
     [LK201]   DEC LK201 Keyboard Programmer's Reference Manual (EK-LK201-PM-001)
     [VSXXX]   DEC VSXXX-AA / VSXXX-GA Mouse Technical Specification
     [NETBSD]  NetBSD sys/dev/dec/lk201_ws.c, sys/dev/tc/vsms.c (cross-check only)
*/

#include "mips_defs.h"
#ifdef USE_SIM_VIDEO
#include "sim_video.h"
#endif

#define LK_Q_SIZE   64u

static uint8 lk_q[LK_Q_SIZE];
static uint32 lk_head = 0, lk_tail = 0, lk_cnt = 0;

static uint8 vs_q[LK_Q_SIZE];
static uint32 vs_head = 0, vs_tail = 0, vs_cnt = 0;

static t_bool vs_stream = TRUE;

static void lk_push(uint8 b)
{
    if (lk_cnt < LK_Q_SIZE) {
        lk_q[lk_tail] = b;
        lk_tail = (lk_tail + 1u) % LK_Q_SIZE;
        lk_cnt++;
    }
}

static void vs_push(uint8 b)
{
    if (vs_cnt < LK_Q_SIZE) {
        vs_q[vs_tail] = b;
        vs_tail = (vs_tail + 1u) % LK_Q_SIZE;
        vs_cnt++;
    }
}

void mips_lk201_reset(void)
{
    lk_head = lk_tail = lk_cnt = 0;
    vs_head = vs_tail = vs_cnt = 0;
    vs_stream = TRUE;
}

void mips_lk201_kbd_tx(uint8 byte)
{
    if (byte == 0xFDu) {
        /* Power-up / self-test: 4-byte ID/status */
        lk_push(0x01u);
        lk_push(0x00u);
        lk_push(0x00u);
        lk_push(0x00u);
    } else if (byte == 0xABu) {
        /* LK_CMD_REQ_ID: 2-byte keyboard ID */
        lk_push(0x01u);
        lk_push(0x00u);
    } else if (byte == 0xD3u || byte == 0x8Bu || byte == 0x89u) {
        /* Resume / inhibit / transmit all-keys-up */
        lk_push(0xB3u);
    }
}

void mips_lk201_mouse_tx(uint8 byte)
{
    if (byte == 'T') {
        /* Self-test response: 4 bytes */
        vs_push(0xA0u);
        vs_push(0x02u);
        vs_push(0x00u);
        vs_push(0x00u);
    } else if (byte == 'R') {
        vs_stream = TRUE;
    } else if (byte == 'P') {
        vs_stream = FALSE;
    }
}

t_bool mips_lk201_kbd_pop(uint8 *out)
{
    if (lk_cnt == 0u)
        return FALSE;
    *out = lk_q[lk_head];
    lk_head = (lk_head + 1u) % LK_Q_SIZE;
    lk_cnt--;
    return TRUE;
}

t_bool mips_lk201_mouse_pop(uint8 *out)
{
    if (vs_cnt == 0u)
        return FALSE;
    *out = vs_q[vs_head];
    vs_head = (vs_head + 1u) % LK_Q_SIZE;
    vs_cnt--;
    return TRUE;
}

#ifdef USE_SIM_VIDEO
static uint8 sim_key_to_lk201(uint32 k)
{
    switch (k) {
    case SIM_KEY_A: return 0xC2u;
    case SIM_KEY_B: return 0xD9u;
    case SIM_KEY_C: return 0xCEu;
    case SIM_KEY_D: return 0xCDu;
    case SIM_KEY_E: return 0xCCu;
    case SIM_KEY_F: return 0xD2u;
    case SIM_KEY_G: return 0xD8u;
    case SIM_KEY_H: return 0xDDu;
    case SIM_KEY_I: return 0xE6u;
    case SIM_KEY_J: return 0xE2u;
    case SIM_KEY_K: return 0xE7u;
    case SIM_KEY_L: return 0xECu;
    case SIM_KEY_M: return 0xE3u;
    case SIM_KEY_N: return 0xDEu;
    case SIM_KEY_O: return 0xEBu;
    case SIM_KEY_P: return 0xF0u;
    case SIM_KEY_Q: return 0xC1u;
    case SIM_KEY_R: return 0xD1u;
    case SIM_KEY_S: return 0xC7u;
    case SIM_KEY_T: return 0xD7u;
    case SIM_KEY_U: return 0xE1u;
    case SIM_KEY_V: return 0xD3u;
    case SIM_KEY_W: return 0xC6u;
    case SIM_KEY_X: return 0xC8u;
    case SIM_KEY_Y: return 0xDCu;
    case SIM_KEY_Z: return 0xC3u;
    case SIM_KEY_1: return 0xC0u;
    case SIM_KEY_2: return 0xC5u;
    case SIM_KEY_3: return 0xCBu;
    case SIM_KEY_4: return 0xD0u;
    case SIM_KEY_5: return 0xD6u;
    case SIM_KEY_6: return 0xDBu;
    case SIM_KEY_7: return 0xE0u;
    case SIM_KEY_8: return 0xE5u;
    case SIM_KEY_9: return 0xEAu;
    case SIM_KEY_0: return 0xEFu;
    case SIM_KEY_MINUS: return 0xF9u;
    case SIM_KEY_EQUALS: return 0xF5u;
    case SIM_KEY_LEFT_BRACKET: return 0xFAu;
    case SIM_KEY_RIGHT_BRACKET: return 0xF6u;
    case SIM_KEY_SEMICOLON: return 0xF2u;
    case SIM_KEY_SINGLE_QUOTE: return 0xFBu;
    case SIM_KEY_COMMA: return 0xE8u;
    case SIM_KEY_PERIOD: return 0xEDu;
    case SIM_KEY_SLASH: return 0xF3u;
    case SIM_KEY_BACKSLASH: return 0xF7u;
    case SIM_KEY_BACKQUOTE: return 0xBFu;
    case SIM_KEY_ENTER: return 0xBDu;
    case SIM_KEY_SPACE: return 0xD4u;
    case SIM_KEY_TAB: return 0xBEu;
    case SIM_KEY_BACKSPACE: return 0xBCu;
    case SIM_KEY_DELETE: return 0xBCu;
    case SIM_KEY_ESC: return 0x71u;
    case SIM_KEY_F1: return 0x56u;
    case SIM_KEY_F2: return 0x57u;
    case SIM_KEY_F3: return 0x58u;
    case SIM_KEY_F4: return 0x59u;
    case SIM_KEY_F5: return 0x5Au;
    case SIM_KEY_F6: return 0x64u;
    case SIM_KEY_F7: return 0x65u;
    case SIM_KEY_F8: return 0x66u;
    case SIM_KEY_F9: return 0x67u;
    case SIM_KEY_F10: return 0x68u;
    case SIM_KEY_F11: return 0x71u;
    case SIM_KEY_F12: return 0x72u;
    case SIM_KEY_INSERT: return 0x8Au;
    case SIM_KEY_HOME: return 0x8Bu;
    case SIM_KEY_PAGE_UP: return 0x8Cu;
    case SIM_KEY_END: return 0x8Eu;
    case SIM_KEY_PAGE_DOWN: return 0x8Fu;
    case SIM_KEY_CAPS_LOCK: return 0xB0u;
    case SIM_KEY_UP: return 0xAAu;
    case SIM_KEY_DOWN: return 0xA9u;
    case SIM_KEY_LEFT: return 0xA7u;
    case SIM_KEY_RIGHT: return 0xA8u;
    case SIM_KEY_KP_INSERT: return 0x92u;
    case SIM_KEY_KP_END: return 0x96u;
    case SIM_KEY_KP_DOWN: return 0x97u;
    case SIM_KEY_KP_PAGE_DOWN: return 0x98u;
    case SIM_KEY_KP_LEFT: return 0x99u;
    case SIM_KEY_KP_5: return 0x9Au;
    case SIM_KEY_KP_RIGHT: return 0x9Bu;
    case SIM_KEY_KP_HOME: return 0x9Du;
    case SIM_KEY_KP_UP: return 0x9Eu;
    case SIM_KEY_KP_PAGE_UP: return 0x9Fu;
    case SIM_KEY_KP_ENTER: return 0x95u;
    case SIM_KEY_SHIFT_L:
    case SIM_KEY_SHIFT_R: return 0xAEu;
    case SIM_KEY_CTRL_L:
    case SIM_KEY_CTRL_R: return 0xAFu;
    case SIM_KEY_ALT_L:
    case SIM_KEY_ALT_R: return 0xB1u;
    default: return 0u;
    }
}
#endif

void mips_lk201_poll_video(void)
{
#ifdef USE_SIM_VIDEO
    SIM_KEY_EVENT kev;
    SIM_MOUSE_EVENT mev;

    while (vid_poll_kb(&kev) == SCPE_OK) {
        uint8 code = sim_key_to_lk201(kev.key);
        if (code != 0u) {
            if (kev.state == SIM_KEYPRESS_DOWN || kev.state == SIM_KEYPRESS_REPEAT)
                lk_push(code);
            else if (kev.state == SIM_KEYPRESS_UP)
                lk_push(0xB3u); /* all keys up */
        }
    }

    while (vid_poll_mouse(&mev) == SCPE_OK) {
        if (vs_stream) {
            int32 dx = mev.x_rel;
            int32 dy = mev.y_rel;
            uint8 b0 = 0x80u;
            if (dx >= 0) b0 |= 0x10u;
            if (dy <= 0) b0 |= 0x08u;
            if (mev.b1_state) b0 |= 0x04u;
            if (mev.b2_state) b0 |= 0x02u;
            if (mev.b3_state) b0 |= 0x01u;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx > 127) dx = 127;
            if (dy > 127) dy = 127;
            vs_push(b0);
            vs_push((uint8)dx);
            vs_push((uint8)dy);
        }
    }
#endif
}
