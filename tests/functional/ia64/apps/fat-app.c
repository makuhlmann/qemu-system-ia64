/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Writes to the FAT volume that this application comes from.  The test script
 * then checks the structure and the contents of the volume.
 */
#include "ia64-test.h"

#define READ    EFI_FILE_MODE_READ
#define WRITE   (EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE)
#define CREATE  (WRITE | EFI_FILE_MODE_CREATE)
#define PATTERN_SIZE 50000U

typedef EFI_FILE_PROTOCOL FILE;

static IA64_TEST_CONTEXT mTest;
static EFI_BOOT_SERVICES *mBs;
static FILE *mRoot;
static UINT64 mInfoBuffer[128];
static UINT8 mData[4U * PATTERN_SIZE];

static UINT8 mFileInfoGuid[16] = IA64_GUID_FILE_INFO;
static UINT8 mSystemInfoGuid[16] = IA64_GUID_FILE_SYSTEM_INFO;
static UINT8 mLabelGuid[16] = IA64_GUID_FILE_SYSTEM_VOLUME_LABEL;

/* The first call in a case that did not give its expected result. */
static UINTN mLine;
static EFI_STATUS mStatus;

static BOOLEAN expect(UINTN Line, EFI_STATUS Status, EFI_STATUS Expected)
{
    if (Status != Expected && mLine == 0) {
        mLine = Line;
        mStatus = Status;
    }
    return Status == Expected;
}

#define EXPECT(Call, Expected) expect(__LINE__, (Call), (Expected))
#define OK(Call)               EXPECT(Call, EFI_SUCCESS)
#define CHECK(Condition)       OK((Condition) ? EFI_SUCCESS : EFI_ABORTED)

static VOID finish(const char *Case)
{
    char line[] = "line-0000";
    UINTN i;

    for (i = 8; i > 4U; i--, mLine /= 10U) {
        line[i] = (char)('0' + mLine % 10U);
    }
    ia64_test_check(&mTest, Case, mStatus == EFI_SUCCESS, mStatus, line);
    mStatus = EFI_SUCCESS;
    mLine = 0;
}

static UINTN copy_name(CHAR16 *To, const char *Name)
{
    UINTN i;

    for (i = 0; Name[i] != 0; i++) {
        To[i] = (UINT8)Name[i];
    }
    To[i] = 0;
    return i;
}

static EFI_STATUS open_attr(FILE *Base, FILE **File, const char *Name,
                            UINT64 Mode, UINT64 Attributes)
{
    CHAR16 name[300];

    copy_name(name, Name);
    *File = NULL;
    return Base->Open(Base, File, name, Mode, Attributes);
}

static EFI_STATUS open(FILE **File, const char *Name, UINT64 Mode)
{
    return open_attr(mRoot, File, Name, Mode, 0);
}

/* The status of an open of which no handle must stay. */
static EFI_STATUS try_open(const char *Name, UINT64 Mode)
{
    FILE *file;
    EFI_STATUS status = open(&file, Name, Mode);

    if (file != NULL) {
        (void)file->Close(file);
    }
    return status;
}

static EFI_STATUS try_delete(const char *Name)
{
    FILE *file;
    EFI_STATUS status = open(&file, Name, WRITE);

    return status == EFI_SUCCESS ? file->Delete(file) : status;
}

static EFI_FILE_INFO *info(FILE *File)
{
    UINTN size = sizeof(mInfoBuffer);

    mBs->SetMem(mInfoBuffer, sizeof(mInfoBuffer), 0);
    OK(File->GetInfo(File, mFileInfoGuid, &size, mInfoBuffer));
    return (EFI_FILE_INFO *)mInfoBuffer;
}

static EFI_STATUS set_info(FILE *File, EFI_FILE_INFO *Info)
{
    return File->SetInfo(File, mFileInfoGuid, sizeof(mInfoBuffer), Info);
}

static EFI_STATUS set_size(FILE *File, UINT64 Size)
{
    EFI_FILE_INFO *file_info = info(File);

    file_info->FileSize = Size;
    return set_info(File, file_info);
}

