/* ip22_sq.c: SGI IP22 SEEQ 8003 Ethernet & HPC3 Ethernet DMA Controller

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
     [SEEQ8003]   SEEQ Technology 8003 / 80C03 Ethernet Data Link Controller
                  Data Sheet (station MAC regs 0..5, RX/TX cmd & status)
     [SGI-HPC3]   Silicon Graphics, Inc., HPC3 Specification (Ethernet RX/TX
                  DMA CBP/NBDP/BC/CTRL descriptor rings)
     [NETBSD-SGI] NetBSD 11.1/sgimips (if_sq.c, seeq8003reg.h, hpcreg.h) -
                  factual register offsets and bitmasks only; no code copied
*/

#include "ip22_defs.h"
#include "sim_ether.h"

#define SQ_RX_CTRL_ENABLE   (1u << 7)
#define SQ_TX_CTRL_ENABLE   (1u << 7)
#define SQ_CTRL_IRQ         (1u << 0)

typedef struct {
    uint8 mac[6];
    uint8 rx_cmd;
    uint8 tx_cmd;
    uint8 rx_status;
    uint8 tx_status;
    uint32 rx_cbp;
    uint32 rx_nbdp;
    uint32 rx_bc;
    uint32 rx_ctrl;
    uint32 tx_cbp;
    uint32 tx_nbdp;
    uint32 tx_bc;
    uint32 tx_ctrl;
    ETH_DEV eth;
    ETH_MAC eth_mac;
    t_bool attached;
} SQ_STATE;

static SQ_STATE sq;

static t_stat sq_svc(UNIT *uptr);
static t_stat sq_reset(DEVICE *dptr);
static t_stat sq_attach(UNIT *uptr, CONST char *cptr);
static t_stat sq_detach(UNIT *uptr);

static UNIT sq_unit = { UDATA(&sq_svc, UNIT_ATTABLE|UNIT_DISABLE, 0), 10000 };

static const char *sq_description(DEVICE *dptr)
{
    (void)dptr;
    return "SEEQ 80C03 Ethernet Controller & HPC3 DMA (PA 0x1FBD4000, S/N SQ8003)";
}

static MTAB sq_mod[] = {
    { 0 }
};

DEVICE sq_dev = {
    "SQ", &sq_unit, NULL, sq_mod,
    1, 16, 32, 1, 16, 8,
    NULL, NULL, &sq_reset,
    NULL, &sq_attach, &sq_detach,
    NULL, DEV_NET, 0, NULL,
    NULL, NULL, NULL, NULL, NULL, &sq_description
};

static uint32 sq_read_be32(t_uint64 pa)
{
    t_uint64 v = 0;
    mips_phys_read_debug(pa, 4, &v);
    return (uint32)v;
}

static void sq_write_be32(t_uint64 pa, uint32 val)
{
    mips_phys_write_debug(pa, 4, val);
}

static void sq_rx_callback(int status)
{
    (void)status;
}

static void sq_tx_flush(void)
{
    uint8 pkt[1536];
    uint32 len = 0;
    uint32 desc = sq.tx_nbdp;
    uint32 guard = 0;

    if (!sq.attached || desc == 0)
        return;

    while (desc != 0 && guard++ < 64u) {
        uint32 cbp = sq_read_be32(desc);
        uint32 bc = sq_read_be32(desc + 4u);
        uint32 nbdp = sq_read_be32(desc + 8u);
        uint32 seg_len = bc & 0x3FFFu;
        uint32 i;

        if (len + seg_len <= sizeof(pkt)) {
            for (i = 0; i < seg_len; i++) {
                t_uint64 v = 0;
                mips_phys_read_debug((t_uint64)cbp + i, 1, &v);
                pkt[len++] = (uint8)v;
            }
        }
        sq_write_be32(desc + 4u, bc | 0x80000000u);
        sq.tx_nbdp = nbdp;
        if (bc & 0x80000000u)
            break;
        desc = nbdp;
    }

    if (len >= 14u) {
        ETH_PACK txp;
        memset(&txp, 0, sizeof(txp));
        memcpy(txp.msg, pkt, len);
        txp.len = len;
        eth_write(&sq.eth, &txp, NULL);
    }
    sq.tx_status |= 0x80u; /* TX done */
    ip22_int_set_local0(INT2_L0_ENET);
}

