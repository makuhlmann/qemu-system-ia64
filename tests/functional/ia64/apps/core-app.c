/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Rules of the EFI 1.10 boot services (chapter 5) and runtime services
 * (chapter 6) at their edges: handle database, images, events and variables.
 */

#include "ia64-test.h"

#define TEST_TPL_HIGH_LEVEL     31U
#define TEST_EVENT_COUNT        40U
#define TEST_NOTIFY_LOOPS       2100U

typedef struct {
    UINT8 Type;
    UINT8 SubType;
    UINT8 Length[2];
} TEST_DEVICE_PATH;

static UINT8 loaded_image_guid[16] = IA64_GUID_LOADED_IMAGE;
static UINT8 device_path_guid[16] = IA64_GUID_DEVICE_PATH;
static UINT8 block_io_guid[16] = IA64_GUID_BLOCK_IO;
static UINT8 file_system_guid[16] = IA64_GUID_SIMPLE_FILE_SYSTEM;
static UINT8 driver_binding_guid[16] = IA64_GUID_DRIVER_BINDING;
static UINT8 global_variable_guid[16] = {
    0x61, 0xdf, 0xe4, 0x8b, 0xca, 0x93, 0xd2, 0x11,
    0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c,
};
static UINT8 test_guid[16] = {
    0x51, 0x45, 0x4d, 0x55, 0x49, 0x41, 0x36, 0x34,
    0x43, 0x4f, 0x52, 0x45, 0x41, 0x50, 0x50, 0x31,
};
static UINT8 second_guid[16] = {
    0x51, 0x45, 0x4d, 0x55, 0x49, 0x41, 0x36, 0x34,
    0x43, 0x4f, 0x52, 0x45, 0x41, 0x50, 0x50, 0x32,
};

static EFI_BOOT_SERVICES *bs;
static EFI_RUNTIME_SERVICES *rs;
static EFI_HANDLE image;
static UINT8 interface_a;
static UINT8 interface_b;

/* What a notify function found, and the driver's calls so far. */
static UINTN notify_count;
static UINTN notify_starts;
static BOOLEAN notify_second;
static EFI_HANDLE notify_handle;
static UINTN driver_starts;
static UINTN driver_stops;

static VOID count_notify(EFI_EVENT Event, VOID *Context)
{
    VOID *interface;

    (void)Event;
    (void)Context;
    notify_count++;
    notify_starts = driver_starts;
    notify_second = notify_handle != NULL &&
        bs->HandleProtocol(notify_handle, second_guid, &interface) ==
            EFI_SUCCESS;
}

static EFI_STATUS driver_supported(EFI_DRIVER_BINDING_PROTOCOL *This,
                                   EFI_HANDLE Controller, VOID *Path)
{
    VOID *interface;
    EFI_STATUS st;

    (void)Path;
    st = bs->OpenProtocol(Controller, test_guid, &interface,
                          This->DriverBindingHandle, Controller,
                          EFI_OPEN_PROTOCOL_BY_DRIVER);
    if (st == EFI_SUCCESS) {
        bs->CloseProtocol(Controller, test_guid, This->DriverBindingHandle,
                          Controller);
    }
    return st;
}

static EFI_STATUS driver_start(EFI_DRIVER_BINDING_PROTOCOL *This,
                               EFI_HANDLE Controller, VOID *Path)
{
    VOID *interface;

    (void)Path;
    driver_starts++;
    return bs->OpenProtocol(Controller, test_guid, &interface,
                            This->DriverBindingHandle, Controller,
                            EFI_OPEN_PROTOCOL_BY_DRIVER);
}

static EFI_STATUS driver_stop(EFI_DRIVER_BINDING_PROTOCOL *This,
                              EFI_HANDLE Controller, UINTN ChildCount,
                              EFI_HANDLE *Children)
{
    (void)ChildCount;
    (void)Children;
    driver_stops++;
    return bs->CloseProtocol(Controller, test_guid, This->DriverBindingHandle,
                             Controller);
}

static EFI_DRIVER_BINDING_PROTOCOL driver = {
    driver_supported, driver_start, driver_stop, 0x10, NULL, NULL,
};

static UINTN node_length(const TEST_DEVICE_PATH *Node)
{
    return Node->Length[0] | (UINTN)Node->Length[1] << 8;
}