static EFI_STATUS rename(FILE *File, const char *Name)
{
    EFI_FILE_INFO *file_info = info(File);

    copy_name(file_info->FileName, Name);
    return set_info(File, file_info);
}

static BOOLEAN name_is(const CHAR16 *Name, const char *Expected)
{
    UINTN i;

    for (i = 0; Expected[i] != 0 && Name[i] == (UINT8)Expected[i]; i++) {
    }
    return Name[i] == (UINT8)Expected[i];
}

static EFI_STATUS write(FILE *File, const VOID *Data, UINTN Size)
{
    UINTN done = Size;
    EFI_STATUS status = File->Write(File, &done, (VOID *)(UINTN)Data);

    return status != EFI_SUCCESS || done == Size ? status : EFI_ABORTED;
}

static EFI_STATUS create_file(const char *Name, const char *Text)
{
    FILE *file;
    UINTN length = 0;
    EFI_STATUS status = open(&file, Name, CREATE);

    if (status != EFI_SUCCESS) {
        return status;
    }
    while (Text[length] != 0) {
        length++;
    }
    status = write(file, Text, length);
    (void)file->Close(file);
    return status;
}

static UINT64 free_space(VOID)
{
    EFI_FILE_SYSTEM_INFO *system_info = (EFI_FILE_SYSTEM_INFO *)mInfoBuffer;
    UINTN size = sizeof(mInfoBuffer);

    OK(mRoot->GetInfo(mRoot, mSystemInfoGuid, &size, mInfoBuffer));
    CHECK(!system_info->ReadOnly && system_info->BlockSize != 0 &&
          system_info->VolumeSize > system_info->FreeSpace);
    return system_info->FreeSpace;
}

static UINT8 pattern(UINTN Index)
{
    return (UINT8)(Index * 7U + Index / 251U);
}

static UINT8 current_second(VOID)
{
    EFI_TIME time = { 0 };

    OK(mTest.SystemTable->RuntimeServices->GetTime(&time, NULL));
    return time.Second;
}

static VOID test_create(VOID)
{
    FILE *file;
    FILE *second;
    UINT8 text[8];
    UINT8 created = 0;
    UINT64 position;
    UINT64 space = free_space();
    UINTN size;
    UINTN i;

    EXPECT(try_open("\\hello.txt", READ), EFI_NOT_FOUND);
    EXPECT(try_open("\\hello.txt", WRITE), EFI_NOT_FOUND);
    if (OK(open(&file, "\\hello.txt", CREATE))) {
        CHECK(info(file)->FileSize == 0 && info(file)->PhysicalSize == 0 &&
              info(file)->Attribute == EFI_FILE_ARCHIVE &&
              info(file)->CreateTime.Year >= 2024U &&
              name_is(info(file)->FileName, "hello.txt"));
        CHECK(free_space() == space);
        OK(write(file, "hello, world", 12));
        CHECK(info(file)->FileSize == 12 &&
              info(file)->PhysicalSize == space - free_space());
        OK(file->GetPosition(file, &position));
        CHECK(position == 12);
        /* Another handle has the new size and the data at once. */
        if (OK(open(&second, "HELLO.TXT", READ))) {
            OK(second->SetPosition(second, 7));
            size = sizeof(text);
            OK(second->Read(second, &size, text));
            CHECK(size == 5 && text[0] == 'w' && text[4] == 'd');
            OK(second->Close(second));
        }
        OK(file->Flush(file));
        OK(file->Close(file));
    }
    /* Only the time of the creation can have an odd second. */
    for (i = 0; i < 5U && (created & 1U) == 0; i++) {
        (void)try_delete("\\UPPER.TXT");
        while ((current_second() & 1U) == 0 && mStatus == EFI_SUCCESS) {
        }
        if (OK(open(&file, "\\UPPER.TXT", CREATE))) {
            created = info(file)->CreateTime.Second;
            OK(write(file, "8.3", 3));
            OK(file->Close(file));
        }
    }
    CHECK((created & 1U) != 0);
    OK(create_file("\\AbC.TxT", "case"));
    OK(create_file("\\ trimmed. .", ""));
    finish("create");
}

