# DEC Alpha Clean-Room PALcode & Miata (PWS 433au) SRM Firmware Sources

All assembly source files, definitions, and tooling under `alpha/PALcode/` and `alpha/miata/firmware/` are authored clean-room from published Digital Equipment Corporation (DEC), Compaq, and Digital Press hardware manuals and architecture reference specifications. No Compaq/HP binary PALcode or firmware images were copied or disassembled into these sources.

## Primary Reference Works Cited in Source Comments

1. **`[AARM3]` — _Alpha Architecture Reference Manual_, Third Edition**
   - Authors: Richard L. Sites & Richard T. Witek
   - Publisher: Digital Press / Butterworth-Heinemann, 1998 (DEC Order No. `EY-T132E-DP`, ISBN `1-55558-202-8`) *(also Second Edition, 1995, ISBN `1-55558-098-X`)*
   - Cited Sections:
     - **Part I — Common Architecture**:
       - Ch. 3: Instruction Formats & Opcodes (pp. 3-1..3-18)
       - Ch. 4: Instruction Descriptions (pp. 4-1..4-135; BWX Byte/Word extensions)
       - Ch. 6: PALcode Common Architecture & PALcode Switching (`CALL_PAL`, `SWPPAL`, `CSERVE`, `HALT`, `DRAINA`, `CFLUSH`, `IMB`, `WTINT`)
     - **Part II-A — OpenVMS Alpha Software**:
       - Ch. 2–5: Processor Status (`PS`), Stack Swapping (`KSP`/`ESP`/`SSP`/`USP`), SCB Vectors, AST Delivery, Software Interrupts (`SIRR`/`SISR`), 3-level 8KB Virtual Address Translation, `CHM*`, `REI`, `PROBER`/`PROBEW`, `INSQ*`/`REMQ*`, `LDQP`/`STQP`, `AMOVRR`/`AMOVRM`, Privileged `MFPR_*`/`MTPR_*`
     - **Part II-B — Tru64 UNIX (DEC OSF/1) Alpha Software**:
       - Ch. 1–3: UNIX Processor Status (`PS<3:0>`), HWPCB layout, Exception & Interrupt Entry Vectors (`wrent`: `entInt`, `entArith`, `entMM`, `entIF`, `entUna`, `entSys`), Kernel Global Pointer (`wrkgp`), System Calls (`syscall`/`retsys`), Trap Return (`rti`/`urti`), Context Switch (`swpctx`), Thread Unique (`rdunique`/`wrunique`), KSEG (`0xFFFFFC00_00000000`) & Page Tables (`wrvptptr`)
     - **Part III — Console Interface to Operating System Software**:
       - **Ch. 26**: Console Interface Architecture — **Sec. 26.1** HWRPB (`0x2000` / VA `0x10000000`, Per-CPU Slot, `MEMDSC`, `CTB`, `CRB`, `DSRDB`), **Sec. 26.2** Console Callback Routines (`GETC`, `PUTS`, `OPEN`, `CLOSE`, `READ`, `WRITE`, `GET_ENV`, `SET_ENV`, `RESET_ENV`, `SAVE_ENV`, `DISPATCH`), **Sec. 26.3** Disk/CD Bootstrap & Bootblock Format (512-byte sector 0 quadword checksum `sum(q[0..62]) == q[63]`)

2. **`[EV5HRM]` — _Alpha 21164 / 21164A Microprocessor Hardware Reference Manual_**
   - DEC Order No. `EC-QAEQB-TE` / `EC-Q9Z1B-TE` / `EC-QP99A-TE` (Digital Equipment Corporation, Semiconductor Engineering)
   - Cited Sections:
     - **Ch. 2**: Instruction Set Extensions & PALcode Instructions (`HW_MFPR` `0x19`, `HW_LD` `0x1B`, `HW_MTPR` `0x1D`, `HW_REI` `0x1E`, `HW_ST` `0x1F`)
     - **Ch. 5**: Internal Processor Registers (IPRs) & PALcode Architecture:
       - Sec. 5.1: IBox IPRs (`ISR 0x100`, `ITB_TAG`, `ITB_PTE`, `ITB_ASN`, `ITB_IA`, `ITB_IAP`, `ITB_IS`, `SIRR`, `ASTRR`, `ASTEN`, `EXC_ADDR 0x10B`, `EXC_SUM 0x10C`, `EXC_MASK`, `PAL_BASE 0x10E`, `ICM`, `IPL`, `INTID`, `IFAULT_VA_FORM`, `IVPTBR`, `HWINT_CLR`, `SL_XMIT`, `SL_RCV`, `ICSR 0x118`)
       - Sec. 5.2: MBox IPRs (`DTB_ASN 0x200`, `DTB_CM`, `DTB_TAG`, `DTB_PTE`, `DTB_PTE_TEMP`, `MM_STAT`, `VA`, `VA_FORM`, `MVPTBR`, `DTB_IAP`, `DTB_IA`, `DTB_IS`, `ALT_MODE`, `CC`, `CC_CTL`, `MCSR`)
       - Sec. 5.3: PALcode Shadow Registers (`R8..R14`, `R25` when `ICSR[SDE]=1`), `PALTEMP0..PALTEMP23` (`0x140..0x157`), and Hardware PAL Entry Offsets (`0x0000` Reset .. `0x0580` FDIS, `0x2000` CALL_PAL privileged, `0x3000` CALL_PAL unprivileged)

