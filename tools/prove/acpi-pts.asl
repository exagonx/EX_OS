/*
 * tools/prove/acpi-pts.asl - a _PTS for tools/prova_acpi.sh (voce 149)
 * EX-OS - Extensible Operating System
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * QEMU's DSDTs have no _PTS: this SSDT (-acpitable) gives one that sleeps,
 * stalls, reads the reset vector through a SystemMemory region (0xEA, the far
 * jump, = "J") and writes "PTS5J" to QEMU's debug port 0x402 - the proof
 * that ACPICA ran the firmware's method with its argument at power off.
 */
DefinitionBlock ("", "SSDT", 2, "EXOS", "PROVAPTS", 1)
{
    OperationRegion (EXDP, SystemIO, 0x402, 1)
    Field (EXDP, ByteAcc, NoLock, Preserve) { EXDB, 8 }
    OperationRegion (EXRV, SystemMemory, 0x000FFFF0, 16)
    Field (EXRV, ByteAcc, NoLock, Preserve) { RST0, 8 }
    Method (\_PTS, 1, Serialized)
    {
        Sleep (20)
        Stall (50)
        EXDB = 0x50
        EXDB = 0x54
        EXDB = 0x53
        EXDB = (0x30 + Arg0)
        If (RST0 == 0xEA) { EXDB = 0x4A } Else { EXDB = 0x3F }
        EXDB = 0x0A
    }
}