/* Chunks that do not fit sectors, with holes and an overwrite. */
static VOID test_contents(VOID)
{
    FILE *file;
    UINTN done;
    UINTN size;
    UINTN i;
    BOOLEAN equal = 1;

    for (i = 0; i < PATTERN_SIZE; i++) {
        mData[i] = pattern(i);
    }
    if (OK(open(&file, "\\big.bin", CREATE))) {
        for (done = 0; done < PATTERN_SIZE; done += size) {
            size = PATTERN_SIZE - done < 777U ? PATTERN_SIZE - done : 777U;
            OK(write(file, mData + done, size));
        }
        OK(file->SetPosition(file, 0));
        mBs->SetMem(mData, sizeof(mData), 0);
        for (done = 0; done < PATTERN_SIZE; done += size) {
            size = 1300U;
            if (!OK(file->Read(file, &size, mData + done)) ||
                !CHECK(size != 0)) {
                break;
            }
        }
        for (i = 0; i < PATTERN_SIZE; i++) {
            equal = equal && mData[i] == pattern(i);
        }
        CHECK(equal && info(file)->FileSize == PATTERN_SIZE);
        OK(file->SetPosition(file, 510));
        OK(write(file, "over", 4));
        CHECK(info(file)->FileSize == PATTERN_SIZE);
        OK(file->Close(file));
    }
    if (OK(open(&file, "\\hole.bin", CREATE))) {
        OK(file->SetPosition(file, 3000));
        CHECK(info(file)->FileSize == 0);
        OK(write(file, "", 0));
        CHECK(info(file)->FileSize == 0);
        OK(write(file, "end", 3));
        CHECK(info(file)->FileSize == 3003);
        OK(file->Close(file));
    }
    finish("contents");
}

static VOID test_size(VOID)
{
    FILE *file;
    UINT64 space;

    /* The clusters that are free now are not all zero. */
    OK(create_file("\\size.bin", "0123456789"));
    if (OK(open(&file, "\\size.bin", WRITE))) {
        OK(set_size(file, 5000));
        CHECK(info(file)->FileSize == 5000);
        OK(set_size(file, 4));
        OK(set_size(file, 9000));
        space = free_space();
        EXPECT(set_size(file, 0x100000000ULL), EFI_VOLUME_FULL);
        EXPECT(set_size(file, 0xffffffffULL), EFI_VOLUME_FULL);
        CHECK(info(file)->FileSize == 9000 && free_space() == space);
        OK(file->Close(file));
    }
    if (OK(open(&file, "\\empty.bin", CREATE))) {
        space = free_space();
        OK(write(file, mData, 3000));
        OK(set_size(file, 0));
        CHECK(free_space() == space && info(file)->PhysicalSize == 0);
        OK(file->Close(file));
    }
    finish("size");
}

static VOID test_names(VOID)
{
    static const char *const illegal[] = {
        "\\a*b", "\\a?b", "\\a:b", "\\a<b", "\\a>b", "\\a|b", "\\a\"b",
        "\\a\tb", "\\ . ", "",
    };
    char name[300];
    UINTN i;

    /* More than nine names with the same short name before the number. */
    for (i = 0; i < 12U; i++) {
        char number[] = "\\Long Name 00.text";

        number[11] = (char)('0' + i / 10U);
        number[12] = (char)('0' + i % 10U);
        OK(create_file(number, number + 1));
    }
    OK(create_file("\\a+b;c,d=e[f]", "+"));
    OK(create_file("\\.profile", "."));
    OK(create_file("\\x.y.z", "xyz"));
    /* The number of a short name must not be that of another file. */
    OK(create_file("\\LONGNA~3.TEX", "alias"));
    for (i = 0; i < sizeof(illegal) / sizeof(illegal[0]); i++) {
        EXPECT(try_open(illegal[i], CREATE), EFI_INVALID_PARAMETER);
    }
    name[0] = '\\';
    for (i = 1; i <= 256U; i++) {
        name[i] = 'n';
    }
    name[i] = 0;
    EXPECT(try_open(name, CREATE), EFI_INVALID_PARAMETER);
    name[256] = 0;
    OK(create_file(name, "255"));
    OK(try_open(name, READ));
    finish("names");
}

