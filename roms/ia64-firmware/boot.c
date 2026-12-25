/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Boot policy: BootOrder/Boot#### evaluation, BootCurrent maintenance,
 * the disk fallback boot, and the boot-shell console services.
 */

#include "fw-base.h"
#include "fw-services.h"
#include "fw-boot-shell.h"
#include "fw-storage.h"
#include "fw-fs.h"

/* --- Updated boot path using FAT + Block I/O ----------------------------- */

void fw_boot_option_name(UINT16 Option, CHAR16 Name[9])
{
    static const CHAR16 hex[] = {
        '0', '1', '2', '3', '4', '5', '6', '7',
        '8', '9', 'A', 'B', 'C', 'D', 'E', 'F',
    };

    Name[0] = 'B';
    Name[1] = 'o';
    Name[2] = 'o';
    Name[3] = 't';
    Name[4] = hex[(Option >> 12) & 0xf];
    Name[5] = hex[(Option >> 8) & 0xf];
    Name[6] = hex[(Option >> 4) & 0xf];
    Name[7] = hex[Option & 0xf];
    Name[8] = 0;
}

UINTN fw_load_option_description_size(const UINT8 *Option,
                                      UINTN OptionSize)
{
    UINTN offset = sizeof(UINT32) + sizeof(UINT16);

    while (offset + sizeof(CHAR16) <= OptionSize) {
        CHAR16 ch;

        fw_copy_mem(&ch, (VOID *)(Option + offset), sizeof(ch));
        offset += sizeof(ch);
        if (ch == 0) {
            return offset - (sizeof(UINT32) + sizeof(UINT16));
        }
    }
    return 0;
}

static EFI_STATUS fw_set_boot_current(UINT16 OptionNumber)
{
    static CHAR16 name[] = {
        'B', 'o', 'o', 't', 'C', 'u', 'r', 'r', 'e', 'n', 't', 0
    };

    return rs_set_variable(name, (void *)mEfiGlobalVariableGuid,
                           EFI_VARIABLE_BOOTSERVICE_ACCESS |
                           EFI_VARIABLE_RUNTIME_ACCESS,
                           sizeof(OptionNumber), &OptionNumber);
}

static void fw_clear_boot_current(void)
{
    static CHAR16 name[] = {
        'B', 'o', 'o', 't', 'C', 'u', 'r', 'r', 'e', 'n', 't', 0
    };

    (void)rs_set_variable(name, (void *)mEfiGlobalVariableGuid, 0, 0, NULL);
}

/*
 * The firmware's own "Removable Media Boot" option names the boot device by a
 * fixed-shape path -- a SCSI or ATAPI node, then a CD-ROM node, then the
 * file -- and LoadImage resolves it only when the boot Block I/O handle's path
 * is a prefix of it and that handle carries the file system.  On a
 * partitioned disk the file system is on a partition handle, and an AHCI
 * handle's path has a SATA node, so there LoadImage finds nothing.  EFI 1.10
 * 3.4.1.1 has the firmware find the file system on the removable device, so
 * look for the option's file on each file system of the boot device.
 */
