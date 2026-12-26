/*
 * Intel 82468GX I/O and Firmware Bridge
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_SOUTHBRIDGE_INTEL_82468GX_H
#define HW_SOUTHBRIDGE_INTEL_82468GX_H

#include "hw/pci/pci.h"
#include "hw/rtc/mc146818rtc.h"
#include "qom/object.h"

typedef struct IDEBus IDEBus;

#define TYPE_INTEL_82468GX_IFB "intel-82468gx-ifb"
OBJECT_DECLARE_SIMPLE_TYPE(Intel82468GXIFBState, INTEL_82468GX_IFB)

#define TYPE_INTEL_82468GX_IFB_IDE   "intel-82468gx-ifb-ide"
#define TYPE_INTEL_82468GX_IFB_USB   "intel-82468gx-ifb-usb-uhci"
#define TYPE_INTEL_82468GX_IFB_SMBUS "intel-82468gx-ifb-smbus"

#define INTEL_82468GX_IFB_FUNCTIONS 4
#define INTEL_82468GX_IFB_GPIO_LEGACY "legacy"
#define INTEL_82468GX_IFB_GPIO_ISA_IRQ "isa-irq"
#define INTEL_82468GX_IFB_GPIO_SCI    "sci"
/* SMI# of the LPC function (SSDM 16.2.2), and the SMBus function's SMI. */
#define INTEL_82468GX_IFB_GPIO_SMI    "smi"
/* BIOS_WEN (SSDM 11.1.11): writes to the firmware ranges reach the flash. */
#define INTEL_82468GX_IFB_GPIO_BIOS_WEN "bios-wen"
/* ACPI I/O base the board firmware programs at POST; 0 = part reset state. */
#define INTEL_82468GX_IFB_PROP_INIT_ACPI_BASE "init-acpi-base"
#define INTEL_82468GX_IFB_PROP_GPIO_INPUTS    "gpio-inputs"
#define INTEL_82468GX_IFB_PROP_BATTERY        "battery"
/*
 * The battery-backed RTC RAM as a board keeps it in a file: a tag, then the
 * standard and the extended bank, 128 bytes each.  An area without the tag
 * is a new battery.
 */
#define INTEL_82468GX_IFB_BATTERY_SIZE        512
#define INTEL_82468GX_IFB_BATTERY_MAGIC       "IFB-RTC1"

#define INTEL_82468GX_IFB_VENDOR_ID       0x8086
#define INTEL_82468GX_IFB_LPC_DEVICE_ID   0x7600
#define INTEL_82468GX_IFB_IDE_DEVICE_ID   0x7601
#define INTEL_82468GX_IFB_USB_DEVICE_ID   0x7602
#define INTEL_82468GX_IFB_SMBUS_DEVICE_ID 0x7603
/* Stepping A-0 (Specification Update 249731-002, p.55). */
#define INTEL_82468GX_IFB_REVISION        0x01

/* Bits 31:16 of each function's I/O base are hardwired to 0. */
#define INTEL_82468GX_IFB_BAR_MASK        0xfff0

#define INTEL_82468GX_IFB_IDETIM_PRIMARY  0x40
#define INTEL_82468GX_IFB_IDETIM_SECONDARY 0x42
#define INTEL_82468GX_IFB_IDETIM_DECODE   BIT(15)

Intel82468GXIFBState *intel_82468gx_ifb_create(PCIBus *bus, int devfn,
                                               uint32_t gpio_inputs,
                                               BlockBackend *battery,
                                               uint16_t init_acpi_base,
                                               Error **errp);
MC146818RtcState *intel_82468gx_ifb_rtc(Intel82468GXIFBState *s);
PCIDevice *intel_82468gx_ifb_function(Intel82468GXIFBState *s,
                                      unsigned function);
ISABus *intel_82468gx_ifb_isa_bus(Intel82468GXIFBState *s);
IDEBus *intel_82468gx_ifb_ide_bus(Intel82468GXIFBState *s,
                                  unsigned channel);
I2CBus *intel_82468gx_ifb_smbus(Intel82468GXIFBState *s);
int intel_82468gx_ifb_pic_read_irq(Intel82468GXIFBState *s);
void intel_82468gx_ifb_configure_acpi(Intel82468GXIFBState *s,
                                      uint16_t io_base);

#endif
