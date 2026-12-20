// SPDX-License-Identifier: GPL-2.0-or-later
//
// zx1-profile DSDT: the PCI root bridge PCI0 is nested inside the HP zx1 SBA
// IOC device SBA0 (HWP0001), because Linux sba_iommu's sba_connect_bus() finds
// the IOC by walking *up* the ACPI parent chain from each PCI root ("the IOC
// scope encloses PCI root bridges in the ACPI namespace").  A sibling SBA0
// would make the device appear but never associate, so DMA would fall back to
// swiotlb.  This variant is published only when the machine selects
// chipset=zx1; the flat dsdt-pci-root.asl still serves the 460gx/E8870 guests
// (and XP 2002 / build 2600, which does not support zx1).
//
// Recompile with:  iasl -on -oi dsdt-pci-root-zx1.asl
//
// The -oi flag and the 0x00 constants inside _S5 and _PRT are load-bearing:
// they keep every *package element* a typed literal rather than a
// ZeroOp/OneOp constant opcode, which older Linux ACPI-CA rejects when walking
// package elements raw (see dsdt-pci-root.asl for the full rationale).  The
// PCI0 body below is copied verbatim from that file so the Windows-driven _CRS
// producer windows and _PRT behave identically; only the enclosing SBA0 device
// is new.
//
// PCI0 keeps _HID "PNP0A03" (not HWP0002): Windows XP 3790 / Server 2003 -- the
// Windows releases that support zx1 -- validate the install disk's ancestor
// bridges against a fixed list that only accepts a PNP0A03 _HID.  sba_iommu
// matches the HWP0001 ancestor, not the root's own _HID, so PNP0A03 is safe.