static BOOLEAN fw_is_removable_media_path(const FW_DEVICE_PATH_NODE *FilePath,
                                          UINTN Size)
{
    const UINT8 *a = (const UINT8 *)FilePath;
    const UINT8 *b = (const UINT8 *)&mOpticalSetupLoaderDevicePath;
    UINTN i;

    if (Size != sizeof(mOpticalSetupLoaderDevicePath)) {
        return 0;
    }
    for (i = 0; i < Size; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

static EFI_STATUS fw_load_removable_media_image(FW_DEVICE_PATH_NODE *FilePath,
                                                EFI_HANDLE *Image)
{
    static UINT8 full_path[256];
    FW_DEVICE_PATH_NODE *file_node;
    EFI_HANDLE volume;
    EFI_STATUS st = EFI_NOT_FOUND;
    UINTN i;

    file_node = (FW_DEVICE_PATH_NODE *)fw_loaded_image_file_path(FilePath);
    if (file_node == NULL || file_node->Type != 0x04 ||
        file_node->SubType != 0x04) {
        return EFI_NOT_FOUND;
    }
    for (i = 0; (volume = fw_boot_media_file_system(i)) != NULL; i++) {
        if (fw_build_file_device_path(volume, file_node, full_path,
                                      sizeof(full_path)) != EFI_SUCCESS) {
            continue;
        }
        st = mBootServices.LoadImage(1, mImageHandle, full_path,
                                     NULL, 0, Image);
        if (st == EFI_SUCCESS) {
            break;
        }
    }
    return st;
}

static EFI_STATUS fw_load_default_file_from(EFI_HANDLE Volume,
                                            EFI_HANDLE *Image)
{
    static UINT8 full_path[256];
    EFI_STATUS st;

    st = fw_build_file_device_path(
        Volume, (FW_DEVICE_PATH_NODE *)&mBootFullDevicePath.FileHeader,
        full_path, sizeof(full_path));
    if (st != EFI_SUCCESS) {
        return st;
    }
    return mBootServices.LoadImage(1, mImageHandle, full_path, NULL, 0, Image);
}

/*
 * An option that ends at a device boots the default file of its file system,
 * \EFI\BOOT\BOOTIA64.EFI (EFI 1.10 3.1, 3.4.1.1).  The path can end at the
 * file system or at the device that holds its partition: the rx2600's own
 * "Internal Bootable DVD" is Acpi()/Pci()/Ata().
 */
static EFI_STATUS fw_load_device_default_image(FW_DEVICE_PATH_NODE *FilePath,
                                               EFI_HANDLE *Image)
{
    const FW_DEVICE_PATH_NODE *file_node =
        (const FW_DEVICE_PATH_NODE *)fw_loaded_image_file_path(FilePath);
    VOID *rest = FilePath;
    EFI_HANDLE volume = NULL;
    EFI_HANDLE *handles = NULL;
    UINTN count = 0;
    UINTN i;
    EFI_STATUS st = EFI_NOT_FOUND;

    if (file_node == NULL ||
        (file_node->Type == 0x04 && file_node->SubType == 0x04)) {
        return EFI_NOT_FOUND;
    }
    if (fw_locate_device_path((void *)mSimpleFileSystemProtocolGuid, &rest,
                              &volume) == EFI_SUCCESS &&
        fw_device_path_size(rest) == sizeof(FW_DEVICE_PATH_NODE)) {
        st = fw_load_default_file_from(volume, Image);
        if (st == EFI_SUCCESS) {
            return st;
        }
    }
    if (bs_locate_handle_buffer(EFI_LOCATE_BY_PROTOCOL,
                                (void *)mSimpleFileSystemProtocolGuid, NULL,
                                &count, &handles) != EFI_SUCCESS) {
        return st;
    }
    for (i = 0; i < count && st != EFI_SUCCESS; i++) {
        VOID *path = NULL;

        if (handles[i] != volume &&
            bs_handle_protocol(handles[i], (void *)mDevicePathProtocolGuid,
                               &path) == EFI_SUCCESS &&
            fw_device_path_prefix_length(FilePath, path) != 0) {
            st = fw_load_default_file_from(handles[i], Image);
        }
    }
    (void)bs_free_pool(handles);
    return st;
}

/* Every boot image starts with a watchdog of five minutes (EFI 1.10 3.1). */
static EFI_STATUS fw_start_boot_image(EFI_HANDLE Image)
{
    EFI_STATUS st;

    (void)mBootServices.SetWatchdogTimer(300, 0, 0, NULL);
    mSalLoaderHandoffPending = 1;
    st = mBootServices.StartImage(Image, NULL, NULL);
    mSalLoaderHandoffPending = 0;
    (void)mBootServices.SetWatchdogTimer(0, 0, 0, NULL);
    return st;
}

static EFI_STATUS boot_image_from_load_option(UINT16 OptionNumber,
                                              const UINT8 *Option,
                                              UINTN OptionSize)
{
    UINT32 attributes;
    UINT16 file_path_list_length;
    UINTN description_size;
    UINTN file_path_offset;
    UINTN optional_data_offset;
    UINTN file_path_size;
    FW_DEVICE_PATH_NODE *file_path;
    VOID *optional_data;
    VOID *load_options = NULL;
    EFI_HANDLE image = NULL;
    EFI_STATUS st;

    if (Option == NULL ||
        OptionSize < sizeof(UINT32) + sizeof(UINT16) + sizeof(CHAR16)) {
        return EFI_LOAD_ERROR;
    }

    fw_copy_mem(&attributes, (VOID *)Option, sizeof(attributes));
    fw_copy_mem(&file_path_list_length,
                (VOID *)(Option + sizeof(UINT32)),
                sizeof(file_path_list_length));
    if ((attributes & 0x00000001U) == 0) {
        return EFI_NOT_FOUND;
    }

    description_size = fw_load_option_description_size(Option, OptionSize);
    if (description_size == 0) {
        return EFI_LOAD_ERROR;
    }
    file_path_offset = sizeof(UINT32) + sizeof(UINT16) + description_size;
    optional_data_offset = file_path_offset + file_path_list_length;
    if (file_path_list_length < sizeof(FW_DEVICE_PATH_NODE) ||
        optional_data_offset > OptionSize) {
        return EFI_LOAD_ERROR;
    }

    file_path = (FW_DEVICE_PATH_NODE *)(VOID *)(Option + file_path_offset);
    /* The first path of the list names the image (EFI 1.10 3.1). */
    file_path_size = fw_device_path_size(file_path);
    if (file_path_size == 0 || file_path_size > file_path_list_length) {
        return EFI_LOAD_ERROR;
    }

    uart_puts("Boot Manager:        trying Boot");
    uart_put_hex64(OptionNumber);
    uart_puts("\r\n");

    /* The built-in EFI shell is a Boot#### whose file path is a lone
     * HW_VENDOR node with our shell GUID (mirroring the sample's
     * "EFI Shell [Built-in]" entry).  It has no image to load — hand off
     * to the interactive shell directly. */
    if (fw_device_path_is_internal_shell(file_path)) {
        (void)fw_set_boot_current(OptionNumber);
        fw_boot_shell_run();
        return EFI_SUCCESS;
    }

    st = mBootServices.LoadImage(1, mImageHandle, file_path,
                                 NULL, 0, &image);
    if (st == EFI_NOT_FOUND &&
        fw_is_removable_media_path(file_path, file_path_size)) {
        st = fw_load_removable_media_image(file_path, &image);
    }
    if (st != EFI_SUCCESS && image == NULL) {
        EFI_STATUS default_st = fw_load_device_default_image(file_path, &image);

        st = default_st != EFI_NOT_FOUND ? default_st : st;
    }
    if (st != EFI_SUCCESS) {
        return st;
    }

    if (optional_data_offset < OptionSize) {
        optional_data = (VOID *)(Option + optional_data_offset);
        st = fw_copy_loaded_image_load_options(
            image, optional_data, (UINT32)(OptionSize - optional_data_offset),
            &load_options);
        if (st != EFI_SUCCESS) {
            (void)mBootServices.UnloadImage(image);
            return st;
        }
    }

    st = fw_set_boot_current(OptionNumber);
    if (st != EFI_SUCCESS) {
        if (load_options != NULL) {
            (void)fw_release_loaded_image_load_options(image, load_options);
        }
        (void)mBootServices.UnloadImage(image);
        return st;
    }

    st = fw_start_boot_image(image);

    uart_puts("Boot Manager:        StartImage returned status=0x");
    uart_put_hex64(st);
    uart_puts("\r\n");

    if (!mBootServicesExited) {
        if (st != EFI_SUCCESS) {
            fw_clear_boot_current();
        }
        if (load_options != NULL) {
            (void)fw_release_loaded_image_load_options(image, load_options);
        }
        (void)mBootServices.UnloadImage(image);
    }
    return st;
}

/*
 * A UINT16 global variable (Timeout, BootNext) that is longer counts as its
 * first UINT16, as the EFI 1.10 boot manager keeps one unit of it
 * (BmVarCleanup); OpenVMS V8.4 U700's BOOT_OPTIONS writes Timeout as 4 bytes.
 */
EFI_STATUS fw_get_global_uint16(CHAR16 *Name, UINT32 *Attributes,
                                UINT16 *Value)
{
    static UINT8 data[NVRAM_VAR_DATA_MAX];
    UINTN size = sizeof(data);
    EFI_STATUS st;

    st = rs_get_variable(Name, (void *)mEfiGlobalVariableGuid, Attributes,
                         &size, data);
    if (st != EFI_SUCCESS) {
        return st;
    }
    if (size < sizeof(UINT16)) {
        return EFI_BAD_BUFFER_SIZE;
    }
    *Value = (UINT16)(data[0] | ((UINT16)data[1] << 8));
    return EFI_SUCCESS;
}

/*
 * Order holds FW_BOOT_ORDER_MAX entries, the largest BootOrder the store
 * accepts.  An odd last byte is dropped, as the EFI 1.10 boot manager rounds
 * BootOrder down to whole entries (BmVarCleanup).
 */
EFI_STATUS fw_get_boot_order(UINT16 *Order, UINTN *Count, UINT32 *Attributes)
{
    static CHAR16 name[] = {
        'B', 'o', 'o', 't', 'O', 'r', 'd', 'e', 'r', 0
    };
    UINTN size = FW_BOOT_ORDER_MAX * sizeof(UINT16);
    EFI_STATUS st;

    *Count = 0;
    st = rs_get_variable(name, (void *)mEfiGlobalVariableGuid, Attributes,
                         &size, Order);
    if (st == EFI_SUCCESS) {
        *Count = size / sizeof(UINT16);
    }
    return st;
}

EFI_STATUS fw_boot_image_from_boot_option(UINT16 OptionNumber)
{
    /* Do not retain a large firmware stack frame across StartImage(). */
    static UINT8 option[NVRAM_VAR_DATA_MAX];
    CHAR16 name[9];
    UINTN option_size = sizeof(option);
    UINT32 attributes = 0;
    EFI_STATUS st;

    fw_boot_option_name(OptionNumber, name);
    st = rs_get_variable(name, (void *)mEfiGlobalVariableGuid,
                         &attributes, &option_size, option);
    if (st != EFI_SUCCESS) {
        return st;
    }
    if ((attributes & EFI_VARIABLE_BOOTSERVICE_ACCESS) == 0) {
        return EFI_LOAD_ERROR;
    }
    return boot_image_from_load_option(OptionNumber, option, option_size);
}

/*
 * BootNext names the option for this boot only.  Delete it, then boot that
 * option; the boot manager does this before the BootOrder list and before
 * the menu, whatever the Timeout (as the EFI 1.10 sample boot manager does).
 * EFI_NOT_FOUND: BootNext is not set.
 */
static EFI_STATUS __attribute__((noinline)) fw_boot_next_option(void)
{
    static CHAR16 boot_next_name[] = {
        'B', 'o', 'o', 't', 'N', 'e', 'x', 't', 0
    };
    UINT16 boot_next = 0;
    UINT32 attributes = 0;

    if (fw_get_global_uint16(boot_next_name, &attributes, &boot_next) !=
            EFI_SUCCESS ||
        (attributes & EFI_VARIABLE_BOOTSERVICE_ACCESS) == 0) {
        return EFI_NOT_FOUND;
    }
    /* A one-shot request is consumed before it is used. */
    (void)rs_set_variable(boot_next_name, (void *)mEfiGlobalVariableGuid,
                          0, 0, NULL);
    (void)fw_console_clear();
    return fw_boot_image_from_boot_option(boot_next);
}

/* Keep address-taken buffers in a bounded IA-64 register-stack frame. */
EFI_STATUS __attribute__((noinline)) boot_image_from_boot_order(void)
{
    static UINT16 order[FW_BOOT_ORDER_MAX];
    UINTN count = 0;
    UINT32 attributes = 0;
    EFI_STATUS st;
    EFI_STATUS last;
    UINTN i;

    last = fw_boot_next_option();
    if (last == EFI_SUCCESS || mBootServicesExited) {
        return last;
    }

    st = fw_get_boot_order(order, &count, &attributes);
    if (st != EFI_SUCCESS) {
        return st;
    }
    if ((attributes & EFI_VARIABLE_BOOTSERVICE_ACCESS) == 0) {
        return EFI_LOAD_ERROR;
    }

    for (i = 0; i < count; i++) {
        last = fw_boot_image_from_boot_option(order[i]);
        if (last == EFI_SUCCESS || mBootServicesExited) {
            return last;
        }
    }
    return last;
}

/*
 * The boot device's FAT holds no boot file: search every disk's volumes as
 * "Removable Media Boot" does, for a BootOrder whose options all failed.
 */
static EFI_STATUS boot_image_from_any_disk(void)
{
    EFI_HANDLE image = NULL;
    EFI_STATUS st;

    st = fw_load_removable_media_image(
        (FW_DEVICE_PATH_NODE *)&mOpticalSetupLoaderDevicePath, &image);
    if (st != EFI_SUCCESS) {
        return st;
    }
    uart_puts("Block I/O: BOOTIA64.EFI loaded from another volume\r\n");
    st = fw_start_boot_image(image);
    uart_puts("Block I/O: StartImage returned\r\n");
    if (!mBootServicesExited) {
        (void)mBootServices.UnloadImage(image);
    }
    return st;
}

EFI_STATUS __attribute__((noinline)) boot_image_from_disk(void)
{
    static CHAR16 boot_path[] = {
        '\\', 'E', 'F', 'I', '\\', 'B', 'O', 'O', 'T', '\\',
        'B', 'O', 'O', 'T', 'I', 'A', '6', '4', '.', 'E', 'F', 'I', 0
    };
    static UINT8 full_path[256];
    VOID *file_buf = NULL;
    UINT32 file_size = 0;
    EFI_HANDLE image = NULL;
    EFI_STATUS st;

    uart_puts("Block I/O: locating \\EFI\\BOOT\\BOOTIA64.EFI...\r\n");
    /*
     * The file is staged in a tracked allocation, which keeps it out of the
     * conventional memory that LoadImage() places the loaded image in.  A
     * short read is the cluster chain ending before the entry's size; the PE
     * loader checks the image against what was read (as LoadImage from a file
     * system does).
     */
    st = fw_default_fat_load_file(boot_path, &file_buf, &file_size);
    if (st == EFI_NOT_FOUND) {
        uart_puts("Block I/O: BOOTIA64.EFI not found\r\n");
        return boot_image_from_any_disk();
    }
    if (st != EFI_SUCCESS) {
        uart_puts("Block I/O: BOOTIA64.EFI read failed\r\n");
        return st;
    }
    if (file_size == 0) {
        uart_puts("Block I/O: BOOTIA64.EFI is empty\r\n");
        if (file_buf != NULL) {
            (void)bs_free_pool(file_buf);
        }
        return EFI_LOAD_ERROR;
    }

    uart_puts("Block I/O: BOOTIA64.EFI loaded\r\n");

    if (mDefaultFatVolume == NULL || !mDefaultFatVolume->valid) {
        (void)bs_free_pool(file_buf);
        return EFI_NOT_FOUND;
    }
    st = fw_build_file_device_path(
        mDefaultFatVolume->handle,
        (FW_DEVICE_PATH_NODE *)&mBootFullDevicePath.FileHeader,
        full_path, sizeof(full_path));
    if (st != EFI_SUCCESS) {
        (void)bs_free_pool(file_buf);
        return st;
    }
    st = mBootServices.LoadImage(1, mImageHandle, full_path,
                                 file_buf, file_size, &image);
    (void)bs_free_pool(file_buf);
    if (st != EFI_SUCCESS) {
        uart_puts("Block I/O: LoadImage failed\r\n");
        return st;
    }

    /* Generic optical boot: launch with empty load options (OS-agnostic). */
    st = fw_start_boot_image(image);
    uart_puts("Block I/O: StartImage returned\r\n");
    if (!mBootServicesExited) {
        (void)mBootServices.UnloadImage(image);
    }
    return st;
}

/* --- Interactive boot menu ------------------------------------------------ */

/*
 * A keyboard-navigable boot manager, in the spirit of the Intel EFI sample's
 * bootmgr: it lists the active Boot#### options in BootOrder order plus the
 * built-in EFI Shell and Boot Maintenance actions, honours the EFI Timeout
 * variable with a visible countdown that auto-boots the highlighted default,
 * and hands a chosen option to the existing boot engine
 * (fw_boot_image_from_boot_option).  Built entirely on SimpleTextOut cursor/
 * attribute control and SimpleTextIn ReadKeyStroke -- no new platform service.
 */

/* Every Boot#### the store can hold (32 variables), the firmware's own two
 * and the two menu actions. */
#define FW_MENU_MAX          64U
#define FW_MENU_DESC_MAX     58U

#define FW_MENU_ATTR_NORMAL   0x07U  /* light grey on black           */
#define FW_MENU_ATTR_SELECTED 0x70U  /* black on light grey (reverse) */
#define FW_MENU_ATTR_HEADER   0x0eU  /* yellow on black (emphasis)    */

#define FW_MENU_KIND_BOOT   0U
#define FW_MENU_KIND_MAINT  2U

typedef struct {
    UINT16 Option;
    UINT8  Kind;
    CHAR16 Desc[FW_MENU_DESC_MAX + 1U];
} FW_MENU_ENTRY;

static void fw_boot_maint_run(void);

static void fw_menu_attr(UINTN Attr)
{
    (void)mConOutProto.SetAttribute(&mConOutProto, Attr);
}

static void fw_menu_at(UINTN Col, UINTN Row)
{
    (void)mConOutProto.SetCursorPosition(&mConOutProto, Col, Row);
}

static void fw_menu_put_char16(const CHAR16 *Str)
{
    (void)mConOutProto.OutputString(&mConOutProto, (CHAR16 *)Str);
}

/* At most Max characters of Str: long file names are cut at the field. */
static void fw_menu_put_char16_max(const CHAR16 *Str, UINTN Max)
{
    CHAR16 chunk[17];
    UINTN done = 0;

    while (done < Max && Str[done] != 0) {
        UINTN n = 0;

        while (n < 16U && done < Max && Str[done] != 0) {
            chunk[n++] = Str[done++];
        }
        chunk[n] = 0;
        fw_menu_put_char16(chunk);
    }
}

static void fw_menu_put_uint(UINTN Value)
{
    CHAR8 buf[12];
    UINTN i = sizeof(buf) - 1U;

    buf[i] = 0;
    do {
        buf[--i] = (CHAR8)('0' + (Value % 10U));
        Value /= 10U;
    } while (Value != 0U && i > 0U);
    efi_conout_ascii(&buf[i]);
}

static void fw_menu_copy_desc(const UINT8 *Option, UINTN OptionSize,
                              CHAR16 *Dst)
{
    UINTN off = sizeof(UINT32) + sizeof(UINT16);
    UINTN i = 0;

    while (off + sizeof(CHAR16) <= OptionSize && i < FW_MENU_DESC_MAX) {
        CHAR16 ch;

        fw_copy_mem(&ch, (VOID *)(Option + off), sizeof(ch));
        off += sizeof(ch);
        if (ch == 0) {
            break;
        }
        Dst[i++] = ch;
    }
    Dst[i] = 0;
}

static UINT16 fw_menu_read_timeout(void)
{
    static CHAR16 name[] = { 'T', 'i', 'm', 'e', 'o', 'u', 't', 0 };
    /*
     * With no "Timeout" variable the sample waits for the user indefinitely
     * (0xFFFF) rather than auto-booting: an installed OS writes the variable
     * alongside its Boot#### entry, and a user can always set one, so the
     * wait-forever default only applies to a bare machine with nothing to run.
     * The platform can override that fallback via the firmware-boot-timeout
     * machine property (default 0xFFFF); the functional tests set a short
     * finite value so bare media boots without an interactive menu selection.
     */
    UINT16 timeout = 0;
    UINT32 attr = 0;

    if (fw_get_global_uint16(name, &attr, &timeout) != EFI_SUCCESS) {
        return fw_handoff_boot_timeout();
    }
    return timeout;
}

static UINTN fw_menu_build(FW_MENU_ENTRY *Entries)
{
    static const CHAR16 shell_label[] = {
        'E', 'F', 'I', ' ', 'S', 'h', 'e', 'l', 'l', ' ',
        '[', 'B', 'u', 'i', 'l', 't', '-', 'i', 'n', ']', 0
    };
    static const CHAR16 maint_label[] = {
        'B', 'o', 'o', 't', ' ', 'o', 'p', 't', 'i', 'o', 'n', ' ',
        'm', 'a', 'i', 'n', 't', 'e', 'n', 'a', 'n', 'c', 'e', ' ',
        'm', 'e', 'n', 'u', 0
    };
    static UINT8 option[NVRAM_VAR_DATA_MAX];
    static UINT16 order[FW_BOOT_ORDER_MAX];
    UINTN count = 0;
    UINT32 attr = 0;
    UINTN n = 0;

    if (fw_get_boot_order(order, &count, &attr) == EFI_SUCCESS) {
        UINTN i;

        for (i = 0; i < count && n < FW_MENU_MAX - 2U; i++) {
            CHAR16 name[9];
            UINTN opt_size = sizeof(option);
            UINT32 opt_attr = 0;
            UINT32 load_attr = 0;

            fw_boot_option_name(order[i], name);
            if (rs_get_variable(name, (void *)mEfiGlobalVariableGuid,
                                &opt_attr, &opt_size, option) != EFI_SUCCESS ||
                opt_size < sizeof(UINT32) + sizeof(UINT16)) {
                continue;
            }
            fw_copy_mem(&load_attr, option, sizeof(load_attr));
            if ((load_attr & 0x00000001U) == 0) {
                continue;  /* LOAD_OPTION_ACTIVE clear: not shown */
            }
            Entries[n].Option = order[i];
            Entries[n].Kind = FW_MENU_KIND_BOOT;
            fw_menu_copy_desc(option, opt_size, Entries[n].Desc);
            if (Entries[n].Desc[0] == 0) {
                fw_copy_mem(Entries[n].Desc, name, sizeof(name));
            }
            n++;
        }
    }

    /* The built-in EFI shell is a genuine Boot#### (Boot00FF, provided by the
     * firmware variable table): selecting it runs the normal boot-option engine
     * exactly like the sample, which then hands off to the interactive shell
     * via its vendor-GUID device path. */
    Entries[n].Option = 0x00ffU;
    Entries[n].Kind = FW_MENU_KIND_BOOT;
    fw_copy_mem(Entries[n].Desc, shell_label, sizeof(shell_label));
    n++;
    Entries[n].Kind = FW_MENU_KIND_MAINT;
    fw_copy_mem(Entries[n].Desc, maint_label, sizeof(maint_label));
    n++;
    return n;
}

/* Column at which option rows and the footer text begin. */
#define FW_MENU_COL 4U

/* First option row in a maintenance screen.  The maintenance banner and header
 * each end in "\n\n", so options start two rows below the header (row 5),
 * whereas the boot-manager prompt has no trailing blank line (options at 4). */
#define FW_MAINT_TOP 5U

/* First option row of the boot menu, below its header and prompt. */
#define FW_MENU_TOP 4U

static UINTN fw_menu_screen_rows(void)
{
    UINTN columns = 0;
    UINTN rows = 0;

    if (mConOutProto.QueryMode(&mConOutProto, mConOutMode.Mode, &columns,
                               &rows) != EFI_SUCCESS) {
        return 25U;
    }
    return rows;
}

/*
 * A list longer than its window scrolls by one line when the selection
 * passes the window's top or bottom row, as in the EFI 1.10 sample
 * (Default/display.c TopOfScreen, Maint/menu.c TopOfPage/BottomOfPage).
 * Return the first entry to show.
 */
static UINTN fw_menu_scroll(UINTN Top, UINTN Selected, UINTN Count,
                            UINTN Rows)
{
    if (Count <= Rows) {
        return 0;
    }
    if (Top > Count - Rows) {
        Top = Count - Rows;
    }
    if (Selected < Count) {
        if (Selected < Top) {
            Top = Selected;
        } else if (Selected - Top >= Rows) {
            Top = Selected - Rows + 1U;
        }
    }
    return Top;
}

/* The sample's boot menu lists options down to row ScreenHeight - 8. */
static UINTN fw_menu_boot_rows(void)
{
    return fw_menu_screen_rows() - 8U - FW_MENU_TOP + 1U;
}

/*
 * A maintenance list ends at row ScreenHeight - FooterHeight with a blank
 * row and Pinned action rows, which stay in view while the entries above
 * them scroll (the sample scrolls its actions with the list).  The sample's
 * boot-option screens have FooterHeight 7 (Maint/boot.c); its file and
 * volume lists 2 (Maint/init.c DirMenu, FileSystemMenu), where ours take 3
 * to keep the arrow-key footer on the last row.
 */
#define FW_MAINT_FOOTER_OPTIONS 7U
#define FW_MAINT_FOOTER_FILES   3U

static UINTN fw_maint_list_rows(UINTN Pinned, UINTN FooterHeight)
{
    return fw_menu_screen_rows() - FooterHeight - FW_MAINT_TOP + 1U - 1U -
           Pinned;
}

static UINTN fw_menu_min(UINTN A, UINTN B)
{
    return A < B ? A : B;
}

/* Clear the screen and draw the standard header plus a prompt line. */
static void fw_menu_frame(const CHAR8 *Prompt)
{
    (void)fw_console_clear();
    fw_console_set_cursor_visible(0);
    fw_menu_attr(FW_MENU_ATTR_HEADER);
    fw_menu_at(0, 0);
    efi_conout_ascii("EFI Boot Manager ver 1.10 [1.0]");
    /* The sample leaves the emphasis attribute active, so the prompt line
     * inherits the header's colour -- keep it yellow to match. */
    fw_menu_at(0, 2);
    efi_conout_ascii(Prompt);
    fw_menu_attr(FW_MENU_ATTR_NORMAL);
}

/* The arrow-key help line, drawn at the given row.  The up/down glyphs are
 * written as their Unicode code points; the console's CP437 mapping renders
 * them from the 8x16 font (codes 0x18/0x19). */
static void fw_menu_footer(UINTN Row)
{
    static const CHAR16 up[] = { 0x2191U, 0 };
    static const CHAR16 down[] = { 0x2193U, 0 };

    fw_menu_attr(FW_MENU_ATTR_NORMAL);
    fw_menu_at(FW_MENU_COL, Row);
    efi_conout_ascii("Use ");
    fw_menu_put_char16(up);
    efi_conout_ascii(" and ");
    fw_menu_put_char16(down);
    efi_conout_ascii(" to change option(s). Use Enter to select an option");
}

/* Option rows are drawn as a fixed-width field, matching the sample's %-.64s
 * format: the text is space-padded so the selection is a full-width bar. */
#define FW_MENU_FIELD 64U

/* Emit (FW_MENU_FIELD - Used) trailing spaces to fill the option field. */
static void fw_menu_pad_field(UINTN Used)
{
    static CHAR8 spaces[FW_MENU_FIELD + 1U];

    if (spaces[0] == 0) {
        UINTN i;

        for (i = 0; i < FW_MENU_FIELD; i++) {
            spaces[i] = ' ';
        }
        spaces[FW_MENU_FIELD] = 0;
    }
    if (Used < FW_MENU_FIELD) {
        efi_conout_ascii(spaces + Used);
    }
}

/* Draw one CHAR16 option row at FW_MENU_COL, padded, reverse if selected. */
static void fw_menu_option_row(UINTN Row, const CHAR16 *Desc, BOOLEAN Selected)
{
    UINTN len = 0;

    while (Desc[len]) {
        len++;
    }
    fw_menu_at(FW_MENU_COL, Row);
    fw_menu_attr(Selected ? FW_MENU_ATTR_SELECTED : FW_MENU_ATTR_NORMAL);
    fw_menu_put_char16(Desc);
    fw_menu_pad_field(len);
    fw_menu_attr(FW_MENU_ATTR_NORMAL);
}

/* Draw one CHAR8 option row at FW_MENU_COL, padded, reverse if selected. */
static void fw_menu_field8(UINTN Row, const CHAR8 *Text, BOOLEAN Selected)
{
    UINTN len = 0;

    while (Text[len]) {
        len++;
    }
    fw_menu_at(FW_MENU_COL, Row);
    fw_menu_attr(Selected ? FW_MENU_ATTR_SELECTED : FW_MENU_ATTR_NORMAL);
    efi_conout_ascii(Text);
    fw_menu_pad_field(len);
    fw_menu_attr(FW_MENU_ATTR_NORMAL);
}

/* Below the footer; a countdown tick draws only this line. */
static void fw_menu_countdown(UINTN Count, INTN SecondsLeft)
{
    UINTN shown = fw_menu_min(Count, fw_menu_boot_rows());

    fw_menu_at(FW_MENU_COL, FW_MENU_TOP + shown + 3U);
    if (SecondsLeft >= 0) {
        efi_conout_ascii("Default boot selection will be booted in ");
        fw_menu_put_uint((UINTN)SecondsLeft);
        efi_conout_ascii(" seconds  ");
    } else {
        efi_conout_ascii("                                            "
                         "                    ");
    }
}

static void fw_menu_render(const FW_MENU_ENTRY *Entries, UINTN Count,
                           UINTN Selected, INTN SecondsLeft, UINTN *Top)
{
    UINTN rows = fw_menu_boot_rows();
    UINTN shown;
    UINTN i;

    *Top = fw_menu_scroll(*Top, Selected, Count, rows);
    shown = fw_menu_min(Count - *Top, rows);
    fw_menu_frame("Please select a boot option");
    for (i = 0; i < shown; i++) {
        fw_menu_option_row(FW_MENU_TOP + i, Entries[*Top + i].Desc,
                           *Top + i == Selected);
    }
    /* Two blank rows separate the last option from the footer (sample). */
    fw_menu_footer(FW_MENU_TOP + shown + 2U);
    fw_menu_countdown(Count, SecondsLeft);
}

static void fw_menu_activate(const FW_MENU_ENTRY *Entry)
{
    (void)fw_console_clear();
    if (Entry->Kind == FW_MENU_KIND_MAINT) {
        fw_boot_maint_run();
    } else {
        (void)fw_boot_image_from_boot_option(Entry->Option);
    }
}

EFI_STATUS fw_boot_menu_run(BOOLEAN Interactive)
{
    static FW_MENU_ENTRY entries[FW_MENU_MAX];
    UINTN count;
    UINTN selected = 0;
    UINTN top = 0;
    UINT16 timeout;
    INTN seconds_left;
    BOOLEAN counting;
    BOOLEAN dirty = 1;

    /*
     * BootNext first, before the menu and whatever the Timeout: with the
     * default Timeout (0xFFFF, wait for the user) the menu alone would never
     * boot it.  An option that returned EFI_SUCCESS ends the BootOrder and
     * brings the menu, which then waits for the user (EFI 1.10 3.1).
     */
    if (!Interactive && fw_boot_next_option() == EFI_SUCCESS) {
        Interactive = 1;
    }
    if (mBootServicesExited) {
        return EFI_SUCCESS;
    }

    count = fw_menu_build(entries);
    if (count == 0) {
        return EFI_NOT_FOUND;
    }
    timeout = Interactive ? 0xffffU : fw_menu_read_timeout();
    if (timeout == 0) {
        /* Timeout 0 means boot immediately, without a menu; use the full
         * engine so the whole BootOrder is honoured. */
        EFI_STATUS st = boot_image_from_boot_order();

        if (st != EFI_SUCCESS || mBootServicesExited) {
            return st;
        }
        timeout = 0xffffU;
        count = fw_menu_build(entries);
    }
    seconds_left = (timeout == 0xffffU) ? -1 : (INTN)timeout;
    counting = (seconds_left >= 0);

    for (;;) {
        EFI_INPUT_KEY key;
        UINTN sub;
        BOOLEAN got_key = 0;

        if (dirty) {
            fw_menu_render(entries, count, selected,
                           counting ? seconds_left : -1, &top);
            dirty = 0;
        }

        /* Poll ~1 second (100 x 10 ms), reacting to the first key. */
        for (sub = 0; sub < 100U; sub++) {
            if (fw_console_read_key(&key) == EFI_SUCCESS) {
                got_key = 1;
                break;
            }
            (void)bs_stall(10000U);
        }

        if (got_key) {
            counting = 0;   /* any key cancels the countdown */
            dirty = 1;
            /* Sample key map: arrows or '^'/'V'/'v' move (clamped, no wrap);
             * Enter or Space selects; there is no Esc/exit key. */
            if (key.ScanCode == EFI_SCAN_UP || key.UnicodeChar == '^') {
                if (selected > 0) {
                    selected--;
                }
            } else if (key.ScanCode == EFI_SCAN_DOWN ||
                       key.UnicodeChar == 'V' || key.UnicodeChar == 'v') {
                if (selected + 1U < count) {
                    selected++;
                }
            } else if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n' ||
                       key.UnicodeChar == ' ') {
                fw_menu_activate(&entries[selected]);
                /* Only reached if the boot failed or an action returned:
                 * rebuild (entries may have changed) and re-render. */
                count = fw_menu_build(entries);
                if (selected >= count) {
                    selected = 0;
                }
            }
        } else if (counting) {
            seconds_left--;
            if (seconds_left <= 0) {
                EFI_STATUS st;

                /* Countdown expired with no interaction: auto-boot the default
                 * via the full BootNext/BootOrder engine.  Without a valid
                 * option the default media boot follows (EFI 1.10 3.3), then
                 * the menu again. */
                (void)fw_console_clear();
                st = boot_image_from_boot_order();
                if (!mBootServicesExited &&
                    (st == EFI_NOT_FOUND || st == EFI_NO_MEDIA)) {
                    (void)boot_image_from_disk();
                }
                count = fw_menu_build(entries);
                if (selected >= count) {
                    selected = 0;
                }
                counting = 0;
                dirty = 1;
            } else {
                fw_menu_countdown(count, seconds_left);
            }
        }
    }
}

/* --- Boot maintenance ----------------------------------------------------- */

/*
 * The Boot Maintenance Manager mirrors the Intel EFI 1.10 sample: a persistent
 * banner, a Main Menu of operations, and sub-menus that edit the NVRAM boot
 * configuration.  Each screen re-draws the banner (fw_maint_frame); the
 * operation sub-menus append the "Save Settings to NVRAM"/"Help"/"Exit"
 * actions and offer to save on exit when there are unsaved changes.
 */

/* Draw the persistent maintenance banner plus a per-screen operation header. */
/* Banner (always emphasised) plus a per-screen header in HeaderAttr.  Most
 * maintenance headers are emphasised (%E in the sample); the console-device
 * headers use the plain screen attribute. */
static void fw_maint_frame_ex(const CHAR8 *Header, UINTN HeaderAttr)
{
    (void)fw_console_clear();
    fw_console_set_cursor_visible(0);
    fw_menu_attr(FW_MENU_ATTR_HEADER);
    fw_menu_at(0, 0);
    efi_conout_ascii("EFI Boot Maintenance Manager ver 1.10 [1.0]");
    fw_menu_attr(HeaderAttr);
    fw_menu_at(0, 2);
    efi_conout_ascii(Header);
    fw_menu_attr(FW_MENU_ATTR_NORMAL);
}

static void fw_maint_frame(const CHAR8 *Header)
{
    fw_maint_frame_ex(Header, FW_MENU_ATTR_HEADER);
}

/* Block until a key is available, then return it. */
static void fw_maint_key(EFI_INPUT_KEY *Key)
{
    while (fw_console_read_key(Key) != EFI_SUCCESS) {
        (void)bs_stall(10000U);
    }
}

/* Show a prompt at the given row and wait for Y/N (Esc counts as No). */
static BOOLEAN fw_maint_confirm(const CHAR8 *Prompt, UINTN Row)
{
    EFI_INPUT_KEY key;

    fw_menu_attr(FW_MENU_ATTR_NORMAL);
    fw_menu_at(FW_MENU_COL, Row);
    efi_conout_ascii(Prompt);
    fw_console_set_cursor_visible(1);
    for (;;) {
        fw_maint_key(&key);
        if (key.UnicodeChar == 'Y' || key.UnicodeChar == 'y') {
            fw_console_set_cursor_visible(0);
            return 1;
        }
        if (key.UnicodeChar == 'N' || key.UnicodeChar == 'n' ||
            key.ScanCode == EFI_SCAN_ESC) {
            fw_console_set_cursor_visible(0);
            return 0;
        }
    }
}

/* Show a status line at the given row and wait for any key. */
static void fw_maint_status(const CHAR8 *Message, UINTN Row)
{
    EFI_INPUT_KEY key;

    fw_menu_attr(FW_MENU_ATTR_NORMAL);
    fw_menu_at(FW_MENU_COL, Row);
    efi_conout_ascii(Message);
    fw_maint_key(&key);
}

/* Render Count CHAR8 items at rows 4.., Selected shown in reverse video. */
static void fw_maint_list(const CHAR8 *Header, const CHAR8 *const *Items,
                          UINTN Count, UINTN Selected)
{
    UINTN i;

    fw_maint_frame(Header);
    for (i = 0; i < Count; i++) {
        fw_menu_field8(FW_MAINT_TOP + i, Items[i], i == Selected);
    }
    fw_menu_footer(FW_MAINT_TOP + 1U + Count);
}

/* Run a simple selectable CHAR8 list; return the chosen index or Count on Esc. */
static UINTN fw_maint_choose(const CHAR8 *Header, const CHAR8 *const *Items,
                             UINTN Count)
{
    UINTN sel = 0;
    BOOLEAN dirty = 1;

    for (;;) {
        EFI_INPUT_KEY key;

        if (dirty) {
            fw_maint_list(Header, Items, Count, sel);
            dirty = 0;
        }
        fw_maint_key(&key);
        if (key.ScanCode == EFI_SCAN_UP) {
            if (sel > 0) {
                sel--;
            }
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_DOWN) {
            if (sel + 1U < Count) {
                sel++;
            }
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_ESC) {
            return Count;
        } else if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
            return sel;
        }
    }
}

