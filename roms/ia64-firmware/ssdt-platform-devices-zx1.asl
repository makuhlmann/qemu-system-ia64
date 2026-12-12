// SPDX-License-Identifier: GPL-2.0-or-later
//
// zx1-profile SSDT.  The PCI-scoped devices of ssdt-platform-devices.asl hang
// off \_SB.SBA0.PCI0 instead of \_SB.PCI0, because the zx1 DSDT nests the PCI
// root inside the HP zx1 SBA IOC (see dsdt-pci-root-zx1.asl), and the serial
// ports are the PDH UARTs under rope 1's root.  The Processor objects stay at
// \_SB.  Published only when the machine selects chipset=zx1.
//
// Recompile with:  iasl -on -oi ssdt-platform-devices-zx1.asl
// Keep the CxEN/P2EN enable bytes as AML BytePrefix objects; the firmware
// patches the payload (see ssdt-platform-devices.asl).

DefinitionBlock ("", "SSDT", 2, "QEMU  ", "IA64SSDT", 0x00000001)
{
    // iasl needs these; fw-strip-external.py keeps them out of the AML.
    External (\_SB.SBA0.PCI0, DeviceObj)
    External (\_SB.SBA0.PCI1, DeviceObj)

    Scope (\_SB)
    {
        Name (C0EN, 0x0F)
        Name (C1EN, 0x0F)
        Name (C2EN, 0x0F)
        Name (C3EN, 0x0F)
        Name (C4EN, 0x0F)
        Name (C5EN, 0x0F)
        Name (C6EN, 0x0F)
        Name (C7EN, 0x0F)

        Processor (CPU0, 0, 0, 0)
        {
            Method (_STA, 0, NotSerialized)
            {
                Return (C0EN)
            }
        }

        Processor (CPU1, 1, 0, 0)
        {
            Method (_STA, 0, NotSerialized)
            {
                Return (C1EN)
            }
        }

        Processor (CPU2, 2, 0, 0)
        {
            Method (_STA, 0, NotSerialized)
            {
                Return (C2EN)
            }
        }

        Processor (CPU3, 3, 0, 0)
        {
            Method (_STA, 0, NotSerialized)
            {
                Return (C3EN)
            }
        }

        Processor (CPU4, 4, 0, 0)
        {
            Method (_STA, 0, NotSerialized)
            {
                Return (C4EN)
            }
        }

        Processor (CPU5, 5, 0, 0)
        {
            Method (_STA, 0, NotSerialized)
            {
                Return (C5EN)
            }
        }

        Processor (CPU6, 6, 0, 0)
        {
            Method (_STA, 0, NotSerialized)
            {
                Return (C6EN)
            }
        }

        Processor (CPU7, 7, 0, 0)
        {
            Method (_STA, 0, NotSerialized)
            {
                Return (C7EN)
            }
        }

    }

    Scope (\_SB.SBA0.PCI0)
    {
        Name (P2EN, 0x0F)

        Device (PS2K)
        {
            Name (_HID, EisaId ("PNP0303"))
            Method (_STA, 0, NotSerialized)
            {
                Return (P2EN)
            }
            Name (_CRS, ResourceTemplate ()
            {
                IO (Decode16, 0x0060, 0x0060, 1, 1)
                IO (Decode16, 0x0064, 0x0064, 1, 1)
                IRQNoFlags () {1}
            })
        }

        Device (PS2M)
        {
            Name (_HID, EisaId ("PNP0F13"))
            Method (_STA, 0, NotSerialized)
            {
                Return (P2EN)
            }
            Name (_CRS, ResourceTemplate ()
            {
                IRQNoFlags () {12}
            })
        }
    }

    // The PDH UARTs under rope 1's root, as the rx2600's SSDT for PCI1 has
    // them (capture 2026-10-03, ACPI-18): SER0, the console, at FF5E_0000 on
    // GSI 34 and SER1, the debug port of the DBGP, at FF5E_2000 on GSI 35,
    // inputs 7 and 8 of rope 1's I/O SAPIC, edge-triggered and active high.
    // The _UIDs are the rx2600's; the EFI console paths name Acpi(PNP0501,0).
    // _CRS has the form of the rx2600 firmware's \LBA.SCRS: a shared
    // interrupt, then a DWordMemory range.  OpenVMS V8.1 takes the UART base
    // only from a 32-bit address descriptor; with a QWordMemory one it finds
    // no console adapter and bugchecks INVEXCEPTN.
    Scope (\_SB.SBA0.PCI1)
    {
        Device (SER0)
        {
            Name (_HID, EisaId ("PNP0501"))
            Name (_UID, Zero)
            Name (_CRS, ResourceTemplate ()
            {
                Interrupt (ResourceConsumer, Edge, ActiveHigh, Shared, ,,)
                {
                    34
                }
                DWordMemory (ResourceConsumer, PosDecode, MinFixed,
                    MaxFixed, NonCacheable, ReadWrite,
                    0, 0xFF5E0000, 0xFF5E0007, 0, 8)
            })
        }

        Device (SER1)
        {
            Name (_HID, EisaId ("PNP0501"))
            Name (_UID, 0x00010000)
            Name (_CRS, ResourceTemplate ()
            {
                Interrupt (ResourceConsumer, Edge, ActiveHigh, Shared, ,,)
                {
                    35
                }
                DWordMemory (ResourceConsumer, PosDecode, MinFixed,
                    MaxFixed, NonCacheable, ReadWrite,
                    0, 0xFF5E2000, 0xFF5E2007, 0, 8)
            })
        }
    }
}