/* Files that the test script puts on one volume. */
static VOID test_extra(VOID)
{
    FILE *file;

    if (try_open("\\EXTRA", READ) == EFI_SUCCESS) {
        OK(try_open("\\EXTRA\\ORDINAL", READ));
        EXPECT(try_open("\\EXTRA\\Wrong ordinal", READ), EFI_NOT_FOUND);
        OK(try_open("\\EXTRA\\TYPE", READ));
        EXPECT(try_open("\\EXTRA\\Another type", READ), EFI_NOT_FOUND);
        OK(create_file("\\EXTRA\\Number of a file", "10000"));
        if (OK(open(&file, "\\EXTRA\\RESERVED", WRITE))) {
            EFI_FILE_INFO *file_info = info(file);

            CHECK(file_info->Attribute == EFI_FILE_ARCHIVE);
            file_info->Attribute = EFI_FILE_HIDDEN;
            OK(set_info(file, file_info));
            OK(file->Close(file));
        }
    }
    finish("extra");
}

static VOID test_directories(VOID)
{
    FILE *directory;
    FILE *file;
    FILE *next;
    UINT64 space = 0;
    UINTN size;
    UINTN count = 0;
    UINTN i;

    EXPECT(try_open("\\sub\\file", CREATE), EFI_NOT_FOUND);
    if (OK(open_attr(mRoot, &directory, "\\sub", CREATE,
                     EFI_FILE_DIRECTORY))) {
        CHECK((info(directory)->Attribute & EFI_FILE_DIRECTORY) != 0 &&
              info(directory)->FileSize != 0);
        size = 1;
        EXPECT(directory->Write(directory, &size, mData), EFI_UNSUPPORTED);
        for (i = 0; i < 40U; i++) {
            char name[] = "A long file name 00";

            name[17] = (char)('0' + i / 10U);
            name[18] = (char)('0' + i % 10U);
            if (OK(open_attr(directory, &file, name, CREATE, 0))) {
                OK(write(file, name, 19));
                OK(file->Close(file));
            }
        }
        for (;;) {
            size = sizeof(mInfoBuffer);
            if (!OK(directory->Read(directory, &size, mInfoBuffer)) ||
                size == 0) {
                break;
            }
            count++;
        }
        CHECK(count == 42U);        /* with "." and ".." */
        EXPECT(directory->Delete(directory), EFI_WARN_DELETE_FAILURE);
    }

    /* A name is relative to the directory of a file, too. */
    if (OK(open(&file, "\\sub\\A long file name 00", READ))) {
        OK(open_attr(file, &next, "A long file name 01", READ, 0));
        if (next != NULL) {
            OK(next->Close(next));
        }
        OK(open_attr(file, &next, "\\hello.txt", READ, 0));
        if (next != NULL) {
            OK(next->Close(next));
        }
        OK(file->Close(file));
    }

    /* The first time can also add a cluster to the root directory. */
    for (i = 0; i < 2U; i++) {
        CHECK(i == 0 || free_space() == space);
        if (OK(open_attr(mRoot, &directory, "\\gone", CREATE,
                         EFI_FILE_DIRECTORY))) {
            space = free_space() + info(directory)->PhysicalSize;
            OK(directory->Delete(directory));
        }
    }
    CHECK(free_space() == space);
    EXPECT(try_open("\\gone", READ), EFI_NOT_FOUND);
    finish("directories");
}