/* Set Auto Boot TimeOut: a sub-menu to set or clear the Timeout variable. */
static void fw_maint_help(const CHAR8 *Header, const CHAR8 *const *Lines,
                          UINTN Count);

static void fw_maint_set_timeout(void)
{
    static const CHAR8 *const items[] = {
        "Set Timeout Value",
        "Delete/Disable Timeout",
        "Help",
        "Exit",
    };
    static const CHAR8 *const help[] = {
        "\"Set Timeout Value\" sets how many seconds the boot manager waits",
        "before booting the default selection.  \"Delete/Disable Timeout\"",
        "removes the timeout so the menu waits for a key; a value of 65535",
        "also disables the automatic boot.",
    };
    static CHAR16 name[] = { 'T', 'i', 'm', 'e', 'o', 'u', 't', 0 };
    static const UINT32 nv = EFI_VARIABLE_NON_VOLATILE |
                             EFI_VARIABLE_BOOTSERVICE_ACCESS |
                             EFI_VARIABLE_RUNTIME_ACCESS;

    for (;;) {
        UINTN choice = fw_maint_choose(
            "Set Auto Boot Timeout. Select an Option", items, 4);

        if (choice == 0) {
            UINT16 current = fw_menu_read_timeout();
            UINT32 value = 0;
            UINTN digits = 0;
            BOOLEAN entered = 0;

            fw_maint_frame("Change Auto Boot TimeOut value");
            fw_menu_at(FW_MENU_COL, 4);
            efi_conout_ascii("Current TimeOut is : ");
            fw_menu_put_uint(current);
            efi_conout_ascii(" seconds");
            fw_menu_at(FW_MENU_COL, 6);
            efi_conout_ascii("New TimeOut in seconds (<= 65535) is : ");
            fw_console_set_cursor_visible(1);
            for (;;) {
                EFI_INPUT_KEY key;

                fw_maint_key(&key);
                if (key.ScanCode == EFI_SCAN_ESC) {
                    entered = 0;
                    break;
                }
                if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
                    entered = digits > 0;
                    break;
                }
                if ((key.UnicodeChar == 0x08 || key.UnicodeChar == 0x7f) &&
                    digits > 0) {
                    value /= 10U;
                    digits--;
                    efi_conout_ascii("\b \b");
                    continue;
                }
                if (key.UnicodeChar >= '0' && key.UnicodeChar <= '9' &&
                    value * 10U + (UINT32)(key.UnicodeChar - '0') <= 65535U) {
                    CHAR8 echo[2];

                    value = value * 10U + (UINT32)(key.UnicodeChar - '0');
                    digits++;
                    echo[0] = (CHAR8)key.UnicodeChar;
                    echo[1] = 0;
                    efi_conout_ascii(echo);
                }
            }
            fw_console_set_cursor_visible(0);
            if (entered) {
                UINT16 t = (UINT16)value;

                (void)rs_set_variable(name, (void *)mEfiGlobalVariableGuid,
                                      nv, sizeof(t), &t);
            }
        } else if (choice == 1) {
            (void)rs_set_variable(name, (void *)mEfiGlobalVariableGuid,
                                  0, 0, NULL);
            fw_maint_frame("Set Auto Boot Timeout. Select an Option");
            fw_maint_status("'Timeout' variable cleared. Press any key...", 4);
        } else if (choice == 2) {
            fw_maint_help("Timeout Menu Help Screen", help, 4U);
        } else {
            return;
        }
    }
}