static UINT8 *put_node(UINT8 *Path, UINT8 Type, UINT8 SubType, UINTN Length)
{
    Path[0] = Type;
    Path[1] = SubType;
    Path[2] = (UINT8)Length;
    Path[3] = (UINT8)(Length >> 8);
    return Path + 4;
}

static UINT8 *put_file(UINT8 *Path, const char *Name)
{
    UINTN chars = ia64_ascii_len(Name) + 1U;
    UINTN i;

    Path = put_node(Path, 4, 4, 4U + 2U * chars);
    for (i = 0; i < chars; i++) {
        Path[2U * i] = (UINT8)Name[i];
        Path[2U * i + 1U] = 0;
    }
    return Path + 2U * chars;
}

static UINTN put_string(CHAR16 *Buffer, const char *Text)
{
    UINTN i = 0;

    do {
        Buffer[i] = (UINT8)Text[i];
    } while (Text[i++] != 0);
    return i;
}

static VOID drivers_cases(IA64_TEST_CONTEXT *Test)
{
    EFI_HANDLE controller = NULL;
    EFI_HANDLE binding = NULL;
    EFI_EVENT event = NULL;
    VOID *registration = NULL;
    VOID *interface = NULL;
    EFI_STATUS st;

    st = bs->InstallProtocolInterface(&controller, test_guid, 0, &interface_a);
    driver.ImageHandle = image;
    if (st == EFI_SUCCESS) {
        st = bs->InstallProtocolInterface(&binding, driver_binding_guid, 0,
                                          &driver);
        driver.DriverBindingHandle = binding;
    }
    if (st == EFI_SUCCESS) {
        st = bs->CreateEvent(EVT_NOTIFY_SIGNAL, TPL_CALLBACK, count_notify,
                             NULL, &event);
    }
    if (st == EFI_SUCCESS) {
        st = bs->RegisterProtocolNotify(test_guid, event, &registration);
    }
    if (st == EFI_SUCCESS) {
        st = bs->ConnectController(controller, NULL, NULL, 0);
    }
    if (st != EFI_SUCCESS || driver_starts != 1) {
        ia64_test_fail(Test, "reinstall-connects", st, "setup");
        return;
    }

    /* Uninstall, install, ConnectController, then the notifies (5.3.1). */
    notify_count = 0;
    st = bs->ReinstallProtocolInterface(controller, test_guid, &interface_a,
                                        &interface_b);
    ia64_test_check(Test, "reinstall-connects",
                    st == EFI_SUCCESS && driver_stops == 1 &&
                        driver_starts == 2 && notify_count == 1 &&
                        notify_starts == 2,
                    st, "driver-not-started-before-notify");

    /* An open that no Stop() closes keeps the interface, and the driver. */
    st = bs->OpenProtocol(controller, test_guid, &interface, image, binding,
                          EFI_OPEN_PROTOCOL_BY_CHILD_CONTROLLER);
    if (st == EFI_SUCCESS) {
        st = bs->UninstallProtocolInterface(controller, test_guid,
                                            &interface_b);
    }
    ia64_test_check(Test, "uninstall-refused-connects",
                    st == EFI_ACCESS_DENIED && driver_stops == 2 &&
                        driver_starts == 3,
                    st, "driver-not-started-again");
    bs->CloseProtocol(controller, test_guid, image, binding);

    st = bs->DisconnectController(controller, image, NULL);
    ia64_test_check(Test, "disconnect-other-handle",
                    st == EFI_SUCCESS && driver_stops == 2, st,
                    "handle-without-driver-binding");

    st = bs->DisconnectController(controller, NULL, NULL);
    if (st == EFI_SUCCESS) {
        st = bs->UninstallProtocolInterface(binding, driver_binding_guid,
                                            &driver);
    }
    if (st == EFI_SUCCESS) {
        st = bs->UninstallProtocolInterface(controller, test_guid,
                                            &interface_b);
    }
    bs->CloseEvent(event);
    ia64_test_check(Test, "driver-cleanup", st == EFI_SUCCESS, st,
                    "uninstall");
}