static VOID test_rename(VOID)
{
    FILE *directory;
    FILE *file;

    OK(create_file("\\rename.txt", "renamed"));
    if (OK(open(&file, "\\rename.txt", WRITE))) {
        OK(rename(file, "Another Name.txt"));
        CHECK(name_is(info(file)->FileName, "Another Name.txt"));
        EXPECT(rename(file, "HELLO.TXT"), EFI_ACCESS_DENIED);
        EXPECT(rename(file, "a*b"), EFI_INVALID_PARAMETER);
        EXPECT(rename(file, "\\nowhere\\name"), EFI_NOT_FOUND);
        CHECK(name_is(info(file)->FileName, "Another Name.txt"));
        OK(rename(file, "ANOTHER name.txt"));
        OK(rename(file, "\\sub\\Moved.txt"));
        OK(write(file, "R", 1));
        OK(file->Close(file));
    }
    EXPECT(try_open("\\rename.txt", READ), EFI_NOT_FOUND);
    EXPECT(try_open("\\Another Name.txt", READ), EFI_NOT_FOUND);

    if (OK(open_attr(mRoot, &directory, "\\tree", CREATE,
                     EFI_FILE_DIRECTORY))) {
        OK(create_file("\\tree\\leaf", "leaf"));
        EXPECT(rename(directory, "\\tree\\tree"), EFI_ACCESS_DENIED);
        OK(rename(directory, "\\sub\\Moved Tree"));
        OK(open_attr(directory, &file, "..\\Moved.txt", READ, 0));
        if (file != NULL) {
            OK(file->Close(file));
        }
        OK(directory->Close(directory));
    }
    OK(try_open("\\sub\\Moved Tree\\leaf", READ));
    EXPECT(rename(mRoot, "root"), EFI_INVALID_PARAMETER);
    finish("rename");
}

static VOID test_delete(VOID)
{
    FILE *file;
    FILE *second;
    UINT64 space;
    UINT8 byte = 0;
    UINTN size = 1;

    if (OK(open(&file, "\\delete me", CREATE))) {
        space = free_space();
        OK(write(file, mData, 10000));
        OK(open(&second, "\\delete me", WRITE));
        OK(file->Delete(file));
        CHECK(free_space() == space);
        EXPECT(second->Read(second, &size, &byte), EFI_DEVICE_ERROR);
        size = 1;
        EXPECT(second->Write(second, &size, &byte), EFI_DEVICE_ERROR);
        OK(create_file("\\delete me", "a new file"));
        EXPECT(second->Delete(second), EFI_WARN_DELETE_FAILURE);
    }
    if (OK(open(&file, "\\delete me", READ))) {
        EXPECT(file->Delete(file), EFI_WARN_DELETE_FAILURE);
    }
    finish("delete");
}

static VOID test_attributes(VOID)
{
    FILE *file;
    EFI_FILE_INFO *file_info;
    UINTN size = 1;

    if (OK(open_attr(mRoot, &file, "\\readonly", CREATE,
                     EFI_FILE_READ_ONLY))) {
        OK(write(file, "locked", 6));
        OK(file->Close(file));
    }
    EXPECT(try_open("\\readonly", WRITE), EFI_ACCESS_DENIED);
    if (OK(open(&file, "\\readonly", READ))) {
        EXPECT(file->Write(file, &size, mData), EFI_ACCESS_DENIED);
        EXPECT(file->Flush(file), EFI_ACCESS_DENIED);
        EXPECT(set_size(file, 1), EFI_ACCESS_DENIED);
        EXPECT(rename(file, "unlocked"), EFI_ACCESS_DENIED);
        file_info = info(file);
        file_info->Attribute = EFI_FILE_HIDDEN | EFI_FILE_SYSTEM;
        OK(set_info(file, file_info));
        OK(file->Close(file));
    }
    if (OK(open(&file, "\\readonly", WRITE))) {
        file_info = info(file);
        CHECK(file_info->Attribute == (EFI_FILE_HIDDEN | EFI_FILE_SYSTEM));
        file_info->Attribute |= 0x40U;
        EXPECT(set_info(file, file_info), EFI_INVALID_PARAMETER);
        file_info->Attribute = EFI_FILE_DIRECTORY;
        EXPECT(set_info(file, file_info), EFI_ACCESS_DENIED);

        /* A time of 0 stays as it is. */
        file_info = info(file);
        file_info->CreateTime.Year = 2003;
        file_info->CreateTime.Month = 4;
        file_info->CreateTime.Day = 25;
        file_info->CreateTime.Hour = 13;
        file_info->CreateTime.Minute = 14;
        file_info->CreateTime.Second = 15;
        file_info->ModificationTime = file_info->CreateTime;
        mBs->SetMem(&file_info->LastAccessTime, sizeof(EFI_TIME), 0);
        OK(set_info(file, file_info));
        file_info = info(file);
        CHECK(file_info->CreateTime.Year == 2003 &&
              file_info->CreateTime.Second == 15 &&
              file_info->ModificationTime.Second == 14 &&
              file_info->LastAccessTime.Year >= 2024U);
        file_info->ModificationTime.Year = 1979;
        EXPECT(set_info(file, file_info), EFI_INVALID_PARAMETER);
        EXPECT(file->SetInfo(file, mFileInfoGuid, 40, file_info),
               EFI_BAD_BUFFER_SIZE);
        OK(file->Close(file));
    }
    finish("attributes");
}