static const UINT32 FW_VAR_NV_BS_RT =
    EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS |
    EFI_VARIABLE_RUNTIME_ACCESS;

static CHAR16 fw_boot_order_name[] = {
    'B', 'o', 'o', 't', 'O', 'r', 'd', 'e', 'r', 0
};

/* Remove one option number from BootOrder, preserving the order of the rest. */
static void fw_menu_bootorder_remove(UINT16 Option)
{
    static UINT16 order[FW_BOOT_ORDER_MAX];
    static UINT16 kept[FW_BOOT_ORDER_MAX];
    UINT32 attr = 0;
    UINTN i;
    UINTN n = 0;
    UINTN m = 0;

    if (fw_get_boot_order(order, &n, &attr) != EFI_SUCCESS) {
        return;
    }
    for (i = 0; i < n; i++) {
        if (order[i] != Option) {
            kept[m++] = order[i];
        }
    }
    (void)rs_set_variable(fw_boot_order_name, (void *)mEfiGlobalVariableGuid,
                          FW_VAR_NV_BS_RT, m * sizeof(UINT16), kept);
}

/* Append one option number to the end of BootOrder. */
static void fw_menu_bootorder_append(UINT16 Option)
{
    static UINT16 order[FW_BOOT_ORDER_MAX];
    UINT32 attr = 0;
    UINTN n = 0;

    if (fw_get_boot_order(order, &n, &attr) != EFI_SUCCESS) {
        n = 0;
    }
    if (n >= FW_BOOT_ORDER_MAX) {
        return;
    }
    order[n++] = Option;
    (void)rs_set_variable(fw_boot_order_name, (void *)mEfiGlobalVariableGuid,
                          FW_VAR_NV_BS_RT, n * sizeof(UINT16), order);
}

/* Read a line of CHAR16 into Buf (echoing); Enter ends it, Esc returns 0. */
static UINTN fw_menu_read_line(CHAR16 *Buf, UINTN Cap)
{
    UINTN len = 0;

    if (Cap == 0) {
        return 0;
    }
    Buf[0] = 0;
    fw_console_set_cursor_visible(1);       /* show the cursor while typing */
    for (;;) {
        EFI_INPUT_KEY key;

        if (fw_console_read_key(&key) != EFI_SUCCESS) {
            (void)bs_stall(10000U);
            continue;
        }
        if (key.ScanCode == EFI_SCAN_ESC) {
            Buf[0] = 0;
            fw_console_set_cursor_visible(0);
            return 0;
        }
        if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
            Buf[len] = 0;
            efi_conout_ascii("\r\n");
            fw_console_set_cursor_visible(0);
            return len;
        }
        if ((key.UnicodeChar == 0x08 || key.UnicodeChar == 0x7f) && len > 0) {
            len--;
            efi_conout_ascii("\b \b");
            continue;
        }
        if (key.UnicodeChar >= 0x20 && len + 1U < Cap) {
            CHAR16 echo[2];

            Buf[len++] = key.UnicodeChar;
            echo[0] = key.UnicodeChar;
            echo[1] = 0;
            fw_menu_put_char16(echo);
        }
    }
}

/* Lowest Boot#### number not currently defined. */
UINT16 fw_boot_option_free_number(void)
{
    static UINT8 probe[NVRAM_VAR_DATA_MAX];
    UINT32 n;

    for (n = 0; n < 0x10000U; n++) {
        CHAR16 name[9];
        UINTN size = sizeof(probe);
        UINT32 attr = 0;

        fw_boot_option_name((UINT16)n, name);
        if (rs_get_variable(name, (void *)mEfiGlobalVariableGuid,
                            &attr, &size, probe) != EFI_SUCCESS) {
            return (UINT16)n;
        }
    }
    return 0;
}

static CHAR16 fw_boot_next_name[] = {
    'B', 'o', 'o', 't', 'N', 'e', 'x', 't', 0
};

/* Render a boot-option list followed by a blank line and the special action
 * rows; the row at index Selected (spanning both) is drawn in reverse video. */
static void fw_maint_ops_render(const CHAR8 *Header,
                                const FW_MENU_ENTRY *Entries, UINTN BootCount,
                                const CHAR8 *const *Specials, UINTN SpecCount,
                                UINTN Selected, UINTN *Top)
{
    UINTN rows = fw_maint_list_rows(SpecCount, FW_MAINT_FOOTER_OPTIONS);
    UINTN shown;
    UINTN i;
    UINTN row = FW_MAINT_TOP;

    *Top = fw_menu_scroll(*Top, Selected, BootCount, rows);
    shown = fw_menu_min(BootCount - *Top, rows);
    fw_maint_frame(Header);
    for (i = 0; i < shown; i++, row++) {
        fw_menu_option_row(row, Entries[*Top + i].Desc, *Top + i == Selected);
    }
    row++;                                  /* blank line before the actions */
    for (i = 0; i < SpecCount; i++, row++) {
        fw_menu_field8(row, Specials[i], (BootCount + i) == Selected);
    }
    fw_menu_footer(row + 1U);
}

/* Row at which a sub-menu draws its confirm/status prompts. */
static UINTN fw_maint_msg_row(UINTN BootCount, UINTN SpecCount)
{
    UINTN shown = fw_menu_min(BootCount,
                              fw_maint_list_rows(SpecCount,
                                                 FW_MAINT_FOOTER_OPTIONS));

    return FW_MAINT_TOP + shown + 1U + SpecCount + 2U;
}

/* Write BootOrder from the option numbers in a (possibly reordered) list. */
static void fw_maint_save_order(const FW_MENU_ENTRY *Entries, UINTN BootCount)
{
    static UINT16 old[FW_BOOT_ORDER_MAX];
    static UINT16 neworder[FW_BOOT_ORDER_MAX];
    UINT32 attr = 0;
    UINTN n_old;
    UINTN i;
    UINTN vidx = 0;
    UINTN m = 0;

    /*
     * Only active, readable options appear in Entries[]; the live BootOrder may
     * also hold inactive or momentarily unreadable Boot#### numbers.  Splice the
     * reordered visible options back into the slots they occupied, leaving the
     * hidden entries in place, so a reorder never silently drops them.
     */
    if (fw_get_boot_order(old, &n_old, &attr) != EFI_SUCCESS) {
        for (i = 0; i < BootCount && i < FW_BOOT_ORDER_MAX; i++) {
            neworder[i] = Entries[i].Option;
        }
        (void)rs_set_variable(fw_boot_order_name,
                              (void *)mEfiGlobalVariableGuid, FW_VAR_NV_BS_RT,
                              i * sizeof(UINT16), neworder);
        return;
    }
    for (i = 0; i < n_old; i++) {
        BOOLEAN visible = 0;
        UINTN j;

        for (j = 0; j < BootCount; j++) {
            if (Entries[j].Option == old[i]) {
                visible = 1;
                break;
            }
        }
        if (visible && vidx < BootCount) {
            neworder[m++] = Entries[vidx++].Option;
        } else {
            neworder[m++] = old[i];
        }
    }
    (void)rs_set_variable(fw_boot_order_name, (void *)mEfiGlobalVariableGuid,
                          FW_VAR_NV_BS_RT, m * sizeof(UINT16), neworder);
}

/* Draw a help screen of CHAR8 lines and wait for a key. */
static void fw_maint_help(const CHAR8 *Header, const CHAR8 *const *Lines,
                          UINTN Count)
{
    UINTN i;

    fw_maint_frame(Header);
    for (i = 0; i < Count; i++) {
        fw_menu_at(FW_MENU_COL, 4 + i);
        efi_conout_ascii(Lines[i]);
    }
    fw_maint_status("Press any key to Continue: ", 4U + Count + 1U);
}

/* Change Boot Order: reorder BootOrder with the U/D keys, save on request. */
static void fw_maint_change_order(void)
{
    static const CHAR8 *const spec[] = {
        "Save Settings to NVRAM", "Help", "Exit",
    };
    static const CHAR8 *const help[] = {
        "Use the up and down arrow keys to highlight a boot option.",
        "Press 'U'/'u' to move it up, or 'D'/'d' to move it down.",
        "Select \"Save Settings to NVRAM\" to store the new order,",
        "then \"Exit\" to return to the Main Menu.",
    };
    static FW_MENU_ENTRY entries[FW_MENU_MAX];
    UINTN count = fw_menu_build(entries);
    UINTN boot_count = (count >= 2U) ? count - 2U : 0U;
    UINTN total = boot_count + 3U;
    UINTN mrow = fw_maint_msg_row(boot_count, 3U);
    UINTN selected = 0;
    UINTN top = 0;
    BOOLEAN dirty = 1;
    BOOLEAN changed = 0;

    for (;;) {
        EFI_INPUT_KEY key;

        if (dirty) {
            fw_maint_ops_render("Change boot order.  Select an Operation",
                                entries, boot_count, spec, 3U, selected, &top);
            dirty = 0;
        }
        fw_maint_key(&key);
        if (key.ScanCode == EFI_SCAN_UP) {
            if (selected > 0) { selected--; }   /* clamp, no wrap */
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_DOWN) {
            if (selected + 1U < total) { selected++; }
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_ESC) {
            break;
        } else if (selected < boot_count &&
                   (key.UnicodeChar == 'U' || key.UnicodeChar == 'u')) {
            if (selected == 0) {
                fw_maint_status("Selected option top of list. Cannot move up. "
                                "Press any key...", mrow);
            } else {
                FW_MENU_ENTRY tmp = entries[selected];
                entries[selected] = entries[selected - 1U];
                entries[selected - 1U] = tmp;
                selected--;
                changed = 1;
            }
            dirty = 1;
        } else if (selected < boot_count &&
                   (key.UnicodeChar == 'D' || key.UnicodeChar == 'd')) {
            if (selected + 1U >= boot_count) {
                fw_maint_status("Selected option bottom of list. Cannot move "
                                "down. Press any key...", mrow);
            } else {
                FW_MENU_ENTRY tmp = entries[selected];
                entries[selected] = entries[selected + 1U];
                entries[selected + 1U] = tmp;
                selected++;
                changed = 1;
            }
            dirty = 1;
        } else if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
            if (selected == boot_count) {
                fw_maint_save_order(entries, boot_count);
                changed = 0;
            } else if (selected == boot_count + 1U) {
                fw_maint_help("Boot Order Menu Help Screen", help, 4U);
            } else if (selected == boot_count + 2U) {
                break;                          /* Exit */
            }
            /* Enter on a boot option is a no-op; use U/D to reorder. */
            dirty = 1;
        }
    }
    if (changed &&
        fw_maint_confirm("NVRAM Not updated. Save NVRAM? "
                         "[Y to save, N to ignore]", mrow)) {
        fw_maint_save_order(entries, boot_count);
    }
}