static t_stat sq_svc(UNIT *uptr)
{
    ETH_PACK rxp;
    if (!sq.attached)
        return SCPE_OK;
    sim_activate(uptr, uptr->wait);
    if ((sq.rx_ctrl & SQ_RX_CTRL_ENABLE) && sq.rx_nbdp != 0 &&
        eth_read(&sq.eth, &rxp, NULL) > 0) {
        uint32 desc = sq.rx_nbdp;
        uint32 cbp = sq_read_be32(desc);
        uint32 bc = sq_read_be32(desc + 4u);
        uint32 nbdp = sq_read_be32(desc + 8u);
        uint32 max_len = bc & 0x3FFFu;
        uint32 copy_len = (rxp.len < max_len) ? rxp.len : max_len;
        uint32 i;

        for (i = 0; i < copy_len; i++)
            mips_phys_write_debug((t_uint64)cbp + i, 1, rxp.msg[i]);
        mips_ifetch_invalidate_phys((t_uint64)cbp, copy_len);
        sq_write_be32(desc + 4u, (bc & ~0x3FFFu) | (copy_len & 0x3FFFu) | 0x80000000u);
        sq.rx_nbdp = nbdp;
        sq.rx_status |= 0x80u;
        ip22_int_set_local0(INT2_L0_ENET);
    }
    return SCPE_OK;
}

uint32 ip22_sq_pio_read(uint32 off)
{
    uint32 reg = (off >> 2) & 0x07u;
    if (reg < 6u)
        return sq.mac[reg];
    if (reg == 6u) {
        uint8 v = sq.rx_status;
        sq.rx_status = 0;
        return v;
    }
    if (reg == 7u) {
        uint8 v = sq.tx_status;
        sq.tx_status = 0;
        return v;
    }
    return 0;
}

void ip22_sq_pio_write(uint32 off, uint32 val)
{
    uint32 reg = (off >> 2) & 0x07u;
    if (reg < 6u)
        sq.mac[reg] = (uint8)(val & 0xFFu);
    else if (reg == 6u)
        sq.rx_cmd = (uint8)(val & 0xFFu);
    else if (reg == 7u)
        sq.tx_cmd = (uint8)(val & 0xFFu);
}

uint32 ip22_sq_dma_read(uint32 off)
{
    switch (off & 0xFFu) {
    case 0x00u: return sq.rx_cbp;
    case 0x04u: return sq.rx_nbdp;
    case 0x08u: return sq.rx_bc;
    case 0x0Cu: return sq.rx_ctrl;
    case 0x20u: return sq.tx_cbp;
    case 0x24u: return sq.tx_nbdp;
    case 0x28u: return sq.tx_bc;
    case 0x2Cu: return sq.tx_ctrl;
    default:    return 0;
    }
}

void ip22_sq_dma_write(uint32 off, uint32 val)
{
    switch (off & 0xFFu) {
    case 0x00u: sq.rx_cbp = val; break;
    case 0x04u: sq.rx_nbdp = val; break;
    case 0x08u: sq.rx_bc = val; break;
    case 0x0Cu:
        sq.rx_ctrl = val;
        if (val & SQ_CTRL_IRQ)
            ip22_int_clr_local0(INT2_L0_ENET);
        break;
    case 0x20u: sq.tx_cbp = val; break;
    case 0x24u: sq.tx_nbdp = val; break;
    case 0x28u: sq.tx_bc = val; break;
    case 0x2Cu:
        sq.tx_ctrl = val;
        if (val & SQ_CTRL_IRQ)
            ip22_int_clr_local0(INT2_L0_ENET);
        if (val & SQ_TX_CTRL_ENABLE)
            sq_tx_flush();
        break;
    default: break;
    }
}

static t_stat sq_reset(DEVICE *dptr)
{
    (void)dptr;
    sq.rx_cmd = 0;
    sq.tx_cmd = 0;
    sq.rx_status = 0;
    sq.tx_status = 0;
    sq.rx_ctrl = 0;
    sq.tx_ctrl = 0;
    if (sq.attached)
        sim_activate(&sq_unit, sq_unit.wait);
    return SCPE_OK;
}

static t_stat sq_attach(UNIT *uptr, CONST char *cptr)
{
    t_stat r;
    (void)uptr;
    r = eth_open(&sq.eth, cptr, &sq_dev, DBG_IO);
    if (r != SCPE_OK)
        return r;
    if (eth_check_address_conflict(&sq.eth, sq.eth_mac))
        memcpy(sq.mac, sq.eth_mac, 6);
    sq.attached = TRUE;
    eth_set_async(&sq.eth, 0);
    (void)sq_rx_callback;
    sim_activate(&sq_unit, sq_unit.wait);
    return SCPE_OK;
}

static t_stat sq_detach(UNIT *uptr)
{
    (void)uptr;
    if (sq.attached) {
        eth_close(&sq.eth);
        sq.attached = FALSE;
    }
    sim_cancel(&sq_unit);
    return SCPE_OK;
}