static VOID test_label(VOID)
{
    CHAR16 label[32];
    UINTN size = sizeof(label);

    OK(mRoot->GetInfo(mRoot, mLabelGuid, &size, label));
    CHECK(size == 20 && name_is(label, "IA64 TEST"));
    size = (copy_name(label, "new label") + 1U) * sizeof(CHAR16);
    OK(mRoot->SetInfo(mRoot, mLabelGuid, size, label));
    size = sizeof(label);
    OK(mRoot->GetInfo(mRoot, mLabelGuid, &size, label));
    CHECK(size == 20 && name_is(label, "NEW LABEL"));
    finish("label");
}

/* A write takes what fits; the volume is still good after it. */
static VOID test_full(VOID)
{
    FILE *file;
    FILE *directory;
    FILE *small;
    UINT64 space;
    UINT64 written = 0;
    UINTN size;
    EFI_STATUS status = EFI_SUCCESS;

    if (OK(open(&small, "\\too much", CREATE)) &&
        OK(open(&file, "\\full", CREATE))) {
        space = free_space();
        while (status == EFI_SUCCESS) {
            size = sizeof(mData);
            status = file->Write(file, &size, mData);
            written += size;
        }
        EXPECT(status, EFI_VOLUME_FULL);
        CHECK(written == space && info(file)->FileSize == space &&
              free_space() == 0);
        EXPECT(write(small, "x", 1), EFI_VOLUME_FULL);
        CHECK(info(small)->FileSize == 0);
        OK(small->Close(small));
        EXPECT(open_attr(mRoot, &directory, "\\no room", CREATE,
                         EFI_FILE_DIRECTORY), EFI_VOLUME_FULL);
        OK(file->Delete(file));
        CHECK(free_space() == space);
    }
    finish("full");
}

/*
 * A FAT12 volume in the first partition of a disk in memory, whose driver
 * signals an event in a write.  The notification function writes a file too.
 */
#define RAM_SECTORS     130U
#define RAM_SECTOR_SIZE 512U

typedef struct {
    UINT8 vendor[20];
    UINT8 end[4];
} __attribute__((packed)) RAM_DISK_PATH;

static UINT8 mRamDisk[RAM_SECTORS * RAM_SECTOR_SIZE];
static FILE *mRamRoot;
static EFI_EVENT mRamEvent;
static BOOLEAN mRamWriting;
static BOOLEAN mRamInterrupted;
static UINTN mRamNotified;

static EFI_STATUS ram_transfer(UINT8 *Buffer, UINT64 Lba, UINTN Size,
                               BOOLEAN Write)
{
    UINT8 *disk = mRamDisk + Lba * RAM_SECTOR_SIZE;

    if (Lba >= RAM_SECTORS || Size > sizeof(mRamDisk) - Lba * RAM_SECTOR_SIZE) {
        return EFI_INVALID_PARAMETER;
    }
    mBs->CopyMem(Write ? disk : Buffer, Write ? Buffer : disk, Size);
    return EFI_SUCCESS;
}

static EFI_STATUS ram_reset(EFI_BLOCK_IO_PROTOCOL *This, BOOLEAN Extended)
{
    (void)This;
    (void)Extended;
    return EFI_SUCCESS;
}