/* Manage BootNext: stage a one-shot BootNext (or clear it), save on request. */
static void fw_maint_bootnext(void)
{
    static const CHAR8 *const spec[] = {
        "Reset BootNext Setting", "Save Settings to NVRAM", "Help", "Exit",
    };
    static const CHAR8 *const help[] = {
        "Highlight a boot option and press Enter or 'B'/'b' to make it the",
        "one-shot 'BootNext' selection.  Press 'R'/'r' or select",
        "\"Reset BootNext Setting\" to clear it.  \"Save Settings to NVRAM\"",
        "commits the change; \"Exit\" returns to the Main Menu.",
    };
    static FW_MENU_ENTRY entries[FW_MENU_MAX];
    UINTN count = fw_menu_build(entries);
    UINTN boot_count = (count >= 2U) ? count - 2U : 0U;
    UINTN total = boot_count + 4U;
    UINTN mrow = fw_maint_msg_row(boot_count, 4U);
    UINTN selected = 0;
    UINTN top = 0;
    BOOLEAN dirty = 1;
    BOOLEAN changed = 0;
    BOOLEAN has_next = 0;
    UINT16 next = 0;

    for (;;) {
        EFI_INPUT_KEY key;

        if (dirty) {
            fw_maint_ops_render("Manage BootNext setting.  Select an Operation",
                                entries, boot_count, spec, 4U, selected, &top);
            dirty = 0;
        }
        fw_maint_key(&key);
        if (key.ScanCode == EFI_SCAN_UP) {
            if (selected > 0) { selected--; }   /* clamp, no wrap */
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_DOWN) {
            if (selected + 1U < total) { selected++; }
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_ESC) {
            break;
        } else if ((key.UnicodeChar == 'R' || key.UnicodeChar == 'r') ||
                   (selected == boot_count &&
                    (key.UnicodeChar == '\r' || key.UnicodeChar == '\n'))) {
            has_next = 0;
            changed = 1;
            fw_maint_status("'BootNext' variable cleared. Press any key...",
                            mrow);
            dirty = 1;
        } else if (selected < boot_count &&
                   (key.UnicodeChar == 'B' || key.UnicodeChar == 'b' ||
                    key.UnicodeChar == '\r' || key.UnicodeChar == '\n')) {
            if (fw_maint_confirm("Enter selected Boot Option as 'BootNext' "
                                 "[Y-Yes N-No]: ", mrow)) {
                next = entries[selected].Option;
                has_next = 1;
                changed = 1;
            }
            dirty = 1;
        } else if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
            if (selected == boot_count + 1U) {           /* Save */
                if (has_next) {
                    (void)rs_set_variable(fw_boot_next_name,
                                          (void *)mEfiGlobalVariableGuid,
                                          FW_VAR_NV_BS_RT, sizeof(next), &next);
                } else {
                    (void)rs_set_variable(fw_boot_next_name,
                                          (void *)mEfiGlobalVariableGuid,
                                          0, 0, NULL);
                }
                changed = 0;
            } else if (selected == boot_count + 2U) {    /* Help */
                fw_maint_help("BootNext Menu Help Screen", help, 4U);
            } else {                                     /* Exit */
                break;
            }
            dirty = 1;
        }
    }
    if (changed &&
        fw_maint_confirm("NVRAM Not updated. Save NVRAM? "
                         "[Y to save, N to ignore]", mrow)) {
        if (has_next) {
            (void)rs_set_variable(fw_boot_next_name,
                                  (void *)mEfiGlobalVariableGuid,
                                  FW_VAR_NV_BS_RT, sizeof(next), &next);
        } else {
            (void)rs_set_variable(fw_boot_next_name,
                                  (void *)mEfiGlobalVariableGuid, 0, 0, NULL);
        }
    }
}

/* --- Maintenance file browser (Boot from a File / Add a Boot Option) ------ */

#define FW_BROWSE_MAX 128U
#define FW_BROWSE_NAME_MAX 256U     /* a FAT long name has up to 255 */
#define FW_BROWSE_PATH_MAX 512U

typedef struct {
    CHAR16 Name[FW_BROWSE_NAME_MAX];
    BOOLEAN IsDir;
} FW_BROWSE_ENTRY;

/* TRUE if Name ends in ".EFI" (case-insensitive). */
static BOOLEAN fw_name_is_efi(const CHAR16 *Name)
{
    UINTN len = 0;
    const CHAR16 *p;

    while (Name[len]) {
        len++;
    }
    if (len < 4U) {
        return 0;
    }
    p = Name + (len - 4U);
    return p[0] == '.' &&
           (p[1] == 'E' || p[1] == 'e') &&
           (p[2] == 'F' || p[2] == 'f') &&
           (p[3] == 'I' || p[3] == 'i');
}

/*
 * Append "\<Name>" to an absolute path (empty Path denotes the volume root);
 * FALSE, with Path unchanged, when the result would not fit.
 */
static BOOLEAN fw_path_push(CHAR16 *Path, UINTN Cap, const CHAR16 *Name)
{
    UINTN len = 0;
    UINTN add = 0;
    UINTN i;

    while (Path[len]) {
        len++;
    }
    while (Name[add]) {
        add++;
    }
    if (len + add + 2U > Cap) {
        return 0;
    }
    Path[len++] = '\\';
    for (i = 0; i < add; i++) {
        Path[len++] = Name[i];
    }
    Path[len] = 0;
    return 1;
}

/* Drop the last "\<component>" from an absolute path. */
static void fw_path_pop(CHAR16 *Path)
{
    UINTN len = 0;

    while (Path[len]) {
        len++;
    }
    while (len > 0U && Path[len - 1U] != '\\') {
        len--;
    }
    if (len > 0U) {
        len--;
    }
    Path[len] = 0;
}

/* Read a directory handle, keeping sub-directories and *.EFI files only. */
static UINTN fw_browse_read_dir(EFI_FILE_HANDLE Dir, FW_BROWSE_ENTRY *Out,
                                UINTN Max)
{
    static UINT8 buf[sizeof(FW_EFI_FILE_INFO) +
                     FW_BROWSE_NAME_MAX * sizeof(CHAR16)];
    UINTN n = 0;

    for (;;) {
        UINTN size = sizeof(buf);
        FW_EFI_FILE_INFO *info = (FW_EFI_FILE_INFO *)(VOID *)buf;
        BOOLEAN is_dir;
        UINTN i;

        if (Dir->Read(Dir, &size, buf) != EFI_SUCCESS || size == 0) {
            break;
        }
        if (info->FileName[0] == '.' &&
            (info->FileName[1] == 0 ||
             (info->FileName[1] == '.' && info->FileName[2] == 0))) {
            continue;
        }
        is_dir = (info->Attribute & EFI_FILE_DIRECTORY) != 0;
        if (!is_dir && !fw_name_is_efi(info->FileName)) {
            continue;
        }
        if (n >= Max) {
            break;
        }
        for (i = 0; i + 1U < FW_BROWSE_NAME_MAX && info->FileName[i]; i++) {
            Out[n].Name[i] = info->FileName[i];
        }
        Out[n].Name[i] = 0;
        Out[n].IsDir = is_dir;
        n++;
    }
    return n;
}

#define FW_MAINT_LOAD_OPTION_MAX 240U

/*
 * The optional data of a new boot option, asked for as in the EFI 1.10
 * sample (Maint/boot.c UpdateLoadOption): an ASCII or a UCS-2 string with
 * its terminator, or none.  OpenVMS's release notes expect this prompt for
 * boot flags.  Returns the bytes written to Data.
 */
static UINTN fw_maint_read_load_options(UINT8 *Data, UINTN Room)
{
    static CHAR16 input[FW_MAINT_LOAD_OPTION_MAX + 1U];
    EFI_INPUT_KEY key;
    BOOLEAN ascii;
    UINTN max = Room / sizeof(CHAR16);
    UINTN len;
    UINTN i;

    max = max > 0 ? max - 1U : 0;
    if (max > FW_MAINT_LOAD_OPTION_MAX) {
        max = FW_MAINT_LOAD_OPTION_MAX;
    }
    if (max == 0) {
        return 0;
    }
    fw_menu_at(FW_MENU_COL, 6);
    efi_conout_ascii("New BootOption Data. ASCII/Unicode strings only, with "
                     "max of ");
    fw_menu_put_uint(max);
    efi_conout_ascii(" characters");
    fw_menu_at(FW_MENU_COL, 7);
    efi_conout_ascii("Enter BootOption Data Type [A-Ascii U-Unicode "
                     "N-No BootOption] : ");
    fw_console_set_cursor_visible(1);
    fw_maint_key(&key);
    fw_console_set_cursor_visible(0);
    if (key.UnicodeChar == 'N' || key.UnicodeChar == 'n' ||
        key.ScanCode == EFI_SCAN_ESC) {
        efi_conout_ascii("None");
        return 0;
    }
    ascii = key.UnicodeChar == 'A' || key.UnicodeChar == 'a';
    efi_conout_ascii(ascii ? "Ascii" : "Unicode");
    fw_menu_at(FW_MENU_COL, 8);
    efi_conout_ascii(ascii ?
                     "Enter BootOption Data [Data will be stored as Ascii "
                     "string]:" :
                     "Enter BootOption Data [Data will be stored as Unicode "
                     "string]:");
    fw_menu_at(FW_MENU_COL, 9);
    len = fw_menu_read_line(input, max + 1U);
    if (len == 0) {
        return 0;
    }
    if (ascii) {
        for (i = 0; i < len; i++) {
            Data[i] = (UINT8)input[i];
        }
        Data[len] = 0;
        return len + 1U;
    }
    fw_copy_mem(Data, input, (len + 1U) * sizeof(CHAR16));
    return (len + 1U) * sizeof(CHAR16);
}

/* Build a boot option for VolHandle:FullPath and either boot it or save it. */
static void fw_browse_make_option(EFI_HANDLE VolHandle, const CHAR16 *FullPath,
                                  BOOLEAN BootNow)
{
    static UINT8 node[2U * sizeof(FW_DEVICE_PATH_NODE) +
                      FW_BROWSE_PATH_MAX * sizeof(CHAR16)];
    static UINT8 full_path[NVRAM_VAR_DATA_MAX];
    static UINT8 option[NVRAM_VAR_DATA_MAX];
    FW_DEVICE_PATH_NODE *hdr = (FW_DEVICE_PATH_NODE *)node;
    UINTN pathlen = 0;
    UINTN dp_size;
    EFI_STATUS st;

    while (FullPath[pathlen]) {
        pathlen++;
    }
    if (pathlen == 0U || pathlen >= FW_BROWSE_PATH_MAX) {
        return;
    }

    hdr->Type = 0x04U;      /* MEDIA_DEVICE_PATH  */
    hdr->SubType = 0x04U;   /* MEDIA_FILEPATH_DP  */
    hdr->Length = (UINT16)(sizeof(FW_DEVICE_PATH_NODE) + (pathlen + 1U) * 2U);
    fw_copy_mem(node + sizeof(FW_DEVICE_PATH_NODE), FullPath,
                (pathlen + 1U) * 2U);
    {
        FW_DEVICE_PATH_NODE *end =
            (FW_DEVICE_PATH_NODE *)(VOID *)(node + hdr->Length);

        end->Type = 0x7fU;
        end->SubType = 0xffU;
        end->Length = (UINT16)sizeof(FW_DEVICE_PATH_NODE);
    }
    st = fw_build_file_device_path(VolHandle, hdr, full_path,
                                   sizeof(full_path));
    if (st != EFI_SUCCESS) {
        fw_maint_status("Could not build the device path.  Press any key...",
                        20);
        return;
    }
    dp_size = fw_device_path_size((FW_DEVICE_PATH_NODE *)(VOID *)full_path);

    if (BootNow) {
        EFI_HANDLE image = NULL;

        st = fw_load_image(1, full_path, &image);
        if (st == EFI_SUCCESS) {
            (void)fw_set_watchdog_timeout(300U);
            fw_set_sal_loader_handoff_pending(1);
            st = fw_start_image(image);
            fw_set_sal_loader_handoff_pending(0);
            (void)fw_set_watchdog_timeout(0U);
        }
        if (st != EFI_SUCCESS) {
            fw_maint_status("Load failed.  Press any key to continue...", 20);
        }
        return;
    }

    {
        CHAR16 desc[FW_MENU_DESC_MAX + 1U];
        UINTN desclen;
        UINTN off = 0;
        UINT16 num;
        CHAR16 name[9];

        fw_maint_frame("Add a Boot Option");
        fw_menu_at(FW_MENU_COL, 4);
        efi_conout_ascii("Enter New Description: ");
        desclen = fw_menu_read_line(desc, sizeof(desc) / sizeof(desc[0]));
        if (desclen == 0U) {
            return;
        }

        {
            UINT32 active = 0x00000001U;
            UINT16 fpll = (UINT16)dp_size;

            fw_copy_mem(option + off, &active, sizeof(active));
            off += sizeof(active);
            fw_copy_mem(option + off, &fpll, sizeof(fpll));
            off += sizeof(fpll);
        }
        if (off + (desclen + 1U) * 2U + dp_size > sizeof(option)) {
            fw_maint_status("The boot option does not fit in NVRAM.  Press "
                            "any key...", 6);
            return;
        }
        fw_copy_mem(option + off, desc, (desclen + 1U) * 2U);
        off += (desclen + 1U) * 2U;
        fw_copy_mem(option + off, full_path, dp_size);
        off += dp_size;
        off += fw_maint_read_load_options(option + off, sizeof(option) - off);
        if (!fw_maint_confirm("Save changes to NVRAM [Y-Yes N-No]: ", 11)) {
            return;
        }

        num = fw_boot_option_free_number();
        fw_boot_option_name(num, name);
        st = rs_set_variable(name, (void *)mEfiGlobalVariableGuid,
                             FW_VAR_NV_BS_RT, off, option);
        if (st == EFI_SUCCESS) {
            fw_menu_bootorder_append(num);
        }
        fw_maint_status(st == EFI_SUCCESS ?
                        "Boot option saved.  Press any key..." :
                        "Failed to save the boot option.  Press any key...",
                        13);
    }
}