static VOID notify_cases(IA64_TEST_CONTEXT *Test)
{
    static UINT8 path_a[64];
    EFI_HANDLE handle = NULL;
    EFI_HANDLE found = NULL;
    EFI_EVENT event = NULL;
    VOID *registration = NULL;
    VOID *interface = NULL;
    UINTN size = sizeof(found);
    UINTN i;
    EFI_STATUS st;

    st = bs->CreateEvent(EVT_NOTIFY_SIGNAL, TPL_CALLBACK, count_notify, NULL,
                         &event);
    if (st == EFI_SUCCESS) {
        st = bs->RegisterProtocolNotify(test_guid, event, &registration);
    }
    /* More installations than a log of them could hold. */
    for (i = 0; i < TEST_NOTIFY_LOOPS && st == EFI_SUCCESS; i++) {
        handle = NULL;
        st = bs->InstallProtocolInterface(&handle, test_guid, 0, &interface_a);
        if (st == EFI_SUCCESS) {
            st = bs->UninstallProtocolInterface(handle, test_guid,
                                                &interface_a);
        }
    }
    if (st == EFI_SUCCESS) {
        st = bs->LocateHandle(EFI_LOCATE_BY_REGISTER_NOTIFY, NULL,
                              registration, &size, &found);
    }
    ia64_test_check(Test, "notify-forgets-uninstalled", st == EFI_NOT_FOUND,
                    st, "handle-returned");

    handle = NULL;
    size = sizeof(found);
    st = bs->InstallProtocolInterface(&handle, test_guid, 0, &interface_a);
    if (st == EFI_SUCCESS) {
        st = bs->LocateHandle(EFI_LOCATE_BY_REGISTER_NOTIFY, NULL,
                              registration, &size, &found);
    }
    ia64_test_check(Test, "notify-finds-new",
                    st == EFI_SUCCESS && found == handle, st, "locate");

    st = bs->ReinstallProtocolInterface(handle, test_guid, &interface_a,
                                        &interface_b);
    if (st == EFI_SUCCESS) {
        st = bs->LocateProtocol(NULL, registration, &interface);
    }
    ia64_test_check(Test, "locate-protocol-registration",
                    st == EFI_SUCCESS && interface == &interface_b, st,
                    "protocol-of-registration");
    bs->UninstallProtocolInterface(handle, test_guid, &interface_b);

    /* The notify function finds both interfaces of one call. */
    put_node(put_node(path_a, 1, 4, 20) + 16, 0x7f, 0xff, 4);
    st = bs->InstallProtocolInterface(&notify_handle, device_path_guid, 0,
                                      path_a);
    notify_count = 0;
    notify_second = 0;
    if (st == EFI_SUCCESS) {
        st = bs->InstallMultipleProtocolInterfaces(
            &notify_handle, test_guid, &interface_a, second_guid,
            &interface_b, NULL);
    }
    ia64_test_check(Test, "install-multiple-notify",
                    st == EFI_SUCCESS && notify_count == 1 && notify_second,
                    st, "second-interface-missing");

    st = bs->InstallMultipleProtocolInterfaces(
        &notify_handle, device_path_guid, path_a, NULL);
    ia64_test_check(Test, "install-multiple-device-path",
                    st == EFI_ALREADY_STARTED, st, "same-handle");
    bs->UninstallMultipleProtocolInterfaces(
        notify_handle, test_guid, &interface_a, second_guid, &interface_b,
        device_path_guid, path_a, NULL);
    notify_handle = NULL;
    bs->CloseEvent(event);
}

static VOID event_cases(IA64_TEST_CONTEXT *Test)
{
    static EFI_EVENT events[TEST_EVENT_COUNT];
    EFI_EVENT event = NULL;
    UINTN made;
    UINTN i;
    EFI_STATUS st;

    st = bs->CreateEvent(EVT_NOTIFY_SIGNAL, TEST_TPL_HIGH_LEVEL, count_notify,
                         NULL, &event);
    notify_count = 0;
    if (st == EFI_SUCCESS) {
        bs->SignalEvent(event);
        bs->CloseEvent(event);
    }
    ia64_test_check(Test, "event-tpl-high-level",
                    st == EFI_SUCCESS && notify_count == 1, st, "create");

    for (made = 0; made < TEST_EVENT_COUNT; made++) {
        st = bs->CreateEvent(EVT_TIMER, 0, NULL, NULL, &events[made]);
        if (st != EFI_SUCCESS) {
            break;
        }
    }
    for (i = 0; i < made; i++) {
        bs->CloseEvent(events[i]);
    }
    ia64_test_check(Test, "event-count", made == TEST_EVENT_COUNT, st,
                    "40-events");
}

