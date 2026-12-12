/* mips_periph.c: Additional DECsystem 5900/260 (KN05) peripherals:
                  PMAZC-AA dual SCSI, PMAD-BA DECaudio, Card Reader, Serial LP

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
     [TCFW]     DEC TURBOchannel Firmware Specification (EK-TCFW-OM-001)
     [NCR53C94] NCR 53C94/53C96 Advanced SCSI Controller Data Sheet (PMAZC-AA)
     [AM79C30]  AMD Am79C30A Digital Subscriber Controller Data Sheet (PMAD-BA)
     [KN05SYS]  DECstation/DECsystem 5000/240 & 5900 Manuals
*/

#include "mips_defs.h"

/* ============================================================================
 * PMAZC: DEC PMAZC-AA Dual-Channel TURBOchannel Fast SCSI-2 (asc1/asc2)
 * ============================================================================ */

static UNIT pmazc_unit[2] = {
    { UDATA(NULL, UNIT_DISABLE, 0) },
    { UDATA(NULL, UNIT_DISABLE, 0) }
};

static const char *pmazc_description(DEVICE *dptr)
{
    (void)dptr;
    return "DEC PMAZC-AA Dual-Channel TURBOchannel Fast SCSI-2 Controller (asc1/asc2, 14 external SCSI targets)";
}

static MTAB pmazc_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "DEC PMAZC-AA Dual-Channel Fast SCSI-2 (asc1/asc2)", NULL, NULL, NULL, NULL, "Display PMAZC-AA capabilities" },
    { 0 }
};

static DEBTAB pmazc_deb[] = {
    { "CMD", 0x0001, "SCSI channel commands" },
    { NULL, 0 }
};

DEVICE pmazc_dev = {
    "PMAZC", pmazc_unit, NULL, pmazc_mod,
    2, 16, 24, 1, 16, 8,
    NULL, NULL, NULL, NULL, NULL, NULL,
    NULL, DEV_DISABLE | DEV_DIS | DEV_DEBUG, 0, pmazc_deb,
    NULL, NULL, NULL, NULL, NULL, &pmazc_description
};

/* ============================================================================
 * AUDIO: DEC PMAD-BA / LoFi TURBOchannel Audio/ISDN Card
 * ============================================================================ */

static UNIT audio_unit = { UDATA(NULL, UNIT_DISABLE, 0) };

static const char *audio_description(DEVICE *dptr)
{
    (void)dptr;
    return "DEC PMAD-BA / LoFi TURBOchannel Audio/ISDN Card (Motorola DSP56001 + AMD Am79C30A codec)";
}

static MTAB audio_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "DEC PMAD-BA / LoFi (DSP56001 + Am79C30A)", NULL, NULL, NULL, NULL, "Display DECaudio card" },
    { 0 }
};

static DEBTAB audio_deb[] = {
    { "REG", 0x0001, "Audio/ISDN register accesses" },
    { NULL, 0 }
};

DEVICE audio_dev = {
    "AUDIO", &audio_unit, NULL, audio_mod,
    1, 16, 24, 1, 16, 8,
    NULL, NULL, NULL, NULL, NULL, NULL,
    NULL, DEV_DISABLE | DEV_DIS | DEV_DEBUG, 0, audio_deb,
    NULL, NULL, NULL, NULL, NULL, &audio_description
};

/* ============================================================================
 * CR: Card Reader Interface (MagStripe / SmartCard / 80-col Punched Card)
 * ============================================================================ */

#define CR_MODE_MAGSTRIPE   0
#define CR_MODE_SMARTCARD   1
#define CR_MODE_PUNCHED     2

static uint32 cr_mode = CR_MODE_PUNCHED;

static UNIT cr_unit = { UDATA(NULL, UNIT_ATTABLE | UNIT_ROABLE | UNIT_DISABLE, 0) };

static t_stat cr_set_mode(UNIT *uptr, int32 val, CONST char *cptr, void *desc)
{
    (void)uptr; (void)cptr; (void)desc;
    cr_mode = (uint32)val;
    return SCPE_OK;
}

static t_stat cr_show_mode(FILE *st, UNIT *uptr, int32 val, CONST void *desc)
{
    const char *names[] = { "MAGSTRIPE", "SMARTCARD", "PUNCHED" };
    (void)uptr; (void)val; (void)desc;
    fprintf(st, "%s", (cr_mode < 3) ? names[cr_mode] : "PUNCHED");
    return SCPE_OK;
}

static const char *cr_description(DEVICE *dptr)
{
    (void)dptr;
    return "Card Reader Interface (SCSI/RS-232 Magnetic Stripe, Smart Card/Badge, and Documation/Cardamation 80-col Punched Card Reader)";
}

static MTAB cr_mod[] = {
    { MTAB_XTD|MTAB_VDV, CR_MODE_MAGSTRIPE, NULL, "MAGSTRIPE", &cr_set_mode, NULL, NULL, "Magnetic stripe reader mode" },
    { MTAB_XTD|MTAB_VDV, CR_MODE_SMARTCARD, NULL, "SMARTCARD", &cr_set_mode, NULL, NULL, "Smart card/badge reader mode" },
    { MTAB_XTD|MTAB_VDV, CR_MODE_PUNCHED,   NULL, "PUNCHED",   &cr_set_mode, NULL, NULL, "80-column punched card reader mode" },
    { MTAB_XTD|MTAB_VDV, 0, "MODE", NULL, NULL, &cr_show_mode, NULL, "Display card reader mode" },
    { 0 }
};

static DEBTAB cr_deb[] = {
    { "DATA", 0x0001, "Card read events" },
    { NULL, 0 }
};

DEVICE cr_dev = {
    "CR", &cr_unit, NULL, cr_mod,
    1, 16, 8, 1, 16, 8,
    NULL, NULL, NULL, NULL, NULL, NULL,
    NULL, DEV_DISABLE | DEV_DIS | DEV_DEBUG, 0, cr_deb,
    NULL, NULL, NULL, NULL, NULL, &cr_description
};

/* ============================================================================
 * LP: Serial Printer & Auxiliary RS-232 Port (DEC LN03 / LA75 / DECserver)
 * ============================================================================ */

static UNIT lp_unit = { UDATA(NULL, UNIT_ATTABLE | UNIT_DISABLE, 0) };
extern DEVICE lp_dev;

void mips_lp_putchar(uint8 ch)
{
    if (!(lp_dev.flags & DEV_DIS) && (lp_unit.flags & UNIT_ATT) && lp_unit.fileref)
        fputc(ch, lp_unit.fileref);
}

static const char *lp_description(DEVICE *dptr)
{
    (void)dptr;
    return "Serial Printer & Auxiliary RS-232 Port (DEC LN03 / LA75 / DECserver on SCC0/SCC1 Ch A)";
}

static MTAB lp_mod[] = {
    { MTAB_XTD|MTAB_VDV, 0, "DEC LN03 / LA75 / DECserver on SCC0/SCC1 Ch A", NULL, NULL, NULL, NULL, "Display serial printer port" },
    { 0 }
};

static DEBTAB lp_deb[] = {
    { "DATA", 0x0001, "Serial printer output" },
    { NULL, 0 }
};

DEVICE lp_dev = {
    "LP", &lp_unit, NULL, lp_mod,
    1, 16, 8, 1, 16, 8,
    NULL, NULL, NULL, NULL, NULL, NULL,
    NULL, DEV_DISABLE | DEV_DIS | DEV_DEBUG, 0, lp_deb,
    NULL, NULL, NULL, NULL, NULL, &lp_description
};
