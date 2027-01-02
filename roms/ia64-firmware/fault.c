/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The report of a fault or trap that the firmware does not handle, with the
 * registers that HP's rx2600 firmware also prints for one.
 */

#include "fw-services.h"
#include "fw-acpi.h"
#include "fw-fault.h"

#define ISR_NI                      (1ULL << 39)
#define VECTOR_DATA_NESTED_TLB      0x1400U

/* fw_fault_entry fills this in. */
struct {
    UINT64 taken;
    UINT64 vector;
    UINT64 iip, ipsr, isr, ifa, itir, iipa, ifs, iim, iha;
    UINT64 b0, pr, lid, sp, gp;
} fw_fault_record;

UINT8 fw_fault_stack[IA64_FW_FAULT_STACK_SIZE] __attribute__((aligned(64)));

/* SDM Vol. 2 Table 5-7. */
static const struct {
    UINT16 offset;
    const char *name;
} mVectorNames[] = {
    { 0x0000, "VHPT Translation" },
    { 0x0400, "Instruction TLB" },
    { 0x0800, "Data TLB" },
    { 0x0c00, "Alternate Instruction TLB" },
    { 0x1000, "Alternate Data TLB" },
    { 0x1400, "Data Nested TLB" },
    { 0x1800, "Instruction Key Miss" },
    { 0x1c00, "Data Key Miss" },
    { 0x2000, "Dirty-Bit" },
    { 0x2400, "Instruction Access-Bit" },
    { 0x2800, "Data Access-Bit" },
    { 0x2c00, "Break Instruction" },
    { 0x3400, "Virtual External Interrupt" },
    { 0x5000, "Page Not Present" },
    { 0x5100, "Key Permission" },
    { 0x5200, "Instruction Access Rights" },
    { 0x5300, "Data Access Rights" },
    { 0x5400, "General Exception" },
    { 0x5500, "Disabled FP-Register" },
    { 0x5600, "NaT Consumption" },
    { 0x5700, "Speculation" },
    { 0x5900, "Debug" },
    { 0x5a00, "Unaligned Reference" },
    { 0x5b00, "Unsupported Data Reference" },
    { 0x5c00, "Floating-point Fault" },
    { 0x5d00, "Floating-point Trap" },
    { 0x5e00, "Lower-Privilege Transfer Trap" },
    { 0x5f00, "Taken Branch Trap" },
    { 0x6000, "Single Step Trap" },
    { 0x6100, "Virtualization" },
    { 0x6900, "IA-32 Exception" },
    { 0x6a00, "IA-32 Intercept" },
    { 0x6b00, "IA-32 Interrupt" },
};

typedef void (*FW_PUTS)(const char *String);

static void fault_put_hex(FW_PUTS Puts, UINT64 Value, UINTN Digits)
{
    char text[2 + 16 + 1];
    UINTN i;

    text[0] = '0';
    text[1] = 'x';
    for (i = 0; i < Digits; i++) {
        text[2 + i] =
            "0123456789ABCDEF"[(Value >> (4 * (Digits - 1 - i))) & 0xf];
    }
    text[2 + Digits] = 0;
    Puts(text);
}

static void fault_print(FW_PUTS Puts)
{
    const struct {
        const char *name;
        UINT64 value;
    } registers[] = {
        { "\niip  = ", fw_fault_record.iip },
        { "  ipsr = ", fw_fault_record.ipsr },
        { "\nisr  = ", fw_fault_record.isr },
        { "  ifa  = ", fw_fault_record.ifa },
        { "\nitir = ", fw_fault_record.itir },
        { "  iipa = ", fw_fault_record.iipa },
        { "\nifs  = ", fw_fault_record.ifs },
        { "  iim  = ", fw_fault_record.iim },
        { "\niha  = ", fw_fault_record.iha },
        { "  b0   = ", fw_fault_record.b0 },
        { "\nsp   = ", fw_fault_record.sp },
        { "  gp   = ", fw_fault_record.gp },
        { "\npr   = ", fw_fault_record.pr },
        { "  lid  = ", fw_fault_record.lid },
    };
    BOOLEAN nested_tlb = fw_fault_record.vector == VECTOR_DATA_NESTED_TLB;
    UINTN i;

    Puts("\nUnexpected fault: ");
    for (i = 0; i < sizeof(mVectorNames) / sizeof(mVectorNames[0]); i++) {
        if (mVectorNames[i].offset == fw_fault_record.vector) {
            Puts(mVectorNames[i].name);
        }
    }
    Puts(" vector (");
    fault_put_hex(Puts, fw_fault_record.vector, 4);
    Puts(")");
    for (i = 0; i < sizeof(registers) / sizeof(registers[0]); i++) {
        Puts(registers[i].name);
        fault_put_hex(Puts, registers[i].value, 16);
    }
    /*
     * PSR.ic was 0: only ISR belongs to this fault, and not even ISR for a
     * Data Nested TLB fault (SDM Vol. 2 5.5).
     */
    if (nested_tlb || (fw_fault_record.isr & ISR_NI) != 0) {
        Puts("\nPSR.ic was 0: iip to iha are not from this fault");
        Puts(nested_tlb ? "." : ", except isr.");
    }
    Puts("\nThe processor stops.\n");
}

/* From fw_fault_entry, in physical mode, once. */
void fw_fault_report(void)
{
    fault_print(uart_puts);
    /*
     * The display comes last: a second fault stops the processor at once.
     * It is the operating system's after ExitBootServices.
     */
    if (mSystemTable.ConOut != NULL) {
        fault_print(text_puts);
    }
}