/* Draw the directory listing (entries, then ".." if not root, then Exit). */
static void fw_browse_render(const FW_BROWSE_ENTRY *Entries, UINTN N,
                             BOOLEAN HasDotDot, UINTN Selected, UINTN *Top)
{
    UINTN rows = fw_maint_list_rows(HasDotDot ? 2U : 1U,
                                    FW_MAINT_FOOTER_FILES);
    UINTN shown;
    UINTN i;
    UINTN row = FW_MAINT_TOP;
    UINTN idx;

    *Top = fw_menu_scroll(*Top, Selected, N, rows);
    shown = fw_menu_min(N - *Top, rows);
    fw_maint_frame("Select file or change to new directory:");
    for (i = 0; i < shown; i++, row++) {
        const FW_BROWSE_ENTRY *entry = &Entries[*Top + i];
        UINTN len = 7U;                     /* the "<DIR>  "/"       " prefix */
        UINTN j;

        for (j = 0; entry->Name[j] && len < FW_MENU_FIELD; j++) {
            len++;
        }
        fw_menu_at(FW_MENU_COL, row);
        fw_menu_attr(*Top + i == Selected ? FW_MENU_ATTR_SELECTED :
                     FW_MENU_ATTR_NORMAL);
        efi_conout_ascii(entry->IsDir ? "<DIR>  " : "       ");
        fw_menu_put_char16_max(entry->Name, j);
        fw_menu_pad_field(len);
        fw_menu_attr(FW_MENU_ATTR_NORMAL);
    }
    row++;
    idx = N;
    if (HasDotDot) {
        fw_menu_field8(row, "[ .. ]  Up one directory", idx == Selected);
        row++;
        idx++;
    }
    fw_menu_field8(row, "Exit", idx == Selected);
    fw_menu_footer(row + 2U);
}

/* Walk one volume's directory tree, letting the user pick an *.EFI file. */
static void fw_browse_volume(EFI_HANDLE VolHandle, BOOLEAN BootNow)
{
    static FW_BROWSE_ENTRY entries[FW_BROWSE_MAX];
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *sfs = NULL;
    static CHAR16 path[FW_BROWSE_PATH_MAX];
    static CHAR16 full[FW_BROWSE_PATH_MAX];
    EFI_FILE_HANDLE root = NULL;

    if (bs_handle_protocol(VolHandle, (void *)mSimpleFileSystemProtocolGuid,
                           (void **)&sfs) != EFI_SUCCESS || sfs == NULL) {
        return;
    }
    if (sfs->OpenVolume(sfs, &root) != EFI_SUCCESS || root == NULL) {
        return;
    }
    path[0] = 0;

    for (;;) {
        EFI_FILE_HANDLE dir = root;
        BOOLEAN opened = 0;
        BOOLEAN has_dotdot = (path[0] != 0);
        UINTN n;
        UINTN total;
        UINTN selected = 0;
        UINTN top = 0;
        BOOLEAN dirty = 1;
        BOOLEAN descend = 0;

        if (path[0] != 0 &&
            root->Open(root, &dir, path, EFI_FILE_MODE_READ, 0) !=
                EFI_SUCCESS) {
            path[0] = 0;
            continue;
        }
        opened = (path[0] != 0);
        n = fw_browse_read_dir(dir, entries, FW_BROWSE_MAX);
        if (opened) {
            (void)dir->Close(dir);
        }
        total = n + (has_dotdot ? 2U : 1U);

        while (!descend) {
            EFI_INPUT_KEY key;

            if (dirty) {
                fw_browse_render(entries, n, has_dotdot, selected, &top);
                dirty = 0;
            }
            fw_maint_key(&key);
            if (key.ScanCode == EFI_SCAN_UP) {
                if (selected > 0) { selected--; }   /* clamp, no wrap */
                dirty = 1;
            } else if (key.ScanCode == EFI_SCAN_DOWN) {
                if (selected + 1U < total) { selected++; }
                dirty = 1;
            } else if (key.ScanCode == EFI_SCAN_ESC) {
                (void)root->Close(root);
                return;
            } else if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
                if (selected < n) {
                    if (entries[selected].IsDir) {
                        if (!fw_path_push(path, FW_ARRAY_SIZE(path),
                                          entries[selected].Name)) {
                            fw_maint_status("The path is too long.  Press "
                                            "any key...", 20);
                            dirty = 1;
                            continue;
                        }
                        descend = 1;
                    } else {
                        UINTN i;

                        for (i = 0; path[i]; i++) {
                            full[i] = path[i];
                        }
                        full[i] = 0;
                        if (!fw_path_push(full, FW_ARRAY_SIZE(full),
                                          entries[selected].Name)) {
                            fw_maint_status("The path is too long.  Press "
                                            "any key...", 20);
                            dirty = 1;
                            continue;
                        }
                        fw_browse_make_option(VolHandle, full, BootNow);
                        if (!BootNow) {
                            (void)root->Close(root);
                            return;
                        }
                        dirty = 1;
                    }
                } else if (has_dotdot && selected == n) {
                    fw_path_pop(path);
                    descend = 1;
                } else {
                    (void)root->Close(root);
                    return;
                }
            }
        }
    }
}

/* Enumerate the file-system volumes, let the user pick one, then browse it. */
static void fw_maint_browse(BOOLEAN BootNow)
{
    EFI_HANDLE *handles = NULL;
    UINTN vol_count = 0;
    const CHAR8 *volhdr = BootNow ? "Boot From a File.  Select a Volume" :
                          "Add a Boot Option.  Select a Volume";

    if (bs_locate_handle_buffer(EFI_LOCATE_BY_PROTOCOL,
                                (void *)mSimpleFileSystemProtocolGuid, NULL,
                                &vol_count, &handles) != EFI_SUCCESS ||
        vol_count == 0 || handles == NULL) {
        fw_maint_frame(volhdr);
        fw_maint_status("No file-system volume is available.  Press any "
                        "key...", 4);
        return;
    }
    if (vol_count == 1U) {
        fw_browse_volume(handles[0], BootNow);
        return;
    }

    for (;;) {
        UINTN selected = 0;
        UINTN top = 0;
        BOOLEAN dirty = 1;
        UINTN total = vol_count + 1U;

        for (;;) {
            EFI_INPUT_KEY key;
            UINTN i;
            UINTN row = FW_MAINT_TOP;

            if (dirty) {
                UINTN rows = fw_maint_list_rows(1U, FW_MAINT_FOOTER_FILES);
                UINTN shown;

                top = fw_menu_scroll(top, selected, vol_count, rows);
                shown = fw_menu_min(vol_count - top, rows);
                fw_maint_frame(volhdr);
                for (i = top; i < top + shown; i++, row++) {
                    UINTN len = 30U;        /* "Removable Media Boot [Volume ]" */
                    UINTN v = i;

                    do {
                        len++;
                        v /= 10U;
                    } while (v);
                    fw_menu_at(FW_MENU_COL, row);
                    fw_menu_attr(i == selected ? FW_MENU_ATTR_SELECTED :
                                 FW_MENU_ATTR_NORMAL);
                    efi_conout_ascii("Removable Media Boot [Volume ");
                    fw_menu_put_uint(i);
                    efi_conout_ascii("]");
                    fw_menu_pad_field(len);
                    fw_menu_attr(FW_MENU_ATTR_NORMAL);
                }
                row++;
                fw_menu_field8(row, "Exit", vol_count == selected);
                fw_menu_footer(row + 2U);
                dirty = 0;
            }
            fw_maint_key(&key);
            if (key.ScanCode == EFI_SCAN_UP) {
                if (selected > 0) { selected--; }   /* clamp, no wrap */
                dirty = 1;
            } else if (key.ScanCode == EFI_SCAN_DOWN) {
                if (selected + 1U < total) { selected++; }
                dirty = 1;
            } else if (key.ScanCode == EFI_SCAN_ESC) {
                return;
            } else if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
                if (selected >= vol_count) {
                    return;
                }
                fw_browse_volume(handles[selected], BootNow);
                dirty = 1;
            }
        }
    }
}

static void fw_maint_add_entry(void)
{
    fw_maint_browse(0);
}

/* Commit a list of staged option-number deletions to NVRAM and BootOrder. */
static void fw_maint_commit_deletes(const UINT16 *Pending, UINTN Count)
{
    UINTN i;

    for (i = 0; i < Count; i++) {
        CHAR16 name[9];

        fw_boot_option_name(Pending[i], name);
        (void)rs_set_variable(name, (void *)mEfiGlobalVariableGuid, 0, 0, NULL);
        fw_menu_bootorder_remove(Pending[i]);
    }
}

/* Delete Boot Option(s): stage per-option or all deletions, commit on save. */
static void fw_maint_delete_entry(void)
{
    static const CHAR8 *const spec[] = {
        "Delete All Boot Options", "Save Settings to NVRAM", "Help", "Exit",
    };
    static const CHAR8 *const help[] = {
        "Highlight a boot option and press Enter or 'D'/'d' to remove it,",
        "answering the confirmation.  Press 'A'/'a' or select \"Delete All",
        "Boot Options\" to remove every option.  \"Save Settings to NVRAM\"",
        "commits the deletions; \"Exit\" returns to the Main Menu.",
    };
    static FW_MENU_ENTRY entries[FW_MENU_MAX];
    UINT16 pending[FW_MENU_MAX];
    UINTN pend_count = 0;
    UINTN count = fw_menu_build(entries);
    UINTN boot_count = (count >= 2U) ? count - 2U : 0U;
    UINTN selected = 0;
    UINTN top = 0;
    BOOLEAN dirty = 1;

    for (;;) {
        EFI_INPUT_KEY key;
        UINTN total = boot_count + 4U;
        UINTN mrow = fw_maint_msg_row(boot_count, 4U);

        if (selected >= total) {
            selected = total - 1U;
        }
        if (dirty) {
            fw_maint_ops_render("Delete Boot Option(s).  Select an Option",
                                entries, boot_count, spec, 4U, selected, &top);
            dirty = 0;
        }
        fw_maint_key(&key);
        if (key.ScanCode == EFI_SCAN_UP) {
            if (selected > 0) { selected--; }   /* clamp, no wrap */
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_DOWN) {
            if (selected + 1U < total) { selected++; }
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_ESC) {
            break;
        } else if ((key.UnicodeChar == 'A' || key.UnicodeChar == 'a') ||
                   (selected == boot_count &&
                    (key.UnicodeChar == '\r' || key.UnicodeChar == '\n'))) {
            if (boot_count > 0U &&
                fw_maint_confirm("Delete ALL of above Boot Options "
                                 "[Y-Yes N-No]: ", mrow)) {
                UINTN i;

                for (i = 0; i < boot_count && pend_count < FW_MENU_MAX; i++) {
                    pending[pend_count++] = entries[i].Option;
                }
                boot_count = 0;
                selected = 0;
            }
            dirty = 1;
        } else if (selected < boot_count &&
                   (key.UnicodeChar == 'D' || key.UnicodeChar == 'd' ||
                    key.UnicodeChar == '\r' || key.UnicodeChar == '\n')) {
            if (fw_maint_confirm("Delete selected Boot Option [Y-Yes N-No]: ",
                                 mrow)) {
                UINTN i;

                if (pend_count < FW_MENU_MAX) {
                    pending[pend_count++] = entries[selected].Option;
                }
                for (i = selected; i + 1U < boot_count; i++) {
                    entries[i] = entries[i + 1U];
                }
                if (boot_count > 0U) {
                    boot_count--;
                }
                if (selected >= boot_count && boot_count > 0U) {
                    selected = boot_count - 1U;
                }
            }
            dirty = 1;
        } else if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
            if (selected == boot_count + 1U) {
                fw_maint_commit_deletes(pending, pend_count);
                pend_count = 0;
            } else if (selected == boot_count + 2U) {
                fw_maint_help("Delete Menu Help Screen", help, 4U);
            } else {
                break;
            }
            dirty = 1;
        }
    }
    if (pend_count > 0U &&
        fw_maint_confirm("NVRAM Not updated. Save NVRAM? "
                         "[Y to save, N to ignore]",
                         fw_maint_msg_row(boot_count, 4U))) {
        fw_maint_commit_deletes(pending, pend_count);
    }
}

/* Boot from a File / console-device selection are implemented below. */
static void fw_maint_boot_from_file(void);
#define FW_CONSOLE_IN  0U
#define FW_CONSOLE_OUT 1U
#define FW_CONSOLE_ERR 2U

static void fw_maint_console_select(const CHAR8 *Header, UINTN Kind);

#define FW_MAINT_BOOTFILE  0U
#define FW_MAINT_ADD       1U
#define FW_MAINT_DELETE    2U
#define FW_MAINT_ORDER     3U
#define FW_MAINT_BOOTNEXT  4U
#define FW_MAINT_TIMEOUT   5U
#define FW_MAINT_CONOUT    6U
#define FW_MAINT_CONIN     7U
#define FW_MAINT_CONERR    8U
#define FW_MAINT_COLDRESET 9U
#define FW_MAINT_EXIT      10U

typedef struct {
    const CHAR8 *Label;
    UINT8 Action;
    UINT8 GapBefore;
} FW_MAINT_ITEM;