static EFI_STATUS ram_read(EFI_BLOCK_IO_PROTOCOL *This, UINT32 MediaId,
                           UINT64 Lba, UINTN Size, VOID *Buffer)
{
    (void)This;
    (void)MediaId;
    return ram_transfer(Buffer, Lba, Size, 0);
}

static EFI_STATUS ram_write(EFI_BLOCK_IO_PROTOCOL *This, UINT32 MediaId,
                            UINT64 Lba, UINTN Size, VOID *Buffer)
{
    (void)This;
    (void)MediaId;
    if (mRamNotified == 0 && mRamRoot != NULL) {
        mRamWriting = 1;
        (void)mBs->SignalEvent(mRamEvent);
        mRamWriting = 0;
    }
    return ram_transfer(Buffer, Lba, Size, 1);
}

static EFI_STATUS ram_flush(EFI_BLOCK_IO_PROTOCOL *This)
{
    (void)This;
    return EFI_SUCCESS;
}

static VOID ram_notify(EFI_EVENT Event, VOID *Context)
{
    FILE *file;

    (void)Event;
    (void)Context;
    mRamInterrupted = mRamInterrupted || mRamWriting;
    if (mRamNotified++ == 0 &&
        OK(open_attr(mRamRoot, &file, "\\from the notification", CREATE, 0))) {
        OK(write(file, "event", 5));
        OK(file->Close(file));
    }
}

static VOID ram_disk_format(VOID)
{
    static const UINT8 partition[] = {
        0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, RAM_SECTORS - 1U, 0, 0, 0,
    };
    /* 512 bytes, 1 sector per cluster, 1 table, 16 entries in the root */
    static const UINT8 geometry[] = {
        0, 2, 1, 1, 0, 1, 16, 0, RAM_SECTORS - 1U, 0, 0xf8, 1, 0,
    };
    UINT8 *volume = mRamDisk + RAM_SECTOR_SIZE;

    mBs->SetMem(mRamDisk, sizeof(mRamDisk), 0);
    mBs->CopyMem(mRamDisk + 446, (VOID *)(UINTN)partition, sizeof(partition));
    mBs->CopyMem(volume + 11, (VOID *)(UINTN)geometry, sizeof(geometry));
    mBs->SetMem(volume + RAM_SECTOR_SIZE, 3, 0xff);
    volume[RAM_SECTOR_SIZE] = 0xf8;
    mRamDisk[510] = volume[510] = 0x55;
    mRamDisk[511] = volume[511] = 0xaa;
}

static EFI_STATUS ram_disk_open(EFI_HANDLE Disk)
{
    static UINT8 simple_fs_guid[16] = IA64_GUID_SIMPLE_FILE_SYSTEM;
    static UINT8 path_guid[16] = IA64_GUID_DEVICE_PATH;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs;
    EFI_HANDLE *handles = NULL;
    EFI_STATUS status;
    UINTN count = 0;
    UINTN i;

    status = mBs->ConnectController(Disk, NULL, NULL, 1);
    if (status != EFI_SUCCESS) {
        return status;
    }
    status = mBs->LocateHandleBuffer(EFI_LOCATE_BY_PROTOCOL, simple_fs_guid,
                                     NULL, &count, &handles);
    for (i = 0; status == EFI_SUCCESS && i < count; i++) {
        UINT8 *path;

        /* The path of the partition begins with the node of this disk. */
        if (mBs->HandleProtocol(handles[i], path_guid, (VOID **)&path) ==
                EFI_SUCCESS && path[0] == 1U && path[1] == 4U &&
            path[4] == 0x4dU && path[5] == 0x41U &&
            mBs->HandleProtocol(handles[i], simple_fs_guid, (VOID **)&fs) ==
                EFI_SUCCESS) {
            (void)mBs->FreePool(handles);
            return fs->OpenVolume(fs, &mRamRoot);
        }
    }
    if (handles != NULL) {
        (void)mBs->FreePool(handles);
    }
    return EFI_NOT_FOUND;
}