3. **`[PALSDG]` — _PALcode for Alpha Microprocessors System Design Guide_**
   - DEC Order No. `EC-QFGLC-TE` (May 1996, Digital Equipment Corporation)
   - Cited Sections:
     - Ch. 2–4: SROM-to-PALcode power-up initialization (`R16..R21` = `a0..a5` handoff: CPU ID, memory size, cycle time in ps, SROM signature, active mask, sysctx)
     - Ch. 5–7: PALcode initialization, TLB miss refill flows (KSEG superpage & 3-level virtual page table walk), interrupt prioritization, `SWPPAL` state transition protocol

4. **`[AAHBK3]` — _Alpha Architecture Handbook_, Version 3**
   - DEC Order No. `EC-QD2KB-TE` (October 1996, Digital Equipment Corporation) *(also Version 2 `EC-QD2KA-TE`)*
   - Cited Sections: Instruction encoding tables, `CALL_PAL` opcode table (`0x00..0x3F` privileged, `0x80..0xBF` unprivileged), EV56 `BWX` extension bitfields (`AMASK`)

5. **`[PYXIS]` — _21174 Core Logic Chip Technical Reference Manual_ & _DIGITAL Personal WorkStation a-Series / au-Series (Miata) Technical Summary_**
   - DEC Order No. `EK-ALMIA-UI` / `21174` Pyxis Core Logic Documentation
   - Cited Sections:
     - 40-bit Physical I/O Map (`0x80_0000_0000..0x8B_FFFF_FFFF`: Sparse Mem/IO, Dense Mem, Pyxis CSRs `0x87_4000_0000`, MCR `0x87_5000_0000`, PCI DMA Windows `0x87_6000_0000`, Interrupt CSRs `0x87_A000_0000`, BWX Linear PCI/IO/CFG `0x88..0x8B`)
     - Miata PCI bus topology (`Intel 82378ZB` SIO PCI0 slot 7, `DEC 21152` P2P PCI0->PCI1, `DEC 21143` Tulip PCI1 slot 7, `QLogic ISP1020` SCSI PCI1 slot 8)
     - Legacy ISA console/system peripherals (`NS16550A` COM1 `0x3F8`, `MC146818` RTC `0x70`, Dual `8259A` PIC `0x20`/`0xA0`, `8254` PIT `0x40`)


6. **`[NTALPHA]` — _Windows NT Alpha AXP Calling Standard_ & Windows NT 4.0 DDK Architecture Definitions (`ntalpha.h`)**
   - Cited Sections: NT `CALL_PAL` opcodes (`0x00..0x3F` privileged, `0x80..0xBF` unprivileged), 32-level `IRQL` (`0..31`), 2-level 8 KB page tables with 4-byte `HARDWARE_PTE`s, `KSEG0` (`0xFFFFFFFF80000000`), `IVPTBR`/`MVPTBR` (`0xFFFFFFFFC0000000`).

7. **`[ARC12]` — _Advanced RISC Computing (ARC) Specification_, Version 1.2 (ACE Consortium, 1992)**
   - Cited Sections: System Parameter Block (`SPB` `"ARCS"` at `0x80001000`), 43-entry `FirmwareVector`, `MEMORY_DESCRIPTOR` types, Component Tree (`GetPeer`, `GetChild`, `GetParent`, `GetComponent`, `GetConfigurationData`), Environment Variables, Console/Block/Filesystem I/O, `Load`/`Invoke`/`Execute`.

8. **`[PECOFF]` — _Microsoft Portable Executable and Common Object File Format Specification_**
   - Cited Sections: `IMAGE_FILE_MACHINE_ALPHA` (`0x0184`), PE32 (`0x010B`) & raw COFF headers, section mapping, `.reloc` base relocation types (`ABSOLUTE`, `HIGH`, `LOW`, `HIGHLOW`, `HIGHADJ`, `DIR64`).

9. **`[ISO9660]` — _ECMA-119 / ISO 9660_ & _Microsoft FAT12/FAT16 File System Specification_**
   - Cited Sections: ISO-9660 Primary Volume Descriptor (sector 16), directory records & `;1` version suffix; FAT12/FAT16 BPB, FAT cluster chains, 8.3 directory entries.