static VOID image_cases(IA64_TEST_CONTEXT *Test)
{
    static UINT8 path[512];
    EFI_LOADED_IMAGE_PROTOCOL *loaded = NULL;
    TEST_DEVICE_PATH *device = NULL;
    TEST_DEVICE_PATH *drive = NULL;
    EFI_HANDLE handle = NULL;
    VOID *rest;
    UINTN offset = 0;
    UINT8 *end;
    EFI_STATUS st;

    st = bs->HandleProtocol(image, loaded_image_guid, (VOID **)&loaded);
    if (st == EFI_SUCCESS) {
        st = bs->HandleProtocol(loaded->DeviceHandle, device_path_guid,
                                (VOID **)&device);
    }
    if (st != EFI_SUCCESS) {
        ia64_test_fail(Test, "load-image-two-nodes", st, "device-path");
        return;
    }
    for (;;) {
        TEST_DEVICE_PATH *node =
            (TEST_DEVICE_PATH *)((UINT8 *)device + offset);

        if (node->Type == 0x7f) {
            break;
        }
        if (node->Type == 4 && node->SubType == 1) {
            drive = node;
        }
        ia64_copy(path + offset, node, node_length(node));
        offset += node_length(node);
    }

    end = put_file(path + offset, "\\EFI\\BOOT");
    put_node(end, 0x7f, 0xff, 4);
    st = bs->LoadImage(0, image, path, NULL, 0, &handle);
    ia64_test_check(Test, "load-image-directory", st == EFI_UNSUPPORTED, st,
                    "directory");
    put_node(put_file(end, "NOSUCH.EFI"), 0x7f, 0xff, 4);
    st = bs->LoadImage(0, image, path, NULL, 0, &handle);
    ia64_test_check(Test, "load-image-two-nodes", st == EFI_NOT_FOUND, st,
                    "file-below-directory");

    /* The short forms belong to the boot manager (3.1). */
    put_node(put_file(path, "\\EFI\\BOOT\\BOOTIA64.EFI"), 0x7f, 0xff, 4);
    rest = path;
    st = bs->LocateDevicePath(file_system_guid, &rest, &handle);
    ia64_test_check(Test, "locate-path-file-only", st == EFI_NOT_FOUND, st,
                    "short-form");
    if (drive == NULL) {
        ia64_test_fail(Test, "locate-path-drive-only", EFI_NOT_FOUND,
                       "no-hard-drive-node");
        return;
    }
    ia64_copy(path, drive, node_length(drive));
    put_node(path + node_length(drive), 0x7f, 0xff, 4);
    rest = path;
    st = bs->LocateDevicePath(file_system_guid, &rest, &handle);
    ia64_test_check(Test, "locate-path-drive-only", st == EFI_NOT_FOUND, st,
                    "short-form");
}

static VOID misc_cases(IA64_TEST_CONTEXT *Test)
{
    EFI_PHYSICAL_ADDRESS pages = 0;
    UINT64 count[2] = { 0, 0 };
    UINT32 crc = 0;
    UINT32 high = 0;
    BOOLEAN flags[2];
    EFI_TIME time;
    EFI_STATUS st;

    st = bs->CalculateCrc32(&crc, 0, &crc);
    if (st == EFI_INVALID_PARAMETER) {
        st = bs->CalculateCrc32(NULL, 0, &crc);
    }
    ia64_test_check(Test, "crc-parameters", st == EFI_INVALID_PARAMETER, st,
                    "size-0");

    st = bs->AllocatePages(AllocateAnyPages, EfiLoaderData, 1ULL << 40,
                           &pages);
    ia64_test_check(Test, "pages-out-of-resources",
                    st == EFI_OUT_OF_RESOURCES, st, "4-petabytes");

    /* The high half counts the resets and is never the low half's. */
    st = bs->GetNextMonotonicCount(&count[0]);
    if (st == EFI_SUCCESS) {
        st = bs->GetNextMonotonicCount(&count[1]);
    }
    ia64_test_check(Test, "monotonic-high",
                    st == EFI_SUCCESS && count[0] >> 32 != 0 &&
                        count[1] == count[0] + 1U, st, "high-half-0");
    st = rs->GetNextHighMonotonicCount(&high);
    ia64_test_check(Test, "monotonic-high-at-boot", st == EFI_UNSUPPORTED, st,
                    "runtime-only");

    st = rs->GetWakeupTime(&flags[0], &flags[1], &time);
    if (st == EFI_UNSUPPORTED) {
        st = rs->SetWakeupTime(0, NULL);
    }
    ia64_test_check(Test, "wakeup-time", st == EFI_UNSUPPORTED, st,
                    "no-wakeup-timer");
}

