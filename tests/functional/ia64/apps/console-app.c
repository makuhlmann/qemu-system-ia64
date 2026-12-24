/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The text console: what ConOut sends to the serial terminal, which the test
 * script compares, and the cursor of its mode (EFI 1.10 Table 10-3).
 */
#include "ia64-test.h"

static IA64_TEST_CONTEXT mTest;
static EFI_SIMPLE_TEXT_OUT_PROTOCOL *mOut;
static EFI_STATUS mFirstError;

static VOID note(EFI_STATUS Status)
{
    if (mFirstError == EFI_SUCCESS) {
        mFirstError = Status;
    }
}

#define SHOW(Name, Call)                        \
    do {                                        \
        ia64_test_write(&mTest, "<" Name ":");  \
        note(Call);                             \
        ia64_test_write(&mTest, ":>\n");        \
    } while (0)

static BOOLEAN cursor_is(INT32 Column, INT32 Row)
{
    INT32 column = mOut->Mode->CursorColumn;
    INT32 row = mOut->Mode->CursorRow;

    note(mOut->SetCursorPosition(mOut, 0, 12));
    return column == Column && row == Row;
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    static CHAR16 line_feed[] = { 'a', '\n', 'b', 0 };
    static CHAR16 letter[] = { 'X', 0 };
    static CHAR16 box[] = {
        0x250c, 0x2500, 0x252c, 0x2500, 0x2510, 0x2502, 0x2524, ' ',
        0x2554, 0x2550, 0x2566, 0x2550, 0x2557, 0x2551, 0x2563, ' ',
        0x2559, 0x2500, 0x2568, 0x2500, 0x255c, 0
    };
    static CHAR16 arrows[] = {
        0x2191, 0x2193, 0x2190, 0x2192, ' ',
        0x25b2, 0x25bc, 0x25c4, 0x25ba, ' ', 0x2588, 0x2591, 0
    };
    /* The last four: a program cannot send a control sequence of its own. */
    static CHAR16 not_ascii[] = {
        0x00e4, 0x2593, 0x4e00, 0x001b, '[', '7', 'm', 0
    };
    BOOLEAN line_feed_ok;
    BOOLEAN full_line_ok;
    BOOLEAN last_row_ok;

    (void)ImageHandle;
    mTest.SystemTable = SystemTable;
    mTest.Suite = "console";
    mOut = SystemTable->ConOut;

    SHOW("position", mOut->SetCursorPosition(mOut, 10, 5));
    SHOW("position-last", mOut->SetCursorPosition(mOut, 79, 24));
    SHOW("attribute-yellow", mOut->SetAttribute(mOut, 0x0e));
    SHOW("attribute-white-on-blue", mOut->SetAttribute(mOut, 0x1f));
    SHOW("attribute-black-on-grey", mOut->SetAttribute(mOut, 0x70));
    SHOW("attribute-normal", mOut->SetAttribute(mOut, 0x07));
    SHOW("clear", mOut->ClearScreen(mOut));
    SHOW("set-mode", mOut->SetMode(mOut, 0));
    SHOW("reset", mOut->Reset(mOut, 0));
    SHOW("cursor", mOut->EnableCursor(mOut, 1));
    SHOW("line-feed", mOut->OutputString(mOut, line_feed));
    SHOW("box", mOut->OutputString(mOut, box));
    SHOW("arrows-and-blocks", mOut->OutputString(mOut, arrows));
    ia64_test_write(&mTest, "<not-ascii:");
    if (mOut->OutputString(mOut, not_ascii) != EFI_WARN_UNKNOWN_GLYPH) {
        note(EFI_DEVICE_ERROR);
    }
    ia64_test_write(&mTest, ":>\n");

    note(mOut->SetCursorPosition(mOut, 10, 5));
    note(mOut->OutputString(mOut, line_feed));
    line_feed_ok = cursor_is(12, 6);
    note(mOut->SetCursorPosition(mOut, 79, 5));
    note(mOut->OutputString(mOut, letter));
    full_line_ok = cursor_is(0, 6);
    note(mOut->SetCursorPosition(mOut, 10, 24));
    note(mOut->OutputString(mOut, line_feed));
    last_row_ok = cursor_is(12, 24);
    note(mOut->ClearScreen(mOut));
    ia64_test_write(&mTest, "\n");

    ia64_test_check(&mTest, "position-after-line-feed", line_feed_ok,
                    EFI_DEVICE_ERROR, "column");
    ia64_test_check(&mTest, "position-after-full-line", full_line_ok,
                    EFI_DEVICE_ERROR, "wrap");
    ia64_test_check(&mTest, "position-on-last-row", last_row_ok,
                    EFI_DEVICE_ERROR, "scroll");
    ia64_test_check(&mTest, "status", mFirstError == EFI_SUCCESS,
                    mFirstError, "conout-status");
    ia64_test_done(&mTest);
    return EFI_SUCCESS;
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