static VOID test_notification(VOID)
{
    static UINT8 block_io_guid[16] = IA64_GUID_BLOCK_IO;
    static UINT8 path_guid[16] = IA64_GUID_DEVICE_PATH;
    static RAM_DISK_PATH path = {
        { 1, 4, 20, 0, 0x4d, 0x41, 0x52, 0x2d, 0x46, 0x41, 0x54, 0x2d,
          0x90, 0x01, 0x54, 0x45, 0x53, 0x54, 0x00, 0x01 },
        { 0x7f, 0xff, 4, 0 },
    };
    static EFI_BLOCK_IO_MEDIA media = {
        .MediaId = 1, .MediaPresent = 1, .BlockSize = RAM_SECTOR_SIZE,
        .LastBlock = RAM_SECTORS - 1U,
    };
    static EFI_BLOCK_IO_PROTOCOL block = {
        .Revision = 0x00010000U, .Media = &media, .Reset = ram_reset,
        .ReadBlocks = ram_read, .WriteBlocks = ram_write,
        .FlushBlocks = ram_flush,
    };
    EFI_HANDLE disk = NULL;
    FILE *file;
    UINT8 text[8];
    UINTN size;

    ram_disk_format();
    OK(mBs->CreateEvent(EVT_NOTIFY_SIGNAL, TPL_CALLBACK, ram_notify, NULL,
                        &mRamEvent));
    OK(mBs->InstallProtocolInterface(&disk, path_guid, 0, &path));
    OK(mBs->InstallProtocolInterface(&disk, block_io_guid, 0, &block));
    if (OK(ram_disk_open(disk))) {
        if (OK(open_attr(mRamRoot, &file, "\\from the application", CREATE,
                         0))) {
            OK(write(file, "image", 5));
            OK(file->Close(file));
        }
        CHECK(mRamNotified != 0 && !mRamInterrupted);
        if (OK(open_attr(mRamRoot, &file, "\\from the notification", READ,
                         0))) {
            size = sizeof(text);
            OK(file->Read(file, &size, text));
            CHECK(size == 5 && text[0] == 'e');
            OK(file->Close(file));
        }
        if (OK(open_attr(mRamRoot, &file, "\\from the application", READ,
                         0))) {
            size = sizeof(text);
            OK(file->Read(file, &size, text));
            CHECK(size == 5 && text[0] == 'i');
            OK(file->Close(file));
        }
        OK(mRamRoot->Close(mRamRoot));
    }
    OK(mBs->DisconnectController(disk, NULL, NULL));
    OK(mBs->UninstallProtocolInterface(disk, block_io_guid, &block));
    OK(mBs->UninstallProtocolInterface(disk, path_guid, &path));
    OK(mBs->CloseEvent(mRamEvent));
    finish("notification");
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    static UINT8 loaded_image_guid[16] = IA64_GUID_LOADED_IMAGE;
    static UINT8 simple_fs_guid[16] = IA64_GUID_SIMPLE_FILE_SYSTEM;
    EFI_LOADED_IMAGE_PROTOCOL *loaded = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;

    mTest.SystemTable = SystemTable;
    mTest.Suite = "fat";
    mBs = SystemTable->BootServices;
    if (OK(mBs->HandleProtocol(ImageHandle, loaded_image_guid,
                               (VOID **)&loaded)) &&
        OK(mBs->HandleProtocol(loaded->DeviceHandle, simple_fs_guid,
                               (VOID **)&fs)) &&
        OK(fs->OpenVolume(fs, &mRoot))) {
        test_create();
        test_contents();
        test_size();
        test_names();
        test_extra();
        test_directories();
        test_rename();
        test_delete();
        test_attributes();
        test_label();
        test_full();
        test_notification();
        OK(mRoot->Close(mRoot));
    }
    finish("volume");
    ia64_test_done(&mTest);
    return EFI_SUCCESS;
}

EFI_STATUS (*efi_entry_descriptor_reference)(EFI_HANDLE, EFI_SYSTEM_TABLE *)
    __attribute__((used)) = efi_main;