static VOID variable_cases(IA64_TEST_CONTEXT *Test, BOOLEAN Sdv)
{
    const UINT32 volatile_access =
        EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS;
    static CHAR16 name[64];
    static CHAR16 next[64];
    UINT8 next_guid[16];
    UINT8 value = 0x5a;
    UINT8 data[64];
    UINT32 attributes = 0;
    UINTN size = sizeof(data);
    BOOLEAN listed = 0;
    EFI_STATUS st;

    put_string(name, "PlatformLang");
    st = rs->GetVariable(name, global_variable_guid, &attributes, &size, data);
    ia64_test_check(Test, "no-platform-lang", st == EFI_NOT_FOUND, st,
                    "not-in-efi-1.10");

    /* EDD30 is the SDV firmware's; the rx2600's has none. */
    next[0] = 0;
    for (;;) {
        size = sizeof(next);
        if (rs->GetNextVariableName(&size, next, next_guid) != EFI_SUCCESS) {
            break;
        }
        if (next[0] == 'E' && next[1] == 'D' && next[2] == 'D' &&
            ia64_bytes_equal(next_guid, block_io_guid, sizeof(next_guid))) {
            listed = 1;
        }
    }
    put_string(name, "EDD30");
    size = sizeof(data);
    st = rs->GetVariable(name, block_io_guid, &attributes, &size, data);
    ia64_test_check(Test, "edd30",
                    Sdv ? st == EFI_SUCCESS && listed && size == 1 &&
                              attributes == (EFI_VARIABLE_NON_VOLATILE |
                                             EFI_VARIABLE_BOOTSERVICE_ACCESS) :
                          st == EFI_NOT_FOUND && !listed,
                    st, "board-variable");

    /* The console input: the rx2600's UART, or the SDV's PS/2 keyboard. */
    put_string(name, "ConIn");
    size = sizeof(data);
    st = rs->GetVariable(name, global_variable_guid, &attributes, &size, data);
    ia64_test_check(Test, "console-input",
                    st == EFI_SUCCESS && size > 8 && data[0] == 2 &&
                        data[6] == (Sdv ? 0x03 : 0x01) &&
                        data[7] == (Sdv ? 0x03 : 0x05),
                    st, "acpi-hid");

    /* The rx2600 and the SDV both take the new attributes. */
    put_string(name, "CoreAppAttributes");
    st = rs->SetVariable(name, test_guid,
                         volatile_access | EFI_VARIABLE_NON_VOLATILE, 1,
                         &value);
    if (st == EFI_SUCCESS) {
        st = rs->SetVariable(name, test_guid, volatile_access, 1, &value);
    }
    if (st == EFI_SUCCESS) {
        size = sizeof(data);
        st = rs->GetVariable(name, test_guid, &attributes, &size, data);
    }
    ia64_test_check(Test, "variable-new-attributes",
                    st == EFI_SUCCESS && attributes == volatile_access &&
                        size == 1 && data[0] == value, st, "rewrite");
    rs->SetVariable(name, test_guid, 0, 0, NULL);
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    IA64_TEST_CONTEXT test = { SystemTable, "core", 0, 0, 0 };
    UINT32 cpu_family;

    image = ImageHandle;
    bs = SystemTable->BootServices;
    rs = SystemTable->RuntimeServices;
    {
        UINT64 version;

        /* The original Itanium is family 7: the 460GX board. */
        __asm__ volatile ("mov %0=cpuid[%1]" : "=r" (version) : "r" (3UL));
        cpu_family = (UINT32)(version >> 24 & 0xffU);
    }

    drivers_cases(&test);
    notify_cases(&test);
    event_cases(&test);
    image_cases(&test);
    misc_cases(&test);
    variable_cases(&test, cpu_family == 7U);
    ia64_test_done(&test);
    return EFI_SUCCESS;
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
