// SPDX-License-Identifier: GPL-2.0-or-later

DefinitionBlock ("", "SSDT", 2, "QEMU  ", "IA64SSDT", 0x00000001)
{
    // iasl needs these; fw-strip-external.py keeps them out of the AML.
    External (\_SB.PCI0, DeviceObj)
    // The south bridge's LPC/ISA function, declared in the DSDT.
    External (\_SB.PCI0.ISA, DeviceObj)

    Scope (\_SB)
    {
        Name (C0EN, 0x0F)
        // Keep these as AML BytePrefix objects; firmware patches the payload.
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

    Scope (\_SB.PCI0.ISA)
    {
        Name (P2EN, 0x0F)
        Name (U2EN, 0x0F)

        // The Super I/O's UART1: COM1 at 3F8h on ISA IRQ 4, the console.
        // Both ports take an EISA ID _HID, as in the i2000 firmware's DSDT:
        // a string _HID ends AIX 5L's walk of this scope before PS2K, and
        // AIX then never sets up the console keyboard.
        Device (UAR0)
        {
            Name (_HID, EisaId ("PNP0501"))
            /*
             * A typed byte, as every Name in the i2000 DSDT: the ACPI-CA in
             * HP-UX 11i v1.5 reads a NULL walk state when it evaluates a
             * named Zero, One or Ones (AcpiAmlResolveNodeToValue).
             */
            Name (_UID, 0x00)
            Name (_CRS, ResourceTemplate ()
            {
                IO (Decode16, 0x03F8, 0x03F8, 8, 8)
                IRQNoFlags () {4}
            })
        }

        // UART2: COM2 at 2F8h on IRQ 3, fitted when the board has a debug
        // port (U2EN is patched by the firmware).
        Device (UAR1)
        {
            Name (_HID, EisaId ("PNP0501"))
            Name (_UID, 0x01)
            Method (_STA, 0, NotSerialized)
            {
                Return (U2EN)
            }
            Name (_CRS, ResourceTemplate ()
            {
                IO (Decode16, 0x02F8, 0x02F8, 8, 8)
                IRQNoFlags () {3}
            })
        }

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
}