/* The sample indents every Main Menu entry by four spaces within the row. */
static const FW_MAINT_ITEM mMaintItems[] = {
    { "    Boot from a File",                     FW_MAINT_BOOTFILE,  0 },
    { "    Add a Boot Option",                    FW_MAINT_ADD,       0 },
    { "    Delete Boot Option(s)",                FW_MAINT_DELETE,    0 },
    { "    Change Boot Order",                    FW_MAINT_ORDER,     0 },
    { "    Manage BootNext setting",              FW_MAINT_BOOTNEXT,  1 },
    { "    Set Auto Boot TimeOut",                FW_MAINT_TIMEOUT,   0 },
    { "    Select Active Console Output Devices", FW_MAINT_CONOUT,    1 },
    { "    Select Active Console Input Devices",  FW_MAINT_CONIN,     0 },
    { "    Select Active Standard Error Devices", FW_MAINT_CONERR,    0 },
    { "    Cold Reset",                           FW_MAINT_COLDRESET, 1 },
    { "    Exit",                                 FW_MAINT_EXIT,      0 },
};

static void fw_boot_maint_run(void)
{
    UINTN count = sizeof(mMaintItems) / sizeof(mMaintItems[0]);
    UINTN selected = 0;
    BOOLEAN dirty = 1;

    for (;;) {
        EFI_INPUT_KEY key;
        UINTN i;
        UINTN row = FW_MAINT_TOP;

        if (dirty) {
            fw_maint_frame("Main Menu. Select an Operation");
            for (i = 0; i < count; i++) {
                if (mMaintItems[i].GapBefore) {
                    row++;
                }
                fw_menu_field8(row, mMaintItems[i].Label, i == selected);
                row++;
            }
            fw_menu_footer(row + 1U);
            dirty = 0;
        }
        fw_maint_key(&key);
        if (key.ScanCode == EFI_SCAN_UP) {
            if (selected > 0) { selected--; }   /* clamp, no wrap */
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_DOWN) {
            if (selected + 1U < count) { selected++; }
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_ESC) {
            return;
        } else if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n') {
            switch (mMaintItems[selected].Action) {
            case FW_MAINT_BOOTFILE:
                fw_maint_boot_from_file();
                break;
            case FW_MAINT_ADD:
                fw_maint_add_entry();
                break;
            case FW_MAINT_DELETE:
                fw_maint_delete_entry();
                break;
            case FW_MAINT_ORDER:
                fw_maint_change_order();
                break;
            case FW_MAINT_BOOTNEXT:
                fw_maint_bootnext();
                break;
            case FW_MAINT_TIMEOUT:
                fw_maint_set_timeout();
                break;
            case FW_MAINT_CONOUT:
                fw_maint_console_select("Select the Console Output Device(s)",
                                        FW_CONSOLE_OUT);
                break;
            case FW_MAINT_CONIN:
                fw_maint_console_select("Select the Console Input Device(s)",
                                        FW_CONSOLE_IN);
                break;
            case FW_MAINT_CONERR:
                fw_maint_console_select("Select the Standard Error Device",
                                        FW_CONSOLE_ERR);
                break;
            case FW_MAINT_COLDRESET:
                fw_reset_cold();
                break;
            case FW_MAINT_EXIT:
            default:
                return;
            }
            dirty = 1;
        }
    }
}

static void fw_maint_boot_from_file(void)
{
    fw_maint_browse(1);
}

/*
 * Console-device selection.  The synthetic ia64-vpc console is a single VGA
 * text device (output/error) with a PS/2 keyboard (input), chosen at launch,
 * so each of the three menus lists one device that stays active -- the sample
 * likewise refuses to deselect the last active console.  The list is drawn
 * with the reference's '*'/' ' active marker and the Save/Exit actions.
 */
/* --- Console device selection --------------------------------------------- */

#define FW_CONSOLE_DEV_MAX  16U
#define FW_CONSOLE_TEXT_MAX 64U

typedef struct {
    const UINT8 *Path;  /* one instance, without its End node */
    UINTN Length;
} FW_DP_INSTANCE;

static UINT16 fw_dp_node_length(const UINT8 *Node)
{
    return (UINT16)(Node[2] | ((UINT16)Node[3] << 8));
}

/* Split a multi-instance device path; returns the number of instances. */
static UINTN fw_dp_instances(const UINT8 *Path, UINTN Size,
                             FW_DP_INSTANCE *Out, UINTN Max)
{
    UINTN offset = 0;
    UINTN start = 0;
    UINTN n = 0;

    while (offset + 4U <= Size && n < Max) {
        UINT16 length = fw_dp_node_length(Path + offset);

        if (length < 4U || length > Size - offset) {
            break;
        }
        if (Path[offset] == 0x7fU) {
            Out[n].Path = Path + start;
            Out[n].Length = offset - start;
            n++;
            if (Path[offset + 1U] == 0xffU) {
                break;
            }
            start = offset + length;
        }
        offset += length;
    }
    return n;
}

static BOOLEAN fw_dp_bytes_equal(const UINT8 *A, const UINT8 *B, UINTN Length)
{
    UINTN i;

    for (i = 0; i < Length; i++) {
        if (A[i] != B[i]) {
            return 0;
        }
    }
    return 1;
}

static BOOLEAN fw_dp_instance_in(const FW_DP_INSTANCE *Item,
                                 const FW_DP_INSTANCE *List, UINTN Count)
{
    UINTN i;

    for (i = 0; i < Count; i++) {
        if (List[i].Length == Item->Length &&
            fw_dp_bytes_equal(List[i].Path, Item->Path, Item->Length)) {
            return 1;
        }
    }
    return 0;
}

/* The bytes before a terminal-type node: the console device itself. */
static UINTN fw_dp_device_length(const FW_DP_INSTANCE *Item)
{
    UINTN offset = 0;

    while (offset + 4U <= Item->Length) {
        UINT16 length = fw_dp_node_length(Item->Path + offset);

        if (Item->Path[offset] == 0x03U && Item->Path[offset + 1U] == 0x0aU) {
            return offset;
        }
        if (length < 4U) {
            break;
        }
        offset += length;
    }
    return Item->Length;
}

static void fw_dp_text_put(CHAR8 *Out, UINTN Cap, UINTN *Pos,
                           const CHAR8 *Text)
{
    while (*Text != 0 && *Pos + 1U < Cap) {
        Out[(*Pos)++] = *Text++;
    }
    Out[*Pos] = 0;
}

static void fw_dp_text_number(CHAR8 *Out, UINTN Cap, UINTN *Pos,
                              UINT64 Value, UINTN Base, UINTN Digits)
{
    CHAR8 buf[24];
    UINTN i = sizeof(buf) - 1U;

    buf[i] = 0;
    do {
        UINTN digit = (UINTN)(Value % Base);

        buf[--i] = (CHAR8)(digit < 10U ? '0' + digit : 'A' + digit - 10U);
        Value /= Base;
        if (Digits > 0) {
            Digits--;
        }
    } while ((Value != 0 || Digits != 0) && i > 0);
    fw_dp_text_put(Out, Cap, Pos, &buf[i]);
}

static UINT32 fw_dp_le32(const UINT8 *Bytes)
{
    return Bytes[0] | ((UINT32)Bytes[1] << 8) | ((UINT32)Bytes[2] << 16) |
           ((UINT32)Bytes[3] << 24);
}

static void fw_dp_text_guid(CHAR8 *Out, UINTN Cap, UINTN *Pos,
                            const UINT8 *Guid)
{
    UINTN i;

    fw_dp_text_number(Out, Cap, Pos, fw_dp_le32(Guid), 16, 8);
    fw_dp_text_put(Out, Cap, Pos, "-");
    fw_dp_text_number(Out, Cap, Pos, Guid[4] | ((UINT32)Guid[5] << 8), 16, 4);
    fw_dp_text_put(Out, Cap, Pos, "-");
    fw_dp_text_number(Out, Cap, Pos, Guid[6] | ((UINT32)Guid[7] << 8), 16, 4);
    for (i = 8; i < 16U; i++) {
        if (i == 8U || i == 10U) {
            fw_dp_text_put(Out, Cap, Pos, "-");
        }
        fw_dp_text_number(Out, Cap, Pos, Guid[i], 16, 2);
    }
}

/*
 * A device path in the notation of the sample's DevicePathToStr
 * (LIB/dpath.c): Acpi(PNP0501,0)/Uart(115200 N81)/VenMsg(Vt100), or
 * Acpi(HWP0002,100)/Pci(1|0)/Scsi(Pun0,Lun0)/HD(Part1,Sig...)/\EFI\X.EFI.
 */
static void fw_dp_text(const FW_DP_INSTANCE *Item, CHAR8 *Out, UINTN Cap)
{
    static const CHAR8 *const terminals[4] = {
        "PcAnsi", "Vt100", "Vt100+", "VtUtf8",
    };
    static const CHAR8 parity[] = "xNEOMS";
    static const CHAR8 *const stop[4] = { "D", "1", "1.5", "2" };
    UINTN offset = 0;
    UINTN pos = 0;

    Out[0] = 0;
    while (offset + 4U <= Item->Length) {
        const UINT8 *node = Item->Path + offset;
        UINT16 length = fw_dp_node_length(node);

        if (length < 4U) {
            break;
        }
        if (pos > 0 && Out[pos - 1U] != ',') {
            fw_dp_text_put(Out, Cap, &pos, "/");
        }
        if (node[0] == 0x02U && node[1] == 0x01U && length >= 12U) {
            UINT32 hid = node[4] | ((UINT32)node[5] << 8) |
                         ((UINT32)node[6] << 16) | ((UINT32)node[7] << 24);
            UINT32 uid = node[8] | ((UINT32)node[9] << 8) |
                         ((UINT32)node[10] << 16) | ((UINT32)node[11] << 24);
            /* EISA_PNP_ID: the compressed vendor below the product. */
            UINT16 vendor = (UINT16)hid;

            fw_dp_text_put(Out, Cap, &pos, "Acpi(");
            if ((vendor & 0x8000U) == 0 && ((vendor >> 10) & 31U) != 0) {
                CHAR8 name[4];

                name[0] = (CHAR8)('@' + ((vendor >> 10) & 31U));
                name[1] = (CHAR8)('@' + ((vendor >> 5) & 31U));
                name[2] = (CHAR8)('@' + (vendor & 31U));
                name[3] = 0;
                fw_dp_text_put(Out, Cap, &pos, name);
                fw_dp_text_number(Out, Cap, &pos, hid >> 16, 16, 4);
            } else {
                fw_dp_text_number(Out, Cap, &pos, hid, 16, 8);
            }
            fw_dp_text_put(Out, Cap, &pos, ",");
            fw_dp_text_number(Out, Cap, &pos, uid, 16, 1);
            fw_dp_text_put(Out, Cap, &pos, ")");
        } else if (node[0] == 0x01U && node[1] == 0x01U && length >= 6U) {
            fw_dp_text_put(Out, Cap, &pos, "Pci(");
            fw_dp_text_number(Out, Cap, &pos, node[5], 16, 1);
            fw_dp_text_put(Out, Cap, &pos, "|");
            fw_dp_text_number(Out, Cap, &pos, node[4], 16, 1);
            fw_dp_text_put(Out, Cap, &pos, ")");
        } else if (node[0] == 0x03U && node[1] == 0x0eU && length >= 19U) {
            UINT64 baud = 0;
            CHAR8 p[2];
            UINTN i;

            for (i = 0; i < 8U; i++) {
                baud |= (UINT64)node[8 + i] << (8U * i);
            }
            p[0] = node[17] < 6U ? parity[node[17]] : '?';
            p[1] = 0;
            fw_dp_text_put(Out, Cap, &pos, "Uart(");
            fw_dp_text_number(Out, Cap, &pos, baud, 10, 1);
            fw_dp_text_put(Out, Cap, &pos, " ");
            fw_dp_text_put(Out, Cap, &pos, p);
            fw_dp_text_number(Out, Cap, &pos, node[16], 10, 1);
            fw_dp_text_put(Out, Cap, &pos, node[18] < 4U ? stop[node[18]] : "?");
            fw_dp_text_put(Out, Cap, &pos, ")");
        } else if (node[0] == 0x03U && node[1] == 0x0aU && length >= 20U) {
            const CHAR8 *name = "?";
            UINTN i;

            for (i = 0; i < 4U; i++) {
                if (fw_dp_bytes_equal(node + 4, mTerminalTypeGuids[i], 16)) {
                    name = terminals[i];
                }
            }
            fw_dp_text_put(Out, Cap, &pos, "VenMsg(");
            if (name[0] == '?') {
                fw_dp_text_guid(Out, Cap, &pos, node + 4);
            } else {
                fw_dp_text_put(Out, Cap, &pos, name);
            }
            fw_dp_text_put(Out, Cap, &pos, ")");
        } else if ((node[0] == 0x01U || node[0] == 0x04U) &&
                   node[1] == (node[0] == 0x01U ? 0x04U : 0x03U) &&
                   length >= 20U) {
            fw_dp_text_put(Out, Cap, &pos,
                           node[0] == 0x01U ? "VenHw(" : "VenMedia(");
            fw_dp_text_guid(Out, Cap, &pos, node + 4);
            fw_dp_text_put(Out, Cap, &pos, ")");
        } else if (node[0] == 0x03U && node[1] == 0x02U && length >= 8U) {
            fw_dp_text_put(Out, Cap, &pos, "Scsi(Pun");
            fw_dp_text_number(Out, Cap, &pos, node[4] | ((UINT32)node[5] << 8),
                              16, 1);
            fw_dp_text_put(Out, Cap, &pos, ",Lun");
            fw_dp_text_number(Out, Cap, &pos, node[6] | ((UINT32)node[7] << 8),
                              16, 1);
            fw_dp_text_put(Out, Cap, &pos, ")");
        } else if (node[0] == 0x03U && node[1] == 0x01U && length >= 8U) {
            fw_dp_text_put(Out, Cap, &pos, node[4] ? "Ata(Secondary," :
                                                     "Ata(Primary,");
            fw_dp_text_put(Out, Cap, &pos, node[5] ? "Slave)" : "Master)");
        } else if (node[0] == 0x04U && node[1] == 0x01U && length >= 42U) {
            fw_dp_text_put(Out, Cap, &pos, "HD(Part");
            fw_dp_text_number(Out, Cap, &pos, fw_dp_le32(node + 4), 10, 1);
            if (node[41] == 2U) {
                fw_dp_text_put(Out, Cap, &pos, ",Sig");
                fw_dp_text_guid(Out, Cap, &pos, node + 24);
            } else if (node[41] == 1U) {
                fw_dp_text_put(Out, Cap, &pos, ",Sig");
                fw_dp_text_number(Out, Cap, &pos, fw_dp_le32(node + 24), 16, 8);
            } else {
                fw_dp_text_put(Out, Cap, &pos, ",MBRType=");
                fw_dp_text_number(Out, Cap, &pos, node[40], 16, 2);
                fw_dp_text_put(Out, Cap, &pos, ",SigType=");
                fw_dp_text_number(Out, Cap, &pos, node[41], 16, 2);
            }
            fw_dp_text_put(Out, Cap, &pos, ")");
        } else if (node[0] == 0x04U && node[1] == 0x02U && length >= 8U) {
            fw_dp_text_put(Out, Cap, &pos, "CDROM(Entry");
            fw_dp_text_number(Out, Cap, &pos, fw_dp_le32(node + 4), 16, 1);
            fw_dp_text_put(Out, Cap, &pos, ")");
        } else if (node[0] == 0x04U && node[1] == 0x04U) {
            CHAR8 ch[2];
            UINTN i;

            ch[1] = 0;
            for (i = 4; i + 1U < length; i += 2U) {
                UINT16 unit = (UINT16)(node[i] | (node[i + 1U] << 8));

                if (unit == 0) {
                    break;
                }
                ch[0] = unit < 0x80U ? (CHAR8)unit : '?';
                fw_dp_text_put(Out, Cap, &pos, ch);
            }
        } else if (node[0] == 0x7fU && node[1] == 0x01U) {
            fw_dp_text_put(Out, Cap, &pos, ",");
        } else {
            fw_dp_text_put(Out, Cap, &pos, "?(");
            fw_dp_text_number(Out, Cap, &pos, node[0], 16, 1);
            fw_dp_text_put(Out, Cap, &pos, ",");
            fw_dp_text_number(Out, Cap, &pos, node[1], 16, 1);
            fw_dp_text_put(Out, Cap, &pos, ")");
        }
        offset += length;
    }
}