DefinitionBlock ("", "DSDT", 2, "QEMU  ", "IA64DSDT", 0x00000001)
{
    // SLP_TYP 5, as in HP's DSDT on the rx2600.
    Name (_S5, Package (0x04)
    {
        0x05,
        0x05,
        0x00,
        0x00
    })

    Scope (\_SB)
    {
        Device (SBA0)
        {
            // HP zx1 System Bus Adapter / IOC (the IOMMU).  PNP0A05 makes the
            // OS enumerate the nested PCI root(s).
            Name (_HID, EisaId ("HWP0001"))
            Name (_CID, EisaId ("PNP0A05"))
            Name (_UID, Zero)
            Name (_CCA, One)
            // Rope 4's root: LBA0 on the PCI/AGP riser, PCX4 on the PCI-X one.
            // The firmware patches these _STA values from the ioa's straps,
            // X3EN when a PCI display adapter sits in rope 3's slot 2, and
            // L0VG when the AGP slot holds the display adapter.
            Name (L0EN, 0x0F)
            Name (X4EN, 0x00)
            Name (X3EN, 0x00)
            Name (L0VG, 0x0F)
            // The IOC CSR block.  Linux sba_iommu locates the IOC base NOT from
            // a memory descriptor but from an HP-specific "CCSR" vendor-defined
            // resource: hp_acpi_csr_space() -> acpi_find_vendor_resource() looks
            // for a Vendor-Defined Large (0x84) resource whose data is
            //   guid_id=0x02, GUID 69e9adf9-924f-ab5f-f64a-24d201370ead,
            //   then u64 csr_base + u64 csr_length (16-byte payload).
            // It then reads the IOC registers at csr_base + ZX1_IOC_OFFSET
            // (0x1000) + IBASE(0x300); the model maps the IOMMU register window
            // at CSR offset 0x1300.  Emitting only a memory descriptor (as a
            // first attempt did) leaves the IOC uninitialised.  The GUID bytes
            // below are the EFI_GUID(0x69e9adf9,0x924f,0xab5f,f6,4a,24,d2,01,37,
            // 0e,ad) little-endian encoding.  Keep the base/length in lockstep
            // with IA64_SBA_CSR_BASE / IA64_SBA_CSR_SIZE.
            Name (_CRS, ResourceTemplate ()
            {
                VendorLong ()
                {
                    0x02,                                           // guid_id
                    0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                    0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                    0x00, 0x00, 0xD0, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED00000
                    0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x10000
                }
                Memory32Fixed (ReadWrite, 0xFED00000, 0x00010000)
                // The address ranges the SBA routes to its ropes, from the
                // SBA record of the HP firmware's SCRAM (FF45_F7A0 on the
                // model): the ports and the low MMIO, which \SBA.CRS gives
                // as producers (the ports as a WordIO, whose length field
                // cannot hold 0x10000).  HP-UX 11i v1.6 counts them and
                // configures no I/O without one.  The GMMIO ranges are left
                // out: no root here produces GMMIO.
                DWordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                    EntireRange, 0, 0x0000, 0xFFFF, 0, 0x10000, , ,
                    , TypeStatic, DenseTranslation)
                DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                    NonCacheable, ReadWrite,
                    0, 0x000A0000, 0x000FFFFF, 0, 0x00060000, , ,
                    , AddressRangeMemory, TypeStatic)
                DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                    NonCacheable, ReadWrite,
                    0, 0x80000000, 0xFDFFFFFF, 0, 0x7E000000, , ,
                    , AddressRangeMemory, TypeStatic)
            })

            // The BMC's KCS2 port, as the rx2600's \_SB.SBA0.MI0 (capture
            // BMC-11; the HP firmware takes the port from entry 2 of the SCRAM
            // BMC record).  It has HP's TYPE, SPEC and INTR in place of the
            // _IFT and _SRV of IPMI v2.0 C3-2: KCS, IPMI 1.0, no interrupt.
            // It is SBA0's first child there: the roots come from SSDTs, and
            // HP-UX numbers its nodes in namespace order (ipmi at 250/0).
            Device (MI0)
            {
                Name (_HID, EisaId ("IPI0001"))
                Name (_UID, 0x00)
                Name (_CRS, ResourceTemplate ()
                {
                    DWordMemory (ResourceConsumer, PosDecode, MinFixed,
                        MaxFixed, NonCacheable, ReadWrite,
                        0, 0xFF5B0000, 0xFF5B0003, 0, 4)
                })
                Method (TYPE, 0, NotSerialized)
                {
                    Return (0x0101)
                }
                Method (SPEC, 0, NotSerialized)
                {
                    Return (0x10)
                }
                Method (INTR, 0, NotSerialized)
                {
                    Return (0x00)
                }
            }

            Device (PCI0)
            {
                Name (_HID, "PNP0A03")
                Name (_CID, "PNP0A03")
                Name (_SEG, Zero)
                Name (_BBN, Zero)
                Name (_UID, Zero)
                Name (_CCA, One)
                Name (_CRS, ResourceTemplate ()
                {
                    // Rope 0's buses 0x00..0x1F (IA64_ZX1_ROPE_BUSES).
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed,
                        PosDecode, 0, 0, 0x001F, 0, 0x0020)
                    // The mio gives each rope 8 KB of port space by port bits
                    // 15:13 (mio ERS 2.4.1): rope 0 has 0x0000..0x1FFF, less
                    // the legacy VGA ports 0x3B0..0x3DF, which the VGA route
                    // sends to the graphics rope (its root must decode them
                    // with the 0xA0000 aperture, or the VGA arbiter fails the
                    // device with Code 10).
                    // Every root's windows take the forms of the rx2600
                    // firmware's \LBA.CRS: ports a WordIO, untranslated and
                    // static (\LBA.IOSP), LMMIO a DWordMemory (\LBA.LMSP),
                    // only GMMIO a QWordMemory (\LBA.GMSP).  HP-UX 11i v1.6
                    // takes an Address16 I/O window as ports, an Address32
                    // memory window as LMMIO and an Address64 one as GMMIO,
                    // and skips QWordIO: its lba driver then finds no ports
                    // for the root and leaves it unclaimed.
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x0000, 0x03AF, 0, 0x03B0, , ,
                        , TypeStatic, DenseTranslation)
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x03E0, 0x1FFF, 0, 0x1C20, , ,
                        , TypeStatic, DenseTranslation)
                    // Rope 0's LMMIO share, which the HP firmware's POST
                    // gives rope 0's decoder (zx1 reference §8.5).  Keep in
                    // lockstep with IA64_ZX1_ROPE0_MMIO_* in ia64_vpc_abi.h.
                    DWordMemory (ResourceProducer, PosDecode, MinFixed,
                        MaxFixed, NonCacheable, ReadWrite,
                        0, 0x80000000, 0x8FFFFFFF, 0, 0x10000000)
                    // Rope 0's ioa CSR, as the HP firmware's \LBA.CRS gives
                    // it from the SCRAM LBA record (range type 5: FED2_0000,
                    // length 0x2000).  HP-UX 11i v1.6's ia64_init_cec reads
                    // the root's FUNCTION_ID there; without the descriptor it
                    // reads a stale address, fails the root and ends its
                    // namespace walk, so no root is configured.
                    VendorLong ()
                    {
                        0x02,                                           // guid_id
                        0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                        0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                        0x00, 0x00, 0xD2, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED20000
                        0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x2000
                    }
                })
                Name (_PRT, Package ()
                {
                    Package () { 0x0000FFFF, 0, 0x00, 16 },
                    Package () { 0x0000FFFF, 1, 0x00, 17 },
                    Package () { 0x0000FFFF, 2, 0x00, 18 },
                    Package () { 0x0000FFFF, 3, 0x00, 19 },
                    // Core I/O seats.  The vendor firmware's own SCRAM
                    // records wire device 1 to the rope's first three
                    // interrupts, device 2 to the sixth and device 3 to the
                    // fifth; keep in lockstep with longspeak_pci0_intx in
                    // hw/ia64/longspeak.c.
                    Package () { 0x0001FFFF, 0, 0x00, 16 },
                    Package () { 0x0001FFFF, 1, 0x00, 17 },
                    Package () { 0x0001FFFF, 2, 0x00, 18 },
                    Package () { 0x0001FFFF, 3, 0x00, 19 },
                    Package () { 0x0002FFFF, 0, 0x00, 21 },
                    Package () { 0x0002FFFF, 1, 0x00, 21 },
                    Package () { 0x0002FFFF, 2, 0x00, 21 },
                    Package () { 0x0002FFFF, 3, 0x00, 21 },
                    Package () { 0x0003FFFF, 0, 0x00, 20 },
                    Package () { 0x0003FFFF, 1, 0x00, 20 },
                    Package () { 0x0003FFFF, 2, 0x00, 20 },
                    Package () { 0x0003FFFF, 3, 0x00, 20 },
                    Package () { 0x0004FFFF, 0, 0x00, 16 },
                    Package () { 0x0004FFFF, 1, 0x00, 17 },
                    Package () { 0x0004FFFF, 2, 0x00, 18 },
                    Package () { 0x0004FFFF, 3, 0x00, 19 },
                    Package () { 0x0005FFFF, 0, 0x00, 17 },
                    Package () { 0x0005FFFF, 1, 0x00, 18 },
                    Package () { 0x0005FFFF, 2, 0x00, 19 },
                    Package () { 0x0005FFFF, 3, 0x00, 16 },
                    Package () { 0x0006FFFF, 0, 0x00, 18 },
                    Package () { 0x0006FFFF, 1, 0x00, 19 },
                    Package () { 0x0006FFFF, 2, 0x00, 16 },
                    Package () { 0x0006FFFF, 3, 0x00, 17 }
                })
            }

            // Rope 1's ioa root, bus 0x20 as on the rx2600, which carries its
            // core I/O SCSI at device 1 and its gigabit LAN at device 2 there.
            // _UID is the bus number, the root our firmware's storage device
            // paths name.  Keep the windows in lockstep with IA64_ZX1_ROPE1_*
            // in ia64_vpc_abi.h, and the _PRT with longspeak_rope1_intx in
            // hw/ia64/longspeak.c: a slot's pins reach the pins of the ioa's
            // I/O SAPIC, global interrupts 27 up (base 27, as on the rx2600).
            Device (PCI1)
            {
                Name (_HID, "PNP0A03")
                Name (_CID, "PNP0A03")
                Name (_SEG, Zero)
                Name (_BBN, 0x20)
                Name (_UID, 0x20)
                Name (_CCA, One)
                Name (_CRS, ResourceTemplate ()
                {
                    // Rope 1's buses 0x20..0x3F, as on the rx2600.
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed,
                        PosDecode, 0, 0x0020, 0x003F, 0, 0x0020)
                    // The 8 bytes of each PDH UART, SER0 and SER1 in the
                    // SSDT: the vendor firmware's \LBA.CRS adds its serial
                    // ports' registers (\CLIB.LGMR) to the owning root's
                    // _CRS right after the bus range.  Without a window the
                    // root's arbiter has no range for them (Windows: code
                    // 12); OpenVMS V8.1 takes the root's last memory range
                    // as its window.
                    DWordMemory (ResourceProducer, PosDecode, MinFixed,
                        MaxFixed, NonCacheable, ReadWrite,
                        0, 0xFF5E0000, 0xFF5E0007, 0, 8)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed,
                        MaxFixed, NonCacheable, ReadWrite,
                        0, 0xFF5E2000, 0xFF5E2007, 0, 8)
                    // Rope 1's 8 KB of port space (mio ERS 2.4.1), less the
                    // upper 4 KB, which the mio's directed range sends to
                    // rope 2 (IA64_ZX1_IOS_DIR_*).
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x2000, 0x2FFF, 0, 0x1000, , ,
                        , TypeStatic, DenseTranslation)
                    // Rope 1's LMMIO as the HP firmware's POST sets it
                    // (IA64_ZX1_ROPE1_MMIO_*).
                    DWordMemory (ResourceProducer, PosDecode, MinFixed,
                        MaxFixed, NonCacheable, ReadWrite,
                        0, 0x90000000, 0x97FFFFFF, 0, 0x08000000)
                    // Rope 1's ioa CSR (SCRAM LBA record: FED2_2000, length
                    // 0x2000), as for PCI0.
                    VendorLong ()
                    {
                        0x02,                                           // guid_id
                        0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                        0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                        0x00, 0x20, 0xD2, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED22000
                        0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x2000
                    }
                })
                Name (_PRT, Package ()
                {
                    Package () { 0x0000FFFF, 0, 0x00, 27 },
                    Package () { 0x0000FFFF, 1, 0x00, 28 },
                    Package () { 0x0000FFFF, 2, 0x00, 29 },
                    Package () { 0x0000FFFF, 3, 0x00, 30 },
                    // The SCSI's two functions: INTA, INTB on pins 0 and 1.
                    Package () { 0x0001FFFF, 0, 0x00, 27 },
                    Package () { 0x0001FFFF, 1, 0x00, 28 },
                    Package () { 0x0001FFFF, 2, 0x00, 27 },
                    Package () { 0x0001FFFF, 3, 0x00, 28 },
                    // The gigabit LAN seat: every pin on pin 2.
                    Package () { 0x0002FFFF, 0, 0x00, 29 },
                    Package () { 0x0002FFFF, 1, 0x00, 29 },
                    Package () { 0x0002FFFF, 2, 0x00, 29 },
                    Package () { 0x0002FFFF, 3, 0x00, 29 },
                    Package () { 0x0003FFFF, 0, 0x00, 30 },
                    Package () { 0x0003FFFF, 1, 0x00, 27 },
                    Package () { 0x0003FFFF, 2, 0x00, 28 },
                    Package () { 0x0003FFFF, 3, 0x00, 29 },
                    Package () { 0x0004FFFF, 0, 0x00, 27 },
                    Package () { 0x0004FFFF, 1, 0x00, 28 },
                    Package () { 0x0004FFFF, 2, 0x00, 29 },
                    Package () { 0x0004FFFF, 3, 0x00, 30 }
                })
            }

            // Rope 2's root, buses 0x40..0x5F as on the rx2600: its ports are
            // rope 2's share and the 0x3000..0x3FFF that the mio directs to it
            // (IA64_ZX1_IOS_DIR_*), its window its LMMIO and ELMMIO.  No device
            // of the board sits on it, but the HP firmware describes the slot
            // the rope serves, device 1 with INTA-INTD on GSI 38-41 (its SCRAM
            // LBA 2 under this board), and asserts that every rope has records
            // (\LBA.PRT).
            Device (PCI2)
            {
                Name (_HID, EisaId ("HWP0002"))
                Name (_CID, EisaId ("PNP0A03"))
                Name (_SEG, Zero)
                Name (_BBN, 0x40)
                Name (_UID, 0x40)
                Name (_CCA, One)
                Name (_CRS, ResourceTemplate ()
                {
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed,
                        PosDecode, 0, 0x0040, 0x005F, 0, 0x0020)
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x3000, 0x5FFF, 0, 0x3000, , ,
                        , TypeStatic, DenseTranslation)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        NonCacheable, ReadWrite,
                        0, 0x98000000, 0xAFFFFFFF, 0, 0x18000000)
                    VendorLong ()
                    {
                        0x02,                                           // guid_id
                        0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                        0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                        0x00, 0x40, 0xD2, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED24000
                        0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x2000
                    }
                })
                Name (_PRT, Package ()
                {
                    Package () { 0x0001FFFF, 0, 0x00, 38 },
                    Package () { 0x0001FFFF, 1, 0x00, 39 },
                    Package () { 0x0001FFFF, 2, 0x00, 40 },
                    Package () { 0x0001FFFF, 3, 0x00, 41 }
                })
            }

            // Rope 3's root, buses 0x60..0x7F as on the rx2600, with its
            // window (IA64_ZX1_ROPE3_*) and its ports, rope 3's share (mio ERS
            // 2.4.1).  On the PCI/AGP riser (backplane=agp) a PCI display
            // adapter sits in its slot 2, device 1: a card without an AGP
            // connector fits a PCI-X slot, and the HP firmware routes VGA there
            // and uses it as its console (backplane plan D5); X3EN then gives
            // the root the legacy VGA ranges.  The slot's INTA-INTD reach GSI
            // 49-52 (SCRAM LBA 3, longspeak_wire_intx).  _UID is the bus
            // number, as PCI1's.
            Device (PCX3)
            {
                Name (_HID, EisaId ("HWP0002"))
                Name (_CID, EisaId ("PNP0A03"))
                Name (_SEG, Zero)
                Name (_BBN, 0x60)
                Name (_UID, 0x60)
                Name (_CCA, One)
                Name (CRSV, ResourceTemplate ()
                {
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed,
                        PosDecode, 0, 0x0060, 0x007F, 0, 0x0020)
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x03B0, 0x03DF, 0, 0x0030, , ,
                        , TypeStatic, DenseTranslation)
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x6000, 0x7FFF, 0, 0x2000, , ,
                        , TypeStatic, DenseTranslation)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        Cacheable, ReadWrite,
                        0, 0x000A0000, 0x000BFFFF, 0, 0x00020000)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        Cacheable, ReadWrite,
                        0, 0x000C0000, 0x000DFFFF, 0, 0x00020000)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        NonCacheable, ReadWrite,
                        0, 0xB0000000, 0xC7FFFFFF, 0, 0x18000000)
                    // Rope 3's ioa CSR in the rope window our firmware opens
                    // at FED2_0000 (fw_platform_init_rope_window), as PCX4's.
                    VendorLong ()
                    {
                        0x02,                                           // guid_id
                        0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                        0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                        0x00, 0x60, 0xD2, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED26000
                        0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x2000
                    }
                })
                Name (CRSN, ResourceTemplate ()
                {
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed,
                        PosDecode, 0, 0x0060, 0x007F, 0, 0x0020)
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x6000, 0x7FFF, 0, 0x2000, , ,
                        , TypeStatic, DenseTranslation)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        NonCacheable, ReadWrite,
                        0, 0xB0000000, 0xC7FFFFFF, 0, 0x18000000)
                    VendorLong ()
                    {
                        0x02,                                           // guid_id
                        0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                        0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                        0x00, 0x60, 0xD2, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED26000
                        0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x2000
                    }
                })
                Method (_CRS, 0, NotSerialized)
                {
                    If (X3EN)
                    {
                        Return (CRSV)
                    }
                    Return (CRSN)
                }
                Name (_PRT, Package ()
                {
                    Package () { 0x0001FFFF, 0, 0x00, 49 },
                    Package () { 0x0001FFFF, 1, 0x00, 50 },
                    Package () { 0x0001FFFF, 2, 0x00, 51 },
                    Package () { 0x0001FFFF, 3, 0x00, 52 }
                })
            }

            // HP zx1 LBA (Local Bus Adapter), the AGP-capable host bridge.
            // Linux hp-agp (drivers/char/agp/hp-agp.c) finds it via HWP0003,
            // reads its CSR block as PCI config space for an AGP capability, and
            // walks *up* the ACPI parent chain for the enclosing HWP0001 IOC
            // (SBA0) whose IOPDIR it reuses as the GART -- so LBA0 must nest
            // inside SBA0.  Its CSR base comes from the same HP CCSR
            // vendor-defined resource as the IOC (guid_id=0x02, GUID
            // 69e9adf9-...): rope 4's slot of the rope window, FED2_8000,
            // length 0x2000, as the HP firmware's \LBA.CRS gives it from the
            // SCRAM LBA record (range type 5).  Keep the base in lockstep with
            // IA64_LBA_CSR_BASE.
            // The Mercury (LBA/ioa) is a real PCI root bridge: it presents its
            // own PCI bus (0x80) with the AGP graphics adapter on it, exactly as
            // real zx1 puts the AGP master behind Mercury.  It carries _HID
            // HWP0003 (so the HP AgpMercury "hpagp" driver binds it) AND _CID
            // PNP0A03 (so Windows pci.sys owns it as a PCI root bridge and
            // enumerates the graphics on its child bus -- HpAgp.inf installs
            // pci.sys as the associated service on *HWP0003 and hpagp as a
            // filter).  It stays nested in SBA0 so Linux sba_iommu/hp-agp find
            // the enclosing HWP0001 IOC by walking up the ACPI parent chain.
            // The _CID is an EISA id, as on the rx2600, whose roots all report
            // the compatible ID *PNP0A03 (rx2600 capture 2026-10-03, the
            // Server 2003 SP2 registry).  Windows copies a string _CID as it
            // is and prefixes only an EISA id with '*' (WSRV03 base/busdrv/
            // acpi/driver/nt/get.c:966-990, 3350), and machine.inf binds pci
            // only to *PNP0A03: with the string, a Windows without hpagp left
            // the root at code 28 and never saw the adapter behind it.
            Device (LBA0)
            {
                Name (_HID, EisaId ("HWP0003"))
                Name (_CID, EisaId ("PNP0A03"))
                Name (_SEG, Zero)
                Name (_BBN, 0x80)
                Name (_UID, One)
                Name (_CCA, One)
                Method (_STA, 0, NotSerialized)
                {
                    Return (L0EN)
                }
                // The display adapter in the AGP slot.
                Name (CRSV, ResourceTemplate ()
                {
                    // Rope 4's buses 0x80..0xBF, the double-wide rope's
                    // (IA64_MERCURY_BUS).
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed,
                        PosDecode, 0, 0x0080, 0x00BF, 0, 0x0040)
                    // Legacy VGA I/O ports (0x3B0..0x3DF): the graphics adapter
                    // is the VGA owner, so its root decodes the legacy VGA I/O
                    // (the VGA arbiter designates the root that decodes both the
                    // VGA legacy I/O and the 0xA0000 aperture as the VGA owner).
                    // The rx2600 firmware gives this root its ports untranslated
                    // (\LBA.IOSP: offset 0, TypeStatic, DenseTranslation).  A
                    // translation makes acpi.sys export a translator for the
                    // root, which then has to translate the 1 GiB AGP aperture
                    // that hpagp adds to the requirements and finds no window
                    // for it: Code 33 (WSRV03 base/busdrv/acpi/driver/nt/
                    // translate.c:212,629).
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x03B0, 0x03DF, 0, 0x0030, , ,
                        , TypeStatic, DenseTranslation)
                    // The port space of ropes 4 and 5: the AGP ioa is a
                    // double-wide rope 4 (mio ERS 2.4.1), and the graphics
                    // I/O BAR sits at its start (IA64_ZX1_AGP_IO_BASE).
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x8000, 0xBFFF, 0, 0x4000, , ,
                        , TypeStatic, DenseTranslation)
                    // Legacy VGA aperture + option-ROM/VBIOS window: real zx1
                    // forwards VGA (and its VBE extension) cycles to the AGP rope.
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        Cacheable, ReadWrite,
                        0, 0x000A0000, 0x000BFFFF, 0, 0x00020000)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        Cacheable, ReadWrite,
                        0, 0x000C0000, 0x000DFFFF, 0, 0x00020000)
                    // Rope 4's LMMIO and ELMMIO as one window, as the rx2600's
                    // root at bus 80h has them (IA64_ZX1_ROPE4_*): the
                    // display's frame buffer, registers and ROM.
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        NonCacheable, ReadWrite,
                        0, 0xC8000000, 0xDFFFFFFF, 0, 0x18000000)
                    // The Mercury CSR register block -- the "Mercury MMIO base"
                    // the HP AgpMercury miniport scans _CRS for (it aborts with
                    // "Mercury MMIO base not found in _CRS!" otherwise).  It is
                    // consumed by this bridge, not forwarded to children, so it
                    // is a ResourceConsumer descriptor.
                    DWordMemory (ResourceConsumer, PosDecode, MinFixed, MaxFixed,
                        NonCacheable, ReadWrite,
                        0, 0xFED28000, 0xFED29FFF, 0, 0x00002000,
                        , , , AddressRangeMemory, TypeStatic)
                    // HP CCSR vendor descriptor (guid_id 0x02, GUID 69e9adf9-...)
                    // giving the same base -- Linux hp-agp reads the LBA base
                    // from here.
                    VendorLong ()
                    {
                        0x02,                                           // guid_id
                        0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                        0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                        0x00, 0x80, 0xD2, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED28000
                        0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x2000
                    }
                })
                // The AGP slot without the display adapter, which sits in
                // slot 2 (PCX3): no legacy VGA ranges and no graphics window.
                Name (CRSN, ResourceTemplate ()
                {
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed,
                        PosDecode, 0, 0x0080, 0x00BF, 0, 0x0040)
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x8000, 0xBFFF, 0, 0x4000, , ,
                        , TypeStatic, DenseTranslation)
                    DWordMemory (ResourceConsumer, PosDecode, MinFixed, MaxFixed,
                        NonCacheable, ReadWrite,
                        0, 0xFED28000, 0xFED29FFF, 0, 0x00002000,
                        , , , AddressRangeMemory, TypeStatic)
                    VendorLong ()
                    {
                        0x02,                                           // guid_id
                        0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                        0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                        0x00, 0x80, 0xD2, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED28000
                        0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x2000
                    }
                })
                // Two roots cannot both decode the legacy VGA ranges (lessons
                // section 4): the display's root takes them.
                Method (_CRS, 0, NotSerialized)
                {
                    If (L0VG)
                    {
                        Return (CRSV)
                    }
                    Return (CRSN)
                }
                // Graphics is device 0 on the Mercury bus: INTA-INTD on the
                // first four inputs of rope 4's I/O SAPIC, base 60 (the
                // rx2600's AGP _PRT: 0A to 60, 0B to 61).
                Name (_PRT, Package ()
                {
                    Package () { 0x0000FFFF, 0, 0x00, 60 },
                    Package () { 0x0000FFFF, 1, 0x00, 61 },
                    Package () { 0x0000FFFF, 2, 0x00, 62 },
                    Package () { 0x0000FFFF, 3, 0x00, 63 }
                })
            }

            // Rope 4 on the stock rx2600's PCI-X riser (backplane=pcix): a
            // PCI-X root with the display adapter in its one slot, device 1
            // (rx2600 run 4: Acpi(HWP0002,400)/Pci(1|0)).  HWP0002 with the
            // compatible ID *PNP0A03, as the rx2600's roots.  Same bus, _UID
            // and windows as LBA0, whose place it takes; the slot's INTA-INTD
            // reach GSI 60-63 (SCRAM LBA 4, longspeak_wire_intx).
            Device (PCX4)
            {
                Name (_HID, EisaId ("HWP0002"))
                Name (_CID, EisaId ("PNP0A03"))
                Name (_SEG, Zero)
                Name (_BBN, 0x80)
                Name (_UID, One)
                Name (_CCA, One)
                Method (_STA, 0, NotSerialized)
                {
                    Return (X4EN)
                }
                Name (_CRS, ResourceTemplate ()
                {
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed,
                        PosDecode, 0, 0x0080, 0x00BF, 0, 0x0040)
                    // The display's root decodes both legacy VGA ranges.
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x03B0, 0x03DF, 0, 0x0030, , ,
                        , TypeStatic, DenseTranslation)
                    // Rope 4's port share, ropes 4 and 5 (mio ERS 2.4.1).
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0x8000, 0xBFFF, 0, 0x4000, , ,
                        , TypeStatic, DenseTranslation)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        Cacheable, ReadWrite,
                        0, 0x000A0000, 0x000BFFFF, 0, 0x00020000)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        Cacheable, ReadWrite,
                        0, 0x000C0000, 0x000DFFFF, 0, 0x00020000)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        NonCacheable, ReadWrite,
                        0, 0xC8000000, 0xDFFFFFFF, 0, 0x18000000)
                    // The vendor firmware gives every root its ioa's CSR in
                    // the HP CCSR descriptor (\LBA.CRS, range type 5); rope
                    // 4's ioa is LBA0's.  Linux 2.4.17's hpzx1 probe walks
                    // the _CRS of every HWP0002 for it and never returns
                    // when it is missing (acpi_get_crs_type stops at the
                    // zero-length end tag).
                    VendorLong ()
                    {
                        0x02,                                           // guid_id
                        0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                        0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                        0x00, 0x80, 0xD2, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED28000
                        0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x2000
                    }
                })
                Name (_PRT, Package ()
                {
                    Package () { 0x0001FFFF, 0, 0x00, 60 },
                    Package () { 0x0001FFFF, 1, 0x00, 61 },
                    Package () { 0x0001FFFF, 2, 0x00, 62 },
                    Package () { 0x0001FFFF, 3, 0x00, 63 }
                })
            }

            // Rope 6's root, buses 0xC0..0xDF as on the rx2600, with rope 6's
            // ports and LMMIO.  No device of the board sits on it; the _PRT is
            // that of its slot, device 1 on GSI 71-74, as PCI2's (SCRAM LBA 6).
            Device (PCI6)
            {
                Name (_HID, EisaId ("HWP0002"))
                Name (_CID, EisaId ("PNP0A03"))
                Name (_SEG, Zero)
                Name (_BBN, 0xC0)
                Name (_UID, 0xC0)
                Name (_CCA, One)
                Name (_CRS, ResourceTemplate ()
                {
                    WordBusNumber (ResourceProducer, MinFixed, MaxFixed,
                        PosDecode, 0, 0x00C0, 0x00DF, 0, 0x0020)
                    WordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode,
                        EntireRange, 0, 0xC000, 0xDFFF, 0, 0x2000, , ,
                        , TypeStatic, DenseTranslation)
                    DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed,
                        NonCacheable, ReadWrite,
                        0, 0xE0000000, 0xEFFFFFFF, 0, 0x10000000)
                    VendorLong ()
                    {
                        0x02,                                           // guid_id
                        0xF9, 0xAD, 0xE9, 0x69, 0x4F, 0x92, 0x5F, 0xAB, // GUID[0:7]
                        0xF6, 0x4A, 0x24, 0xD2, 0x01, 0x37, 0x0E, 0xAD, // GUID[8:15]
                        0x00, 0xC0, 0xD2, 0xFE, 0x00, 0x00, 0x00, 0x00, // base 0xFED2C000
                        0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00  // length 0x2000
                    }
                })
                Name (_PRT, Package ()
                {
                    Package () { 0x0001FFFF, 0, 0x00, 71 },
                    Package () { 0x0001FFFF, 1, 0x00, 72 },
                    Package () { 0x0001FFFF, 2, 0x00, 73 },
                    Package () { 0x0001FFFF, 3, 0x00, 74 }
                })
            }
        }
    }
}
