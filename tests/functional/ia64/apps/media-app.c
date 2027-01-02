/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Changes of the medium in a removable device (EFI 1.10 11.6).  The app runs
 * from the MBR partition of a CD.  At each "ready" case the test changes the
 * disc and then sends a key.  The last block of a disc holds its number; the
 * third disc has a block that the drive cannot read, two blocks before it.
 */

#include "ia64-test.h"

#define DISC_BLOCK_SIZE 2048U

static UINT8 block_io_guid[16] = IA64_GUID_BLOCK_IO;
static UINT8 loaded_image_guid[16] = IA64_GUID_LOADED_IMAGE;
static UINT8 sector[DISC_BLOCK_SIZE] __attribute__((aligned(8)));

static EFI_BLOCK_IO_PROTOCOL *find_drive(EFI_BOOT_SERVICES *BootServices)
{
    EFI_BLOCK_IO_PROTOCOL *found = NULL;
    EFI_HANDLE *handles = NULL;
    UINTN count = 0;
    UINTN i;

    if (BootServices->LocateHandleBuffer(EFI_LOCATE_BY_PROTOCOL,
                                         block_io_guid, NULL, &count,
                                         &handles) != EFI_SUCCESS) {
        return NULL;
    }
    for (i = 0; i < count && found == NULL; i++) {
        EFI_BLOCK_IO_PROTOCOL *block;

        if (BootServices->HandleProtocol(handles[i], block_io_guid,
                                         (VOID **)&block) == EFI_SUCCESS &&
            block->Media->RemovableMedia && !block->Media->LogicalPartition &&
            block->Media->MediaPresent &&
            block->Media->BlockSize == DISC_BLOCK_SIZE) {
            found = block;
        }
    }
    (void)BootServices->FreePool(handles);
    return found;
}

/* The number of the disc, or 0 with the status of the read. */
static UINT8 disc_number(EFI_BLOCK_IO_PROTOCOL *Drive, UINT32 MediaId,
                         EFI_STATUS *Status)
{
    sector[0] = 0;
    *Status = Drive->ReadBlocks(Drive, MediaId, Drive->Media->LastBlock,
                                sizeof(sector), sector);
    return *Status == EFI_SUCCESS ? sector[0] : 0;
}

static VOID wait_for_test(IA64_TEST_CONTEXT *Context, const char *Case)
{
    EFI_SYSTEM_TABLE *st = Context->SystemTable;
    EFI_INPUT_KEY key;
    UINTN index;

    while (st->ConIn->ReadKeyStroke(st->ConIn, &key) == EFI_SUCCESS) {
    }
    ia64_test_pass(Context, Case);
    (void)st->BootServices->WaitForEvent(1, &st->ConIn->WaitForKey, &index);
    (void)st->ConIn->ReadKeyStroke(st->ConIn, &key);
    /* The firmware asks the drive at most every 100 ms before a cached read. */
    (void)st->BootServices->Stall(200000U);
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    IA64_TEST_CONTEXT context = {
        .SystemTable = SystemTable,
        .Suite = "media",
        .Passed = 0,
        .Failed = 0,
        .DirectUart = 0,
    };
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    EFI_LOADED_IMAGE_PROTOCOL *loaded = NULL;
    EFI_BLOCK_IO_PROTOCOL *partition = NULL;
    EFI_BLOCK_IO_PROTOCOL *drive = find_drive(bs);
    EFI_STATUS status;
    UINT32 old_id;
    UINT32 partition_id;
    UINT64 last;
    UINT8 number;
    UINTN i;

    status = bs->HandleProtocol(ImageHandle, loaded_image_guid,
                                (VOID **)&loaded);
    if (status == EFI_SUCCESS) {
        status = bs->HandleProtocol(loaded->DeviceHandle, block_io_guid,
                                    (VOID **)&partition);
    }
    ia64_test_check(&context, "drive-and-partition",
                    status == EFI_SUCCESS && drive != NULL &&
                        partition->Media->LogicalPartition,
                    status, "block-io");
    if (status != EFI_SUCCESS || drive == NULL) {
        ia64_test_done(&context);
        return EFI_NOT_FOUND;
    }

    old_id = drive->Media->MediaId;
    partition_id = partition->Media->MediaId;
    last = drive->Media->LastBlock;
    number = disc_number(drive, old_id, &status);
    ia64_test_check(&context, "first-disc", number == '1', status, "number");

    wait_for_test(&context, "ready-change");
    /* The drive can report no medium first, but never the old data. */
    for (i = 0; i < 4U; i++) {
        number = disc_number(drive, old_id, &status);
        if (status != EFI_NO_MEDIA) {
            break;
        }
    }
    ia64_test_check(&context, "old-id-refused",
                    status == EFI_MEDIA_CHANGED &&
                        drive->Media->MediaId != old_id &&
                        drive->Media->LastBlock == last,
                    status, "media-changed");
    number = disc_number(drive, drive->Media->MediaId, &status);
    ia64_test_check(&context, "second-disc", number == '2', status, "number");

    status = partition->ReadBlocks(partition, partition_id, 0,
                                   partition->Media->BlockSize, sector);
    ia64_test_check(&context, "partition-old-id-refused",
                    status == EFI_MEDIA_CHANGED &&
                        partition->Media->MediaId == drive->Media->MediaId,
                    status, "media-changed");
    status = partition->ReadBlocks(partition, partition->Media->MediaId, 0,
                                   partition->Media->BlockSize, sector);
    ia64_test_check(&context, "partition-new-id", status == EFI_SUCCESS,
                    status, "read");

    old_id = drive->Media->MediaId;
    status = drive->Reset(drive, 0);
    ia64_test_check(&context, "reset-same-disc",
                    status == EFI_SUCCESS && drive->Media->MediaPresent &&
                        drive->Media->MediaId == old_id,
                    status, "media-id");

    wait_for_test(&context, "ready-reset");
    status = drive->Reset(drive, 0);
    ia64_test_check(&context, "reset-new-disc",
                    status == EFI_SUCCESS && drive->Media->MediaPresent &&
                        drive->Media->MediaId != old_id,
                    status, "media-id");
    old_id = drive->Media->MediaId;
    number = disc_number(drive, old_id, &status);
    ia64_test_check(&context, "third-disc", number == '3', status, "number");
    status = drive->ReadBlocks(drive, old_id, last - 2U, sizeof(sector),
                               sector);
    ia64_test_check(&context, "read-error-keeps-id",
                    status == EFI_DEVICE_ERROR &&
                        drive->Media->MediaId == old_id,
                    status, "device-error");
    number = disc_number(drive, old_id, &status);
    ia64_test_check(&context, "read-after-error", number == '3', status,
                    "number");

    wait_for_test(&context, "ready-eject");
    status = drive->FlushBlocks(drive);
    number = disc_number(drive, old_id, &status);
    ia64_test_check(&context, "ejected",
                    status == EFI_NO_MEDIA && !drive->Media->MediaPresent,
                    status, "no-media");

    ia64_test_done(&context);
    return context.Failed == 0 ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
