/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Takes one fault that the firmware does not handle, and says before where.
 * The test script sends the key that names the fault.
 */
#include "ia64-test.h"

extern VOID take_break(VOID);
extern VOID take_translated(VOID);
extern VOID take_nested(VOID);
extern const UINT8 break_site[];
extern const UINT8 translated_site[];
extern const UINT8 nested_site[];

__asm__(
".text\n"
".align 16\n"
".global take_break, break_site\n"
".proc take_break\n"
"take_break:\n"
"break_site:\n"
"    break.m 0x1abcd\n"
"    ;;\n"
".endp take_break\n"

/*
 * As an OS loader that has translations on and still the firmware's IVT.  No
 * processor implements the physical address of an identity translation (SAL
 * 3.3.1) for the load or the stack.
 */
".align 16\n"
".global take_translated, translated_site\n"
".proc take_translated\n"
"take_translated:\n"
"    rsm psr.i | psr.ic\n"
"    ;;\n"
"    srlz.d\n"
"    movl r14 = 0x4000000\n"
"    ;;\n"
"    mov cr.ifa = r14\n"
"    adds r15 = 24 << 2, r0\n"          /* 16 MB */
"    adds r9 = 1, r0\n"
"    ;;\n"
"    mov cr.itir = r15\n"
"    movl r10 = 0x4000661\n"
"    ;;\n"
"    itr.i itr[r9] = r10\n"
"    ;;\n"
"    srlz.i\n"
"    movl r14 = translated_site\n"
"    ;;\n"
"    mov cr.iip = r14\n"
/* PSR.ic, dt, rt, it and bn */
"    movl r15 = (1 << 13) | (1 << 17) | (1 << 27) | (1 << 36) | (1 << 44)\n"
"    ;;\n"
"    mov cr.ipsr = r15\n"
"    mov cr.ifs = r0\n"
"    movl r14 = 0x3ffc000000001238\n"
"    ;;\n"
"    movl sp = 0x3ffc000000abcde0\n"
"    ;;\n"
"    rfi\n"
"    ;;\n"
"translated_site:\n"
"    ld8 r15 = [r14]\n"
"    ;;\n"
".endp take_translated\n"

/* The processor records no address: b0 is all there is. */
".align 16\n"
".global take_nested, nested_site\n"
".proc take_nested\n"
"take_nested:\n"
"    rsm psr.i | psr.ic\n"
"    ;;\n"
"    srlz.d\n"
"    ;;\n"
".align 16\n"
"nested_site:\n"
"    data8 6, 0\n"                      /* a reserved template */
".endp take_nested\n");

static EFI_STATUS exit_boot_services(EFI_HANDLE ImageHandle,
                                     EFI_BOOT_SERVICES *BootServices)
{
    static UINT8 map[0x10000] __attribute__((aligned(8)));
    UINTN size = sizeof(map);
    UINTN key;
    UINTN descriptor_size;
    UINT32 version;
    EFI_STATUS status = BootServices->GetMemoryMap(
        &size, (EFI_MEMORY_DESCRIPTOR *)map, &key, &descriptor_size, &version);

    return status == EFI_SUCCESS ?
           BootServices->ExitBootServices(ImageHandle, key) : status;
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    IA64_TEST_CONTEXT context = { SystemTable, "fault", 0, 0, 0 };
    const UINT8 *site;
    EFI_INPUT_KEY key;
    EFI_STATUS status = EFI_SUCCESS;

    ia64_test_write(&context, "Which fault?\n");
    while (SystemTable->ConIn->ReadKeyStroke(SystemTable->ConIn, &key) !=
           EFI_SUCCESS) {
        (void)SystemTable->BootServices->Stall(1000U);
    }
    site = key.UnicodeChar == 't' ? translated_site :
           key.UnicodeChar == 'n' ? nested_site : break_site;
    ia64_test_write(&context, "site=");
    ia64_test_hex(&context, (UINT64)(UINTN)site);
    ia64_test_write(&context, "\n");
    if (key.UnicodeChar == 't') {
        take_translated();
    } else if (key.UnicodeChar == 'n') {
        take_nested();
    } else {
        if (key.UnicodeChar == 'x') {
            status = exit_boot_services(ImageHandle,
                                        SystemTable->BootServices);
        }
        if (status == EFI_SUCCESS) {
            take_break();
        }
    }
    return EFI_DEVICE_ERROR;
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