void fw_device_path_text(const UINT8 *Path, UINTN Size, CHAR8 *Out, UINTN Cap)
{
    FW_DP_INSTANCE item;
    UINTN offset = 0;

    if (Cap == 0) {
        return;
    }
    while (offset + 4U <= Size) {
        UINT16 length = fw_dp_node_length(Path + offset);

        if ((Path[offset] == 0x7fU && Path[offset + 1U] == 0xffU) ||
            length < 4U) {
            break;
        }
        offset += length;
    }
    item.Path = Path;
    item.Length = offset;
    fw_dp_text(&item, Out, Cap);
}

static CHAR16 fw_console_var_names[3][7] = {
    { 'C', 'o', 'n', 'I', 'n', 0 },
    { 'C', 'o', 'n', 'O', 'u', 't', 0 },
    { 'E', 'r', 'r', 'O', 'u', 't', 0 },
};
static CHAR16 fw_console_dev_names[3][10] = {
    { 'C', 'o', 'n', 'I', 'n', 'D', 'e', 'v', 0 },
    { 'C', 'o', 'n', 'O', 'u', 't', 'D', 'e', 'v', 0 },
    { 'E', 'r', 'r', 'O', 'u', 't', 'D', 'e', 'v', 0 },
};

/* Read one console variable and split it; 0 instances if it is not set. */
static UINTN fw_console_read(CHAR16 *Name, UINT8 *Buffer,
                             FW_DP_INSTANCE *Out)
{
    UINTN size = NVRAM_VAR_DATA_MAX;
    UINT32 attr = 0;

    if (rs_get_variable(Name, (void *)mEfiGlobalVariableGuid, &attr, &size,
                        Buffer) != EFI_SUCCESS) {
        return 0;
    }
    return fw_dp_instances(Buffer, size, Out, FW_CONSOLE_DEV_MAX);
}

/* Write the active instances as one multi-instance device path. */
static void fw_console_save(UINTN Kind, const FW_DP_INSTANCE *Devs,
                            const BOOLEAN *Active, UINTN Count)
{
    static UINT8 out[NVRAM_VAR_DATA_MAX];
    UINTN size = 0;
    UINTN last = Count;
    UINTN i;

    for (i = 0; i < Count; i++) {
        if (Active[i]) {
            last = i;
        }
    }
    for (i = 0; i < Count; i++) {
        if (!Active[i] || size + Devs[i].Length + 4U > sizeof(out)) {
            continue;
        }
        fw_copy_mem(out + size, Devs[i].Path, Devs[i].Length);
        size += Devs[i].Length;
        out[size] = 0x7fU;
        out[size + 1U] = i == last ? 0xffU : 0x01U;
        out[size + 2U] = 4U;
        out[size + 3U] = 0;
        size += 4U;
    }
    (void)rs_set_variable(fw_console_var_names[Kind],
                          (void *)mEfiGlobalVariableGuid, FW_VAR_NV_BS_RT,
                          size, size != 0 ? out : NULL);
}

/*
 * Select Active Console Input/Output/Standard Error Devices, as the EFI
 * 1.10 sample's Maint/console.c: each instance of the Dev variable, with a
 * "*" on those in the console variable.  Enter toggles one; a device takes
 * one terminal type only, across ConIn, ConOut and ErrOut
 * (CheckIfSelectionAllowed).  "Save Settings to NVRAM" writes the variable.
 */
static void fw_maint_console_select(const CHAR8 *Header, UINTN Kind)
{
    static const CHAR8 *const spec[] = {
        "Save Settings to NVRAM", "Exit",
    };
    static const CHAR8 *const active_text[3] = {
        "Active Input Device. ", "Active Output Device. ",
        "Active Standard Error Device.",
    };
    static UINT8 dev_buf[NVRAM_VAR_DATA_MAX];
    static UINT8 var_buf[3][NVRAM_VAR_DATA_MAX];
    static FW_DP_INSTANCE devs[FW_CONSOLE_DEV_MAX];
    static FW_DP_INSTANCE vars[3][FW_CONSOLE_DEV_MAX];
    BOOLEAN active[FW_CONSOLE_DEV_MAX];
    UINTN var_count[3];
    UINTN dev_count;
    UINTN selected = 0;
    UINTN top = 0;
    BOOLEAN dirty = 1;
    BOOLEAN changed = 0;
    UINTN i;

    dev_count = fw_console_read(fw_console_dev_names[Kind], dev_buf, devs);
    for (i = 0; i < 3U; i++) {
        var_count[i] = fw_console_read(fw_console_var_names[i], var_buf[i],
                                       vars[i]);
    }
    for (i = 0; i < dev_count; i++) {
        active[i] = fw_dp_instance_in(&devs[i], vars[Kind], var_count[Kind]);
    }

    for (;;) {
        UINTN rows = fw_maint_list_rows(2U, FW_MAINT_FOOTER_OPTIONS);
        UINTN shown;
        UINTN mrow;
        EFI_INPUT_KEY key;

        top = fw_menu_scroll(top, selected, dev_count, rows);
        shown = fw_menu_min(dev_count - top, rows);
        mrow = fw_maint_msg_row(dev_count, 2U);
        if (dirty) {
            UINTN row = FW_MAINT_TOP;

            /*
             * The console-select header is yellow like every other menu.
             * The sample's console Header string omits %E, but the menu
             * framework prints it right after PrintBanner(), which leaves
             * the attribute at %E/yellow (its banner never resets to %N),
             * so the header inherits yellow (Maint/menu.c PrintBanner +
             * Print(Menu->Header)).
             */
            fw_maint_frame_ex(Header, FW_MENU_ATTR_HEADER);
            for (i = top; i < top + shown; i++, row++) {
                CHAR8 text[FW_CONSOLE_TEXT_MAX + 2U];

                text[0] = active[i] ? '*' : ' ';
                text[1] = ' ';
                fw_dp_text(&devs[i], text + 2, FW_CONSOLE_TEXT_MAX);
                fw_menu_field8(row, text, i == selected);
            }
            row++;
            for (i = 0; i < 2U; i++, row++) {
                fw_menu_field8(row, spec[i], dev_count + i == selected);
            }
            fw_menu_footer(row + 1U);
            if (selected < dev_count) {
                UINTN k;

                fw_menu_at(FW_MENU_COL, row + 2U);
                for (k = 0; k < 3U; k++) {
                    if (k == Kind ? active[selected] :
                        fw_dp_instance_in(&devs[selected], vars[k],
                                          var_count[k])) {
                        efi_conout_ascii(active_text[k]);
                    }
                }
            }
            dirty = 0;
        }
        fw_maint_key(&key);
        if (key.ScanCode == EFI_SCAN_UP) {
            if (selected > 0) { selected--; }   /* clamp, no wrap */
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_DOWN) {
            if (selected + 1U < dev_count + 2U) { selected++; }
            dirty = 1;
        } else if (key.ScanCode == EFI_SCAN_ESC) {
            break;
        } else if (key.UnicodeChar == '\r' || key.UnicodeChar == '\n' ||
                   key.UnicodeChar == ' ') {
            if (selected < dev_count) {
                FW_DP_INSTANCE *pick = &devs[selected];
                UINTN device = fw_dp_device_length(pick);
                BOOLEAN allowed = 1;
                UINTN k;

                for (k = 0; !active[selected] && k < 3U; k++) {
                    const FW_DP_INSTANCE *list = k == Kind ? devs : vars[k];
                    UINTN count = k == Kind ? dev_count : var_count[k];
                    UINTN j;

                    for (j = 0; j < count; j++) {
                        if ((k == Kind && (j == selected || !active[j])) ||
                            fw_dp_device_length(&list[j]) != device ||
                            !fw_dp_bytes_equal(list[j].Path, pick->Path,
                                               device)) {
                            continue;
                        }
                        if (list[j].Length != pick->Length ||
                            !fw_dp_bytes_equal(list[j].Path, pick->Path,
                                               pick->Length)) {
                            allowed = 0;
                        }
                    }
                }
                if (allowed) {
                    active[selected] = !active[selected];
                    changed = 1;
                } else {
                    fw_maint_status("This device is active with another "
                                    "terminal type.  Press any key...", mrow);
                }
            } else if (selected == dev_count) {
                fw_console_save(Kind, devs, active, dev_count);
                var_count[Kind] = fw_console_read(fw_console_var_names[Kind],
                                                  var_buf[Kind], vars[Kind]);
                changed = 0;
            } else {
                break;
            }
            dirty = 1;
        }
    }
    if (changed) {
        /* Exit with unsaved changes asks, as the sample does. */
        if (fw_maint_confirm("NVRAM Not updated. Save NVRAM? "
                             "[Y to save, N to ignore]",
                             fw_maint_msg_row(dev_count, 2U))) {
            fw_console_save(Kind, devs, active, dev_count);
        }
    }
}

EFI_STATUS fw_console_read_key(EFI_INPUT_KEY *key)
{
    return mConInProto.ReadKeyStroke(&mConInProto, key);
}

EFI_STATUS fw_console_clear(VOID)
{
    return mConOutProto.ClearScreen(&mConOutProto);
}

BOOLEAN fw_boot_services_exited(VOID)
{
    return mBootServicesExited;
}

EFI_STATUS fw_load_image(BOOLEAN boot_policy, VOID *device_path,
                         EFI_HANDLE *image)
{
    return mBootServices.LoadImage(boot_policy, mImageHandle, device_path,
                                   NULL, 0, image);
}

EFI_STATUS fw_start_image(EFI_HANDLE image)
{
    return mBootServices.StartImage(image, NULL, NULL);
}

EFI_STATUS fw_unload_image(EFI_HANDLE image)
{
    return mBootServices.UnloadImage(image);
}

EFI_STATUS fw_set_watchdog_timeout(UINTN timeout_seconds)
{
    return mBootServices.SetWatchdogTimer(timeout_seconds, 0, 0, NULL);
}

void fw_set_sal_loader_handoff_pending(BOOLEAN pending)
{
    mSalLoaderHandoffPending = pending;
}

UINTN fw_partition_count(VOID)
{
    UINTN count = 0;
    UINTN index;

    for (index = 0; index < FW_ARRAY_SIZE(mPartitions); index++) {
        if (mPartitions[index].in_use) {
            count++;
        }
    }
    return count;
}

UINTN fw_processor_count(VOID)
{
    return fw_guest_processor_count();
}

UINT64 fw_installed_ram_size(VOID)
{
    return fw_guest_ram_size();
}

UINT32 fw_graphics_width(VOID)
{
    return mGraphicsWidth;
}

UINT32 fw_graphics_height(VOID)
{
    return mGraphicsHeight;
}

const CHAR8 *fw_storage_description(BOOLEAN boot_device)
{
    FW_STORAGE_DEVICE *device = boot_device ?
        &mBootStorageDevice : &mDiskStorageDevice;

    if (!storage_device_present(device)) {
        return "none";
    }
    if (device->Kind == FW_STORAGE_SCSI) {
        return storage_is_cd(device) ? "SCSI optical" : "SCSI disk";
    }
    if (device->Kind == FW_STORAGE_AHCI) {
        return storage_is_cd(device) ? "SATA optical" : "SATA disk";
    }
    return storage_is_cd(device) ? "IDE optical" : "IDE disk";
}

void fw_reset_cold(VOID)
{
    rs_reset_system(EFI_RESET_COLD, EFI_SUCCESS, 0, NULL);
}

#include "fw-boot-shell.h"

