/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The FAT12/16/32 file system (EFI 1.10 11.2).  The shared
 * EFI_FILE_PROTOCOL layer in filesystem.c consumes the fw_fat_* API.
 *
 * The handles of one file share a node with its directory entry.  A service
 * writes everything it changed before it returns, so an image that does not
 * close its files leaves a correct volume.
 *
 * The structures are those of the Microsoft FAT32 File System Specification
 * ("fatgen103", version 1.03).  Where the specifications are silent, the
 * results are those of the HP rx2600 firmware 2.31, for example the names
 * that it accepts and the use of the archive attribute.
 */

#include "fw-base.h"
#include "fw-services.h"
#include "fw-boot-shell.h"
#include "fw-fs.h"

/* The unit in which the driver counts, also when the sectors are larger. */
#define FAT_SECTOR_SIZE     512U
#define FAT_SECTOR_SIZE_MAX 4096U
#define FAT_ATTR_READ_ONLY  0x01U
#define FAT_ATTR_LABEL      0x08U
#define FAT_ATTR_DIRECTORY  0x10U
#define FAT_ATTR_ARCHIVE    0x20U
#define FAT_ATTR_LONG_NAME  0x0fU
#define FAT_ATTR_RESERVED   0xc0U
#define FAT_SLOT_END        0x00U
#define FAT_SLOT_FREE       0xe5U
#define FAT_NAME_MAX        255U
#define FAT_SLOT_SIZE       ((UINT32)sizeof(FAT_DIR_ENTRY))
#define FAT_SECTOR_SLOTS    (FAT_SECTOR_SIZE / FAT_SLOT_SIZE)
#define FAT_LONG_NAME_PART  13U
/* The most that a FAT directory can hold: 2 MiB. */
#define FAT_DIRECTORY_SLOTS 65536U
#define FAT_CHAIN_END       0x0fffffffU
#define FAT32_BAD_CLUSTER   0x0ffffff7U
#define FAT_COUNT_UNKNOWN   0xffffffffU
#define FAT_DATE_1980       0x0021U
#define FAT_TIME_ZONE_NONE  2047

/* One sector of a volume; a changed one is written by fat_sync. */
typedef struct {
    FW_FAT_VOLUME *volume;
    BOOLEAN dirty;
    UINT32 lba;
    UINT8 data[FAT_SECTOR_SIZE];
} FW_FAT_SECTOR;

/* A place in a cluster chain; cluster 0 is the place after its end. */
typedef struct {
    UINT32 first;
    UINT32 cluster;
    UINT32 index;
} FW_FAT_CHAIN;

/* A file by its directory entry.  Directory 0 is the FAT12/16 root. */
typedef struct {
    BOOLEAN is_root;
    UINT32 directory;       /* first cluster of the directory it is in */
    UINT32 first_slot;      /* of its long name, or slot */
    UINT32 slot;            /* of its short name entry */
    FAT_DIR_ENTRY entry;
    CHAR16 name[FAT_NAME_MAX + 1U];
} FW_FAT_FOUND;

struct FW_FAT_NODE {
    UINTN handles;
    FW_FAT_VOLUME *volume;
    UINT32 media_id;
    BOOLEAN deleted;
    BOOLEAN modified;       /* since the last flush of the device */
    UINT32 clusters;        /* of a file; FAT_COUNT_UNKNOWN */
    UINT32 last_cluster;
    FW_FAT_CHAIN chain;
    FW_FAT_FOUND file;
};

static FW_FAT_SECTOR mFatTableSector;
static FW_FAT_SECTOR mFatDirectorySector;
static FW_FAT_NODE mFatNodes[FW_FILE_MAX];
static UINT8 mFatZero[4U * FAT_SECTOR_SIZE];

static const UINT8 mFatLongNamePosition[FAT_LONG_NAME_PART] = {
    1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30
};

/* --- Sectors ------------------------------------------------------------- */

static EFI_STATUS fat_transfer(FW_FAT_VOLUME *Volume, BOOLEAN Write,
                               UINT32 Lba, UINT32 Count, VOID *Buffer)
{
    if (Lba >= Volume->total_sectors ||
        Count > Volume->total_sectors - Lba) {
        return EFI_VOLUME_CORRUPTED;
    }
    return block_io_transfer_bytes(Volume->block_io, Write, Volume->media_id,
                                   (UINT64)Lba * FAT_SECTOR_SIZE,
                                   (UINTN)Count * FAT_SECTOR_SIZE, Buffer);
}

static EFI_STATUS fat_sector_flush(FW_FAT_SECTOR *Sector)
{
    FW_FAT_VOLUME *volume = Sector->volume;
    UINTN copies = Sector == &mFatTableSector && volume != NULL ?
                   volume->table_copies : 1U;
    UINTN i;

    if (volume == NULL || !Sector->dirty) {
        return EFI_SUCCESS;
    }
    Sector->dirty = 0;
    for (i = 0; i < copies; i++) {
        EFI_STATUS st = fat_transfer(
            volume, 1, Sector->lba + (UINT32)i * volume->secs_per_fat, 1,
            Sector->data);

        if (st != EFI_SUCCESS) {
            Sector->volume = NULL;
            return st;
        }
    }
    return EFI_SUCCESS;
}

static EFI_STATUS fat_sector_load(FW_FAT_VOLUME *Volume, FW_FAT_SECTOR *Sector,
                                  UINT32 Lba)
{
    EFI_STATUS st;

    if (Sector->volume == Volume && Sector->lba == Lba) {
        return EFI_SUCCESS;
    }
    st = fat_sector_flush(Sector);
    if (st != EFI_SUCCESS) {
        return st;
    }
    Sector->volume = NULL;
    st = fat_transfer(Volume, 0, Lba, 1, Sector->data);
    if (st == EFI_SUCCESS) {
        Sector->volume = Volume;
        Sector->lba = Lba;
    }
    return st;
}

static VOID fat_sector_forget(const FW_FAT_VOLUME *Volume)
{
    if (mFatTableSector.volume == Volume) {
        mFatTableSector.volume = NULL;
        mFatTableSector.dirty = 0;
    }
    if (mFatDirectorySector.volume == Volume) {
        mFatDirectorySector.volume = NULL;
        mFatDirectorySector.dirty = 0;
    }
}

/* Writes file data: the clusters may have been a directory before. */
static EFI_STATUS fat_write_data(FW_FAT_VOLUME *Volume, UINT32 Lba,
                                 UINT32 Count, VOID *Buffer)
{
    if (mFatDirectorySector.volume == Volume &&
        mFatDirectorySector.lba >= Lba &&
        mFatDirectorySector.lba - Lba < Count) {
        mFatDirectorySector.volume = NULL;
        mFatDirectorySector.dirty = 0;
    }
    return fat_transfer(Volume, 1, Lba, Count, Buffer);
}

/* The FSInfo sector of a FAT32 volume; *Info is NULL without a valid one. */
static EFI_STATUS fat_info_sector(FW_FAT_VOLUME *Volume, UINT8 **Info)
{
    UINT8 *data = mFatDirectorySector.data;
    EFI_STATUS st;

    *Info = NULL;
    if (Volume->info_sector == 0) {
        return EFI_SUCCESS;
    }
    st = fat_sector_load(Volume, &mFatDirectorySector, Volume->info_sector);
    if (st == EFI_SUCCESS && fw_le32(data) == 0x41615252U &&
        fw_le32(data + 484U) == 0x61417272U &&
        fw_le32(data + 508U) == 0xaa550000U) {
        *Info = data;
    }
    return st;
}

static VOID fat_put_le32(UINT8 *Buffer, UINT32 Value)
{
    UINTN i;

    for (i = 0; i < 4U; i++) {
        Buffer[i] = (UINT8)(Value >> (8U * i));
    }
}

/* Ends every service that changes the volume; Status is its result so far. */
static EFI_STATUS fat_sync(FW_FAT_VOLUME *Volume, EFI_STATUS Status)
{
    EFI_STATUS st;

    if (Volume->info_changed) {
        UINT8 *info;

        Volume->info_changed = 0;
        st = fat_info_sector(Volume, &info);
        if (st == EFI_SUCCESS && info != NULL) {
            fat_put_le32(info + 488U, Volume->free_clusters);
            fat_put_le32(info + 492U, Volume->next_free);
            mFatDirectorySector.dirty = 1;
        }
        Status = Status != EFI_SUCCESS ? Status : st;
    }
    st = fat_sector_flush(&mFatTableSector);
    Status = Status != EFI_SUCCESS ? Status : st;
    st = fat_sector_flush(&mFatDirectorySector);
    return Status != EFI_SUCCESS ? Status : st;
}

/* --- Cluster chains ------------------------------------------------------ */

static BOOLEAN fat_is_cluster(const FW_FAT_VOLUME *Volume, UINT32 Cluster)
{
    return Cluster >= 2U && Cluster < Volume->cluster_count + 2U;
}

static UINT32 fat_cluster_lba(const FW_FAT_VOLUME *Volume, UINT32 Cluster)
{
    return Volume->data_start + (Cluster - 2U) * Volume->sec_per_cluster;
}

/* An entry of a FAT12 table can lie in two sectors. */
static EFI_STATUS fat_table_byte(FW_FAT_VOLUME *Volume, UINT32 Offset,
                                 UINT8 **Byte)
{
    *Byte = mFatTableSector.data + Offset % FAT_SECTOR_SIZE;
    return fat_sector_load(Volume, &mFatTableSector,
                           Volume->table_start + Offset / FAT_SECTOR_SIZE);
}

static UINT32 fat_table_offset(const FW_FAT_VOLUME *Volume, UINT32 Cluster)
{
    return Volume->fat_type == 12U ? Cluster + Cluster / 2U :
                                     Cluster * (Volume->fat_type / 8U);
}

static EFI_STATUS fat_table_get(FW_FAT_VOLUME *Volume, UINT32 Cluster,
                                UINT32 *Value)
{
    UINT32 offset = fat_table_offset(Volume, Cluster);
    UINT32 bytes = Volume->fat_type == 32U ? 4U : 2U;
    UINT32 value = 0;
    UINT32 i;

    for (i = 0; i < bytes; i++) {
        UINT8 *byte;
        EFI_STATUS st = fat_table_byte(Volume, offset + i, &byte);

        if (st != EFI_SUCCESS) {
            return st;
        }
        value |= (UINT32)*byte << (8U * i);
    }
    if (Volume->fat_type == 12U) {
        value = (Cluster & 1U) != 0 ? value >> 4 : value & 0x0fffU;
    }
    *Value = value & 0x0fffffffU;
    return EFI_SUCCESS;
}

static EFI_STATUS fat_table_set(FW_FAT_VOLUME *Volume, UINT32 Cluster,
                                UINT32 Value)
{
    UINT32 offset = fat_table_offset(Volume, Cluster);
    UINT32 bytes = Volume->fat_type == 32U ? 4U : 2U;
    UINT32 mask = Volume->fat_type == 32U ? 0x0fffffffU :
                  Volume->fat_type == 16U ? 0xffffU : 0x0fffU;
    UINT32 i;

    if (Volume->fat_type == 12U && (Cluster & 1U) != 0) {
        mask <<= 4;
        Value <<= 4;
    }
    for (i = 0; i < bytes; i++) {
        UINT8 *byte;
        EFI_STATUS st = fat_table_byte(Volume, offset + i, &byte);

        if (st != EFI_SUCCESS) {
            return st;
        }
        *byte = (UINT8)((*byte & ~(mask >> (8U * i))) |
                        ((Value & mask) >> (8U * i)));
        mFatTableSector.dirty = 1;
    }
    return EFI_SUCCESS;
}

/* The cluster after Cluster; 0 after the last one and for a bad link. */
static EFI_STATUS fat_next_cluster(FW_FAT_VOLUME *Volume, UINT32 Cluster,
                                   UINT32 *Next)
{
    EFI_STATUS st = fat_table_get(Volume, Cluster, Next);

    if (st == EFI_SUCCESS && !fat_is_cluster(Volume, *Next)) {
        *Next = 0;
    }
    return st;
}

static VOID fat_chain_start(const FW_FAT_VOLUME *Volume, FW_FAT_CHAIN *Chain,
                            UINT32 First)
{
    Chain->first = fat_is_cluster(Volume, First) ? First : 0;
    Chain->cluster = Chain->first;
    Chain->index = 0;
}

static EFI_STATUS fat_chain_seek(FW_FAT_VOLUME *Volume, FW_FAT_CHAIN *Chain,
                                 UINT32 Index)
{
    if (Chain->cluster == 0 || Chain->index > Index) {
        Chain->cluster = Chain->first;
        Chain->index = 0;
    }
    while (Chain->index < Index && Chain->cluster != 0) {
        EFI_STATUS st = fat_next_cluster(Volume, Chain->cluster,
                                         &Chain->cluster);

        if (st != EFI_SUCCESS) {
            Chain->cluster = 0;
            return st;
        }
        Chain->index++;
    }
    return EFI_SUCCESS;
}

/* The length of a chain and its last cluster; a loop is not a chain. */
static EFI_STATUS fat_chain_measure(FW_FAT_VOLUME *Volume, UINT32 First,
                                    UINT32 *Clusters, UINT32 *Last)
{
    UINT32 cluster = fat_is_cluster(Volume, First) ? First : 0;

    *Clusters = 0;
    *Last = 0;
    while (cluster != 0) {
        EFI_STATUS st;

        if (*Clusters == Volume->cluster_count) {
            return EFI_VOLUME_CORRUPTED;
        }
        *Last = cluster;
        (*Clusters)++;
        st = fat_next_cluster(Volume, cluster, &cluster);
        if (st != EFI_SUCCESS) {
            return st;
        }
    }
    return EFI_SUCCESS;
}

static EFI_STATUS fat_count_free(FW_FAT_VOLUME *Volume)
{
    UINT32 free_clusters = 0;
    UINT32 cluster;
    UINT8 *info;
    EFI_STATUS st;

    if (Volume->free_clusters != FAT_COUNT_UNKNOWN) {
        return EFI_SUCCESS;
    }
    st = fat_info_sector(Volume, &info);
    if (st != EFI_SUCCESS) {
        return st;
    }
    if (info != NULL && fw_le32(info + 488U) <= Volume->cluster_count) {
        Volume->free_clusters = fw_le32(info + 488U);
        if (fat_is_cluster(Volume, fw_le32(info + 492U))) {
            Volume->next_free = fw_le32(info + 492U);
        }
        return EFI_SUCCESS;
    }
    for (cluster = 2; cluster < Volume->cluster_count + 2U; cluster++) {
        UINT32 value;

        st = fat_table_get(Volume, cluster, &value);
        if (st != EFI_SUCCESS) {
            return st;
        }
        free_clusters += value == 0;
    }
    Volume->free_clusters = free_clusters;
    return EFI_SUCCESS;
}

/* Takes a free cluster and links it to Previous, if that is not 0. */
static EFI_STATUS fat_allocate(FW_FAT_VOLUME *Volume, UINT32 Previous,
                               UINT32 *Cluster)
{
    UINT32 candidate = Volume->next_free;
    UINT32 left;
    EFI_STATUS st = fat_count_free(Volume);

    if (st != EFI_SUCCESS) {
        return st;
    }
    for (left = Volume->cluster_count; left != 0; left--, candidate++) {
        UINT32 value;

        if (!fat_is_cluster(Volume, candidate)) {
            candidate = 2;
        }
        st = fat_table_get(Volume, candidate, &value);
        if (st != EFI_SUCCESS) {
            return st;
        }
        if (value == 0) {
            break;
        }
    }
    if (left == 0) {
        return EFI_VOLUME_FULL;
    }
    st = fat_table_set(Volume, candidate, FAT_CHAIN_END);
    if (st == EFI_SUCCESS && Previous != 0) {
        st = fat_table_set(Volume, Previous, candidate);
    }
    if (st != EFI_SUCCESS) {
        return st;
    }
    Volume->next_free = candidate;
    if (Volume->free_clusters != 0) {
        Volume->free_clusters--;
    }
    Volume->info_changed = 1;
    *Cluster = candidate;
    return EFI_SUCCESS;
}

static EFI_STATUS fat_free_chain(FW_FAT_VOLUME *Volume, UINT32 Cluster)
{
    EFI_STATUS st = fat_count_free(Volume);

    while (st == EFI_SUCCESS && fat_is_cluster(Volume, Cluster)) {
        UINT32 next = 0;

        st = fat_next_cluster(Volume, Cluster, &next);
        if (st == EFI_SUCCESS) {
            st = fat_table_set(Volume, Cluster, 0);
        }
        if (st == EFI_SUCCESS) {
            Volume->next_free = Cluster < Volume->next_free ?
                                Cluster : Volume->next_free;
            /* The count of FSInfo can have been wrong. */
            if (Volume->free_clusters < Volume->cluster_count) {
                Volume->free_clusters++;
            }
            Volume->info_changed = 1;
        }
        Cluster = next;
    }
    return st;
}

static EFI_STATUS fat_clear_cluster(FW_FAT_VOLUME *Volume, UINT32 Cluster)
{
    UINT32 sector;

    for (sector = 0; sector < Volume->sec_per_cluster; sector++) {
        EFI_STATUS st = fat_write_data(
            Volume, fat_cluster_lba(Volume, Cluster) + sector, 1, mFatZero);

        if (st != EFI_SUCCESS) {
            return st;
        }
    }
    return EFI_SUCCESS;
}

/* --- Names --------------------------------------------------------------- */

static BOOLEAN fat_is_separator(CHAR16 Character)
{
    return Character == '\\' || Character == '/';
}

/* Trailing periods and surrounding spaces are no part of a name. */
static VOID fat_trim_name(const CHAR16 **Name, UINTN *Length)
{
    while (*Length != 0 && **Name == ' ') {
        (*Name)++;
        (*Length)--;
    }
    while (*Length != 0 && ((*Name)[*Length - 1U] == ' ' ||
                            (*Name)[*Length - 1U] == '.')) {
        (*Length)--;
    }
}

static BOOLEAN fat_name_valid(const CHAR16 *Name, UINTN Length)
{
    static const char illegal[] = "\"*/:<>?\\|";
    UINTN i;
    UINTN k;

    if (Length == 0 || Length > FAT_NAME_MAX) {
        return 0;
    }
    for (i = 0; i < Length; i++) {
        if (Name[i] < ' ') {
            return 0;
        }
        for (k = 0; illegal[k] != 0; k++) {
            if (Name[i] == (UINT8)illegal[k]) {
                return 0;
            }
        }
    }
    return 1;
}

static BOOLEAN fat_names_equal(const CHAR16 *Stored, const CHAR16 *Name,
                               UINTN Length)
{
    UINTN i;

    for (i = 0; i < Length; i++) {
        if (Stored[i] == 0 ||
            fw_unicode_upper(Stored[i]) != fw_unicode_upper(Name[i])) {
            return 0;
        }
    }
    return Stored[Length] == 0;
}

/* Name has room for 8 + 1 + 3 characters and the null. */
static VOID fat_short_name_text(const FAT_DIR_ENTRY *Entry, CHAR16 *Name)
{
    UINTN length = 0;
    UINTN end;
    UINTN i;

    for (end = 8; end != 0 && Entry->name[end - 1U] == ' '; end--) {
    }
    for (i = 0; i < end; i++) {
        /* 05h stands for a first character E5h, the mark of a free slot. */
        Name[length++] = i == 0 && Entry->name[0] == 0x05U ?
                         0xe5U : Entry->name[i];
    }
    for (end = 11; end != 8 && Entry->name[end - 1U] == ' '; end--) {
    }
    if (end != 8) {
        Name[length++] = '.';
        for (i = 8; i < end; i++) {
            Name[length++] = Entry->name[i];
        }
    }
    Name[length] = 0;
}

static UINT8 fat_short_name_checksum(const UINT8 *ShortName)
{
    UINT8 sum = 0;
    UINTN i;

    for (i = 0; i < 11U; i++) {
        sum = (UINT8)(((sum & 1U) << 7) + (sum >> 1) + ShortName[i]);
    }
    return sum;
}

/*
 * A VFAT long name precedes its short entry as entries with attribute 0Fh,
 * last part first (ordinal | 40h); each holds 13 UCS-2 characters and the
 * checksum of the short name.  A run whose ordinals or checksum do not fit
 * its short entry is ignored and the 8.3 name stands.
 */
#define FAT_LONG_NAME_DONE 0xffU

typedef struct {
    CHAR16 name[FAT_NAME_MAX + 1U];
    UINT32 first_slot;
    UINT8 checksum;
    UINT8 next;     /* ordinal expected next; 0 for no run */
} FW_FAT_LONG_NAME;

static FW_FAT_LONG_NAME mFatLongName;

static VOID fat_long_name_add(FW_FAT_LONG_NAME *Long, const UINT8 *Slot,
                              UINT32 Index)
{
    UINT8 ordinal = Slot[0] & (UINT8)~0x40U;
    UINTN base = (ordinal - 1U) * FAT_LONG_NAME_PART;
    UINTN i;

    /* An entry with another type than 0 is no part of a long name. */
    if (Slot[12] != 0) {
        Long->next = 0;
        return;
    }
    if ((Slot[0] & 0x40U) != 0 && ordinal != 0 && base < FAT_NAME_MAX) {
        fw_set_mem(Long->name, sizeof(Long->name), 0);
        Long->checksum = Slot[13];
        Long->first_slot = Index;
    } else if (Long->next == 0 || ordinal != Long->next ||
               Slot[13] != Long->checksum) {
        Long->next = 0;
        return;
    }
    for (i = 0; i < FAT_LONG_NAME_PART; i++) {
        UINT16 ch = fw_le16(Slot + mFatLongNamePosition[i]);

        if (ch == 0) {
            break;
        }
        if (base + i >= FAT_NAME_MAX) {
            Long->next = 0;
            return;
        }
        Long->name[base + i] = ch;
    }
    Long->next = ordinal == 1U ? FAT_LONG_NAME_DONE : (UINT8)(ordinal - 1U);
}

/* --- Directories --------------------------------------------------------- */

static UINT32 fat_entry_cluster(const FW_FAT_VOLUME *Volume,
                                const FAT_DIR_ENTRY *Entry)
{
    return Entry->cluster_lo |
           (Volume->fat_type == 32U ? (UINT32)Entry->cluster_hi << 16 : 0);
}

static VOID fat_set_entry_cluster(FAT_DIR_ENTRY *Entry, UINT32 Cluster)
{
    Entry->cluster_lo = (UINT16)Cluster;
    Entry->cluster_hi = (UINT16)(Cluster >> 16);
}

static BOOLEAN fat_is_long_name(const FAT_DIR_ENTRY *Entry)
{
    return (Entry->attr & 0x3fU) == FAT_ATTR_LONG_NAME;
}

/* A file or a directory: no free slot, long name or volume label. */
static BOOLEAN fat_is_file(const FAT_DIR_ENTRY *Entry)
{
    return Entry->name[0] != FAT_SLOT_END &&
           Entry->name[0] != FAT_SLOT_FREE &&
           (Entry->attr & FAT_ATTR_LABEL) == 0;
}

/*
 * One 32-byte slot of the directory that starts at Chain->first, in the
 * directory sector; NULL after the last one.
 */
static EFI_STATUS fat_directory_slot(FW_FAT_VOLUME *Volume,
                                     FW_FAT_CHAIN *Chain, UINT32 Index,
                                     FAT_DIR_ENTRY **Slot)
{
    UINT32 per_cluster = Volume->cluster_size / FAT_SLOT_SIZE;
    UINT32 lba;
    EFI_STATUS st;

    *Slot = NULL;
    if (Index >= FAT_DIRECTORY_SLOTS) {
        return EFI_SUCCESS;
    }
    if (Chain->first == 0) {
        if (Index >= Volume->root_slots) {
            return EFI_SUCCESS;
        }
        lba = Volume->root_dir_start + Index / FAT_SECTOR_SLOTS;
    } else {
        st = fat_chain_seek(Volume, Chain, Index / per_cluster);
        if (st != EFI_SUCCESS || Chain->cluster == 0) {
            return st;
        }
        lba = fat_cluster_lba(Volume, Chain->cluster) +
              Index % per_cluster / FAT_SECTOR_SLOTS;
    }
    st = fat_sector_load(Volume, &mFatDirectorySector, lba);
    if (st == EFI_SUCCESS) {
        *Slot = (FAT_DIR_ENTRY *)mFatDirectorySector.data +
                Index % FAT_SECTOR_SLOTS;
    }
    return st;
}

/* The first file at slot *Index or after it; *Index then is behind it. */
static EFI_STATUS fat_next_file(FW_FAT_VOLUME *Volume, FW_FAT_CHAIN *Chain,
                                UINT32 *Index, FW_FAT_FOUND *Found)
{
    FW_FAT_LONG_NAME *lfn = &mFatLongName;

    lfn->next = 0;
    for (;; (*Index)++) {
        FAT_DIR_ENTRY *slot;
        EFI_STATUS st = fat_directory_slot(Volume, Chain, *Index, &slot);

        if (st != EFI_SUCCESS) {
            return st;
        }
        if (slot == NULL || slot->name[0] == FAT_SLOT_END) {
            return EFI_NOT_FOUND;
        }
        if (slot->name[0] != FAT_SLOT_FREE && fat_is_long_name(slot)) {
            fat_long_name_add(lfn, (const UINT8 *)slot, *Index);
            continue;
        }
        if (!fat_is_file(slot)) {
            lfn->next = 0;
            continue;
        }
        Found->is_root = 0;
        Found->directory = Chain->first;
        Found->slot = *Index;
        Found->first_slot = *Index;
        fw_copy_mem(&Found->entry, slot, sizeof(Found->entry));
        if (lfn->next == FAT_LONG_NAME_DONE && lfn->name[0] != 0 &&
            lfn->checksum == fat_short_name_checksum(slot->name)) {
            Found->first_slot = lfn->first_slot;
            fw_copy_mem(Found->name, lfn->name, sizeof(Found->name));
        } else {
            fat_short_name_text(slot, Found->name);
        }
        (*Index)++;
        return EFI_SUCCESS;
    }
}

/* "." and "..", which every directory but the root begins with. */
static BOOLEAN fat_is_dot_entry(const FAT_DIR_ENTRY *Entry)
{
    return Entry->name[0] == '.';
}

static EFI_STATUS fat_find(FW_FAT_VOLUME *Volume, UINT32 Directory,
                           const CHAR16 *Name, UINTN Length,
                           FW_FAT_FOUND *Found)
{
    FW_FAT_CHAIN chain;
    UINT32 index = 0;
    EFI_STATUS st;

    fat_chain_start(Volume, &chain, Directory);
    while ((st = fat_next_file(Volume, &chain, &index, Found)) ==
           EFI_SUCCESS) {
        CHAR16 short_name[13];

        fat_short_name_text(&Found->entry, short_name);
        if (!fat_is_dot_entry(&Found->entry) &&
            (fat_names_equal(Found->name, Name, Length) ||
             fat_names_equal(short_name, Name, Length))) {
            return EFI_SUCCESS;
        }
    }
    return st;
}

/* The directory that ".." of Directory names; cluster 0 is the root. */
static EFI_STATUS fat_parent(FW_FAT_VOLUME *Volume, UINT32 Directory,
                             UINT32 *Parent)
{
    FW_FAT_CHAIN chain;
    FAT_DIR_ENTRY *slot;
    EFI_STATUS st;

    fat_chain_start(Volume, &chain, Directory);
    st = fat_directory_slot(Volume, &chain, 1, &slot);
    if (st != EFI_SUCCESS) {
        return st;
    }
    if (slot == NULL || slot->name[0] != '.' || slot->name[1] != '.' ||
        (slot->attr & FAT_ATTR_DIRECTORY) == 0) {
        return EFI_VOLUME_CORRUPTED;
    }
    *Parent = fat_entry_cluster(Volume, slot);
    if (*Parent == 0) {
        *Parent = Volume->root_cluster;
    }
    return *Parent == Volume->root_cluster || fat_is_cluster(Volume, *Parent) ?
           EFI_SUCCESS : EFI_VOLUME_CORRUPTED;
}

/* The directory entry of a directory that is known by its first cluster. */
static EFI_STATUS fat_find_directory(FW_FAT_VOLUME *Volume, UINT32 Directory,
                                     FW_FAT_FOUND *Found)
{
    FW_FAT_CHAIN chain;
    UINT32 parent;
    UINT32 index = 0;
    EFI_STATUS st;

    if (Directory == Volume->root_cluster) {
        fw_set_mem(Found, sizeof(*Found), 0);
        Found->is_root = 1;
        Found->entry.attr = FAT_ATTR_DIRECTORY;
        fat_set_entry_cluster(&Found->entry, Directory);
        return EFI_SUCCESS;
    }
    st = fat_parent(Volume, Directory, &parent);
    if (st != EFI_SUCCESS) {
        return st;
    }
    fat_chain_start(Volume, &chain, parent);
    while ((st = fat_next_file(Volume, &chain, &index, Found)) ==
           EFI_SUCCESS) {
        if ((Found->entry.attr & FAT_ATTR_DIRECTORY) != 0 &&
            !fat_is_dot_entry(&Found->entry) &&
            fat_entry_cluster(Volume, &Found->entry) == Directory) {
            return EFI_SUCCESS;
        }
    }
    return st == EFI_NOT_FOUND ? EFI_VOLUME_CORRUPTED : st;
}

/*
 * Follows Path from Directory.  When only its last name does not exist, the
 * result is EFI_NOT_FOUND with this name in *Leaf and the directory for it in
 * Found->directory.
 */
static EFI_STATUS fat_walk(FW_FAT_VOLUME *Volume, UINT32 Directory,
                           const CHAR16 *Path, FW_FAT_FOUND *Found,
                           const CHAR16 **Leaf, UINTN *LeafLength)
{
    BOOLEAN found = 0;
    EFI_STATUS st;

    *Leaf = NULL;
    *LeafLength = 0;
    if (fat_is_separator(*Path)) {
        Directory = Volume->root_cluster;
    }
    for (;;) {
        const CHAR16 *name;
        UINTN length;

        while (fat_is_separator(*Path)) {
            Path++;
        }
        if (*Path == 0) {
            return found ? EFI_SUCCESS :
                           fat_find_directory(Volume, Directory, Found);
        }
        for (name = Path; *Path != 0 && !fat_is_separator(*Path); Path++) {
        }
        length = (UINTN)(Path - name);
        if (length == 1U && name[0] == '.') {
            continue;
        }
        if (length == 2U && name[0] == '.' && name[1] == '.') {
            if (Directory == Volume->root_cluster) {
                return EFI_NOT_FOUND;
            }
            st = fat_parent(Volume, Directory, &Directory);
            if (st != EFI_SUCCESS) {
                return st;
            }
            found = 0;
            continue;
        }
        fat_trim_name(&name, &length);
        if (!fat_name_valid(name, length)) {
            return EFI_INVALID_PARAMETER;
        }
        st = fat_find(Volume, Directory, name, length, Found);
        if (st != EFI_SUCCESS) {
            while (fat_is_separator(*Path)) {
                Path++;
            }
            if (st == EFI_NOT_FOUND && *Path == 0) {
                Found->directory = Directory;
                *Leaf = name;
                *LeafLength = length;
            }
            return st;
        }
        if ((Found->entry.attr & FAT_ATTR_DIRECTORY) == 0) {
            return *Path == 0 ? EFI_SUCCESS : EFI_NOT_FOUND;
        }
        Directory = fat_entry_cluster(Volume, &Found->entry);
        if (!fat_is_cluster(Volume, Directory)) {
            return EFI_VOLUME_CORRUPTED;
        }
        found = 1;
    }
}

/* Adds a cluster to a directory. */
static EFI_STATUS fat_grow_directory(FW_FAT_VOLUME *Volume, UINT32 Directory)
{
    UINT32 clusters;
    UINT32 last;
    UINT32 cluster;
    EFI_STATUS st = fat_chain_measure(Volume, Directory, &clusters, &last);

    if (st == EFI_SUCCESS) {
        st = fat_allocate(Volume, 0, &cluster);
    }
    if (st == EFI_SUCCESS) {
        st = fat_clear_cluster(Volume, cluster);
        if (st == EFI_SUCCESS) {
            return fat_table_set(Volume, last, cluster);
        }
        (void)fat_free_chain(Volume, cluster);
    }
    return st;
}

/* Finds Count free slots in a row. */
static EFI_STATUS fat_reserve_slots(FW_FAT_VOLUME *Volume,
                                    FW_FAT_CHAIN *Chain, UINT32 Count,
                                    UINT32 *First)
{
    FAT_DIR_ENTRY *slot;
    BOOLEAN after_end = 0;
    UINT32 run = 0;
    UINT32 index;
    EFI_STATUS st;

    for (index = 0; run < Count; index++) {
        st = fat_directory_slot(Volume, Chain, index, &slot);
        if (st == EFI_SUCCESS && slot == NULL) {
            if (Chain->first == 0 || index >= FAT_DIRECTORY_SLOTS) {
                return EFI_VOLUME_FULL;
            }
            st = fat_grow_directory(Volume, Chain->first);
            if (st == EFI_SUCCESS) {
                Chain->cluster = 0;
                st = fat_directory_slot(Volume, Chain, index, &slot);
            }
            if (st == EFI_SUCCESS && slot == NULL) {
                st = EFI_VOLUME_CORRUPTED;
            }
        }
        if (st != EFI_SUCCESS) {
            return st;
        }
        after_end |= slot->name[0] == FAT_SLOT_END;
        run = after_end || slot->name[0] == FAT_SLOT_FREE ? run + 1U : 0;
    }
    *First = index - Count;
    if (after_end) {
        /* What follows the end mark can be anything, so move the mark. */
        st = fat_directory_slot(Volume, Chain, index, &slot);
        if (st != EFI_SUCCESS) {
            return st;
        }
        if (slot != NULL && slot->name[0] != FAT_SLOT_END) {
            slot->name[0] = FAT_SLOT_END;
            mFatDirectorySector.dirty = 1;
        }
    }
    return EFI_SUCCESS;
}

static UINT8 fat_short_name_character(CHAR16 Character, BOOLEAN *Exact)
{
    static const char illegal[] = " +,;=[].";
    UINTN i;

    for (i = 0; illegal[i] != 0; i++) {
        if (Character == (UINT8)illegal[i]) {
            *Exact = 0;
            return '_';
        }
    }
    /* The code page of the short names is not known. */
    if (Character >= 0x7fU) {
        *Exact = 0;
        return '_';
    }
    return fw_ascii_upper((UINT8)Character);
}

/*
 * The number after '~' in a short name with the same Keep characters before
 * it and the same extension as ShortName; 0 for another name.
 */
static UINT32 fat_short_name_number(const UINT8 *Entry, const UINT8 *ShortName,
                                    UINTN Keep, UINTN Digits)
{
    UINT32 number = 0;
    UINTN i;

    for (i = 0; i < 11U; i++) {
        UINT8 c = Entry[i];

        if (i < Keep || i >= 8U) {
            if (c != ShortName[i]) {
                return 0;
            }
        } else if (i == Keep) {
            if (c != '~') {
                return 0;
            }
        } else if (i <= Keep + Digits) {
            if (c < '0' || c > '9') {
                return 0;
            }
            number = number * 10U + (c - '0');
        } else if (c != ' ') {
            return 0;
        }
    }
    return number;
}

/*
 * The 8.3 name for a long name that is not in the directory yet.  It is the
 * long name in capital letters or, when that is not a short name, its first
 * characters with '~' and the lowest free number.
 */
static EFI_STATUS fat_make_short_name(FW_FAT_VOLUME *Volume,
                                      FW_FAT_CHAIN *Chain, const CHAR16 *Name,
                                      UINTN Length, UINT8 *ShortName)
{
    static UINT8 used[FAT_DIRECTORY_SLOTS / 8U];
    BOOLEAN exact = 1;
    UINTN base = 0;
    UINTN extension = 8;
    UINTN dot = Length;
    UINTN digits;
    UINT32 low;
    UINTN i;

    fw_set_mem(ShortName, 11U, ' ');
    for (i = Length; i-- > 1U && dot == Length;) {
        dot = Name[i] == '.' ? i : dot;
    }
    for (i = 0; i < dot; i++) {
        UINT8 c = fat_short_name_character(Name[i], &exact);

        if (Name[i] == ' ' || Name[i] == '.') {
            continue;
        }
        if (base == 8U) {
            exact = 0;
            break;
        }
        ShortName[base++] = c;
    }
    for (i = dot + 1U; i < Length; i++) {
        UINT8 c = fat_short_name_character(Name[i], &exact);

        if (Name[i] == ' ') {
            continue;
        }
        if (extension == 11U) {
            exact = 0;
            break;
        }
        ShortName[extension++] = c;
    }
    if (exact && base != 0) {
        return EFI_SUCCESS;
    }
    /* A directory has less than FAT_DIRECTORY_SLOTS names. */
    for (digits = 1, low = 1; digits <= 5U; digits++, low *= 10U) {
        UINTN keep = base < 7U - digits ? base : 7U - digits;
        UINT32 index;
        UINT32 number;

        fw_set_mem(used, sizeof(used), 0);
        for (index = 0;; index++) {
            FAT_DIR_ENTRY *slot;
            EFI_STATUS st = fat_directory_slot(Volume, Chain, index, &slot);

            if (st != EFI_SUCCESS) {
                return st;
            }
            if (slot == NULL || slot->name[0] == FAT_SLOT_END) {
                break;
            }
            if (fat_is_file(slot)) {
                number = fat_short_name_number(slot->name, ShortName, keep,
                                               digits);
                if (number < FAT_DIRECTORY_SLOTS) {
                    used[number / 8U] |= (UINT8)(1U << (number % 8U));
                }
            }
        }
        for (number = low;
             number < low * 10U && number < FAT_DIRECTORY_SLOTS; number++) {
            if ((used[number / 8U] & (1U << (number % 8U))) == 0) {
                fw_set_mem(ShortName + keep, 8U - keep, ' ');
                ShortName[keep] = '~';
                for (i = digits; i != 0; i--, number /= 10U) {
                    ShortName[keep + i] = (UINT8)('0' + number % 10U);
                }
                return EFI_SUCCESS;
            }
        }
    }
    return EFI_VOLUME_FULL;
}

/*
 * Writes the directory entry of a file that Found->directory does not have
 * yet: Found->entry with a new name.
 */
static EFI_STATUS fat_add_entry(FW_FAT_VOLUME *Volume, FW_FAT_FOUND *Found,
                                const CHAR16 *Name, UINTN Length)
{
    FAT_DIR_ENTRY entry;
    FW_FAT_CHAIN chain;
    CHAR16 short_name[13];
    UINT32 parts = 0;
    UINT32 first;
    UINT32 i;
    EFI_STATUS st;

    fw_copy_mem(&entry, &Found->entry, sizeof(entry));
    fat_chain_start(Volume, &chain, Found->directory);
    st = fat_make_short_name(Volume, &chain, Name, Length, entry.name);
    if (st != EFI_SUCCESS) {
        return st;
    }
    fat_short_name_text(&entry, short_name);
    for (i = 0; i < Length && Name[i] == short_name[i]; i++) {
    }
    if (i != Length || short_name[i] != 0) {
        parts = ((UINT32)Length + FAT_LONG_NAME_PART - 1U) /
                FAT_LONG_NAME_PART;
    }
    st = fat_reserve_slots(Volume, &chain, parts + 1U, &first);
    for (i = 0; st == EFI_SUCCESS && i <= parts; i++) {
        FAT_DIR_ENTRY *slot;
        UINT8 *raw;
        UINT32 k;

        st = fat_directory_slot(Volume, &chain, first + i, &slot);
        if (st != EFI_SUCCESS) {
            break;
        }
        mFatDirectorySector.dirty = 1;
        if (i == parts) {
            fw_copy_mem(slot, &entry, sizeof(entry));
            break;
        }
        raw = (UINT8 *)slot;
        fw_set_mem(raw, FAT_SLOT_SIZE, 0);
        raw[0] = (UINT8)((parts - i) | (i == 0 ? 0x40U : 0));
        raw[11] = FAT_ATTR_LONG_NAME;
        raw[13] = fat_short_name_checksum(entry.name);
        for (k = 0; k < FAT_LONG_NAME_PART; k++) {
            UINTN at = (parts - i - 1U) * FAT_LONG_NAME_PART + k;
            UINT16 ch = at < Length ? Name[at] : at == Length ? 0 : 0xffffU;

            raw[mFatLongNamePosition[k]] = (UINT8)ch;
            raw[mFatLongNamePosition[k] + 1U] = (UINT8)(ch >> 8);
        }
    }
    if (st != EFI_SUCCESS) {
        return st;
    }
    fw_copy_mem(&Found->entry, &entry, sizeof(entry));
    Found->first_slot = first;
    Found->slot = first + parts;
    fw_copy_mem(Found->name, Name, Length * sizeof(CHAR16));
    Found->name[Length] = 0;
    return EFI_SUCCESS;
}

static EFI_STATUS fat_remove_entry(FW_FAT_VOLUME *Volume,
                                   const FW_FAT_FOUND *Found)
{
    FW_FAT_CHAIN chain;
    UINT32 index;

    fat_chain_start(Volume, &chain, Found->directory);
    for (index = Found->first_slot; index <= Found->slot; index++) {
        FAT_DIR_ENTRY *slot;
        EFI_STATUS st = fat_directory_slot(Volume, &chain, index, &slot);

        if (st != EFI_SUCCESS || slot == NULL) {
            return st != EFI_SUCCESS ? st : EFI_VOLUME_CORRUPTED;
        }
        slot->name[0] = FAT_SLOT_FREE;
        mFatDirectorySector.dirty = 1;
    }
    return EFI_SUCCESS;
}

static EFI_STATUS fat_store_entry(FW_FAT_VOLUME *Volume,
                                  const FW_FAT_FOUND *Found)
{
    FW_FAT_CHAIN chain;
    FAT_DIR_ENTRY *slot;
    EFI_STATUS st;

    fat_chain_start(Volume, &chain, Found->directory);
    st = fat_directory_slot(Volume, &chain, Found->slot, &slot);
    if (st != EFI_SUCCESS || slot == NULL) {
        return st != EFI_SUCCESS ? st : EFI_VOLUME_CORRUPTED;
    }
    fw_copy_mem(slot, &Found->entry, sizeof(*slot));
    mFatDirectorySector.dirty = 1;
    return EFI_SUCCESS;
}

/* --- Times --------------------------------------------------------------- */

/* A FAT time is local time of the years 1980 to 2107, in steps of 2 s. */
typedef struct {
    UINT16 date;
    UINT16 time;
    UINT8 odd_second;
} FW_FAT_TIME;

static BOOLEAN fat_time_from_efi(const EFI_TIME *Time, FW_FAT_TIME *Result)
{
    if (!efi_time_valid(Time) || Time->Year < 1980U || Time->Year > 2107U) {
        return 0;
    }
    Result->date = (UINT16)((Time->Year - 1980U) << 9 | Time->Month << 5 |
                            Time->Day);
    Result->time = (UINT16)(Time->Hour << 11 | Time->Minute << 5 |
                            Time->Second / 2U);
    Result->odd_second = Time->Second % 2U;
    return 1;
}

static VOID fat_time_to_efi(UINT16 Date, UINT16 TimeOfDay, UINT8 Tenths,
                            UINT8 *Buffer)
{
    EFI_TIME time;

    fw_set_mem(&time, sizeof(time), 0);
    time.Year = (UINT16)(1980U + (Date >> 9));
    time.Month = (Date >> 5) & 15U;
    time.Day = Date & 31U;
    time.Hour = (UINT8)(TimeOfDay >> 11);
    time.Minute = (TimeOfDay >> 5) & 63U;
    time.Second = (UINT8)((TimeOfDay & 31U) * 2U + Tenths / 100U);
    time.TimeZone = FAT_TIME_ZONE_NONE;
    if (!efi_time_valid(&time)) {
        /* No time; 0 also leaves the entry as it is in SetInfo. */
        fw_set_mem(&time, sizeof(time), 0);
    }
    fw_copy_mem(Buffer, &time, sizeof(time));
}

/* Returns the odd second, which only the time of the creation has. */
static UINT8 fat_stamp_modified(FAT_DIR_ENTRY *Entry)
{
    FW_FAT_TIME stamp = { FAT_DATE_1980, 0, 0 };
    EFI_TIME now;

    if (rs_get_time(&now, NULL) == EFI_SUCCESS) {
        (void)fat_time_from_efi(&now, &stamp);
    }
    Entry->mod_date = stamp.date;
    Entry->mod_time = stamp.time;
    Entry->acc_date = Entry->mod_date;
    Entry->attr |= FAT_ATTR_ARCHIVE;
    return stamp.odd_second;
}

/* --- Volumes ------------------------------------------------------------- */

static EFI_STATUS fat_read_geometry(FW_FAT_VOLUME *Volume)
{
    EFI_BLOCK_IO_PROTOCOL *block = Volume->block_io;
    const EFI_BLOCK_IO_MEDIA *media = block->Media;
    UINT8 sec[FAT_SECTOR_SIZE];
    UINT32 sector_size;
    UINT32 units;               /* of FAT_SECTOR_SIZE in a sector */
    UINT32 total_sectors;
    UINT32 fat_size;
    UINT32 root_dir_start;
    UINT32 root_dir_sectors;
    UINT32 cluster_count;
    UINT32 root_cluster = 0;
    UINT32 active_table = 0;
    UINT16 reserved;
    UINT16 root_entries;
    UINT8 sectors_per_cluster;
    UINT8 fats;
    UINT8 fat_type;
    EFI_STATUS st;

    st = block_io_transfer_bytes(block, 0, media->MediaId, 0, sizeof(sec),
                                 sec);
    if (st == EFI_MEDIA_CHANGED) {
        st = block_io_transfer_bytes(block, 0, media->MediaId, 0, sizeof(sec),
                                     sec);
    }
    if (st != EFI_SUCCESS) {
        return st;
    }
    /*
     * The signature 55h AAh is not necessary, as on the rx2600, but a volume
     * must not be larger than its partition ("fatgen103", page 14).
     */
    sector_size = fw_le16(sec + 11);
    units = sector_size / FAT_SECTOR_SIZE;
    sectors_per_cluster = sec[13];
    reserved = fw_le16(sec + 14);
    fats = sec[16];
    root_entries = fw_le16(sec + 17);
    total_sectors = fw_le16(sec + 19) != 0 ? fw_le16(sec + 19) :
                                             fw_le32(sec + 32);
    fat_size = fw_le16(sec + 22) != 0 ? fw_le16(sec + 22) : fw_le32(sec + 36);
    if (sector_size < FAT_SECTOR_SIZE || sector_size > FAT_SECTOR_SIZE_MAX ||
        (sector_size & (sector_size - 1U)) != 0 || sectors_per_cluster == 0 ||
        (sectors_per_cluster & (sectors_per_cluster - 1U)) != 0 ||
        reserved == 0 || fats == 0 || total_sectors == 0 || fat_size == 0 ||
        total_sectors > 0xffffffffU / units ||
        (UINT64)total_sectors * sector_size >
            (media->LastBlock + 1U) * media->BlockSize) {
        return EFI_VOLUME_CORRUPTED;
    }
    root_dir_sectors = ((UINT32)root_entries * FAT_SLOT_SIZE +
                        sector_size - 1U) / sector_size;
    if ((UINT64)reserved + (UINT64)fats * fat_size + root_dir_sectors >=
        total_sectors) {
        return EFI_VOLUME_CORRUPTED;
    }
    root_dir_start = reserved + (UINT32)fats * fat_size;
    cluster_count = (total_sectors - root_dir_start - root_dir_sectors) /
                    sectors_per_cluster;
    if (cluster_count == 0) {
        return EFI_VOLUME_CORRUPTED;
    }
    fat_type = cluster_count < 4085U ? 12U :
               cluster_count < 65525U ? 16U : 32U;
    if (fat_type == 32U) {
        root_cluster = fw_le32(sec + 44) & 0x0fffffffU;
        if (fw_le16(sec + 22) != 0 || root_entries != 0 ||
            fw_le16(sec + 42) != 0 || root_cluster < 2U ||
            root_cluster >= cluster_count + 2U) {
            return EFI_VOLUME_CORRUPTED;
        }
        /* Extended flags: with bit 7 only one copy of the table is used. */
        if ((fw_le16(sec + 40) & 0x80U) != 0) {
            active_table = fw_le16(sec + 40) & 15U;
            if (active_table >= fats) {
                return EFI_VOLUME_CORRUPTED;
            }
        }
    } else if (fw_le16(sec + 22) == 0 || root_entries == 0) {
        return EFI_VOLUME_CORRUPTED;
    }
    /* The table must have an entry for each cluster. */
    if ((UINT64)fat_size * sector_size * 8U / fat_type <
        (UINT64)cluster_count + 2U) {
        cluster_count = (UINT32)((UINT64)fat_size * sector_size * 8U /
                                 fat_type) - 2U;
    }
    if (cluster_count > FAT32_BAD_CLUSTER - 2U) {
        cluster_count = FAT32_BAD_CLUSTER - 2U;
    }

    fat_sector_forget(Volume);
    Volume->media_id = media->MediaId;
    Volume->fat_type = fat_type;
    Volume->sec_per_cluster = sectors_per_cluster * units;
    Volume->cluster_size = sectors_per_cluster * sector_size;
    Volume->table_start = (reserved + active_table * fat_size) * units;
    Volume->table_copies = fat_type == 32U &&
                           (fw_le16(sec + 40) & 0x80U) != 0 ? 1U : fats;
    Volume->secs_per_fat = fat_size * units;
    Volume->root_cluster = root_cluster;
    Volume->root_dir_start = root_dir_start * units;
    Volume->root_slots = root_entries;
    Volume->data_start = (root_dir_start + root_dir_sectors) * units;
    Volume->total_sectors = total_sectors * units;
    Volume->cluster_count = cluster_count;
    Volume->info_sector = fat_type == 32U && fw_le16(sec + 48) < reserved ?
                          fw_le16(sec + 48) * units : 0;
    Volume->info_changed = 0;
    Volume->free_clusters = FAT_COUNT_UNKNOWN;
    Volume->next_free = 2;
    return EFI_SUCCESS;
}

BOOLEAN fw_fat_volume_init(FW_FAT_VOLUME *Volume, EFI_HANDLE Handle,
                           EFI_BLOCK_IO_PROTOCOL *Block)
{
    if (Volume == NULL || Block == NULL || Block->Media == NULL ||
        !Block->Media->MediaPresent) {
        return 0;
    }
    fw_set_mem(Volume, sizeof(*Volume), 0);
    Volume->handle = Handle;
    Volume->block_io = Block;
    if (fat_read_geometry(Volume) != EFI_SUCCESS) {
        fw_set_mem(Volume, sizeof(*Volume), 0);
        return 0;
    }
    Volume->simple_fs.Revision = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_REVISION;
    Volume->simple_fs.OpenVolume = fat_open_volume;
    Volume->valid = 1;
    return 1;
}

BOOLEAN fw_fat_volume_busy(const FW_FAT_VOLUME *Volume)
{
    UINTN i;

    for (i = 0; i < FW_ARRAY_SIZE(mFatNodes); i++) {
        if (mFatNodes[i].handles != 0 && mFatNodes[i].volume == Volume) {
            return 1;
        }
    }
    return 0;
}

/*
 * An image can write the blocks of a volume or format it while it has no
 * file open there (EFI 1.10 11.4), and the medium can change.
 */
static EFI_STATUS fat_refresh_volume(FW_FAT_VOLUME *Volume)
{
    if (Volume == NULL || !Volume->valid) {
        return EFI_NOT_FOUND;
    }
    if (fw_fat_volume_busy(Volume) &&
        Volume->media_id == Volume->block_io->Media->MediaId) {
        return EFI_SUCCESS;
    }
    return fat_read_geometry(Volume);
}

/* The volume label is an entry of the root directory; NULL without one. */
static EFI_STATUS fat_label_slot(FW_FAT_VOLUME *Volume, FW_FAT_CHAIN *Chain,
                                 FAT_DIR_ENTRY **Slot)
{
    UINT32 index;

    fat_chain_start(Volume, Chain, Volume->root_cluster);
    for (index = 0;; index++) {
        EFI_STATUS st = fat_directory_slot(Volume, Chain, index, Slot);

        if (st != EFI_SUCCESS || *Slot == NULL) {
            return st;
        }
        if ((*Slot)->name[0] == FAT_SLOT_END) {
            *Slot = NULL;
            return EFI_SUCCESS;
        }
        if ((*Slot)->name[0] != FAT_SLOT_FREE && !fat_is_long_name(*Slot) &&
            ((*Slot)->attr & (FAT_ATTR_LABEL | FAT_ATTR_DIRECTORY)) ==
                FAT_ATTR_LABEL) {
            return EFI_SUCCESS;
        }
    }
}

/* --- Open files ---------------------------------------------------------- */

static UINT32 fat_node_cluster(const FW_FAT_NODE *Node)
{
    return fat_entry_cluster(Node->volume, &Node->file.entry);
}

static BOOLEAN fat_node_is_directory(const FW_FAT_NODE *Node)
{
    return (Node->file.entry.attr & FAT_ATTR_DIRECTORY) != 0;
}

/* The status of a service on a handle, before it does anything. */
static EFI_STATUS fat_node_status(const FW_FAT_NODE *Node)
{
    if (Node->deleted) {
        return EFI_DEVICE_ERROR;
    }
    return Node->media_id == Node->volume->media_id ? EFI_SUCCESS :
                                                      EFI_MEDIA_CHANGED;
}

/* The same for a service that writes. */
static EFI_STATUS fat_write_status(const FW_FILE *File)
{
    EFI_STATUS st = fat_node_status(File->fat_node);

    if (st != EFI_SUCCESS) {
        return st;
    }
    return File->fat_node->volume->block_io->Media->ReadOnly ?
           EFI_WRITE_PROTECTED :
           File->writable ? EFI_SUCCESS : EFI_ACCESS_DENIED;
}

static FW_FAT_NODE *fat_node_open(FW_FAT_VOLUME *Volume,
                                  const FW_FAT_FOUND *Found)
{
    FW_FAT_NODE *unused = NULL;
    UINTN i;

    for (i = 0; i < FW_ARRAY_SIZE(mFatNodes); i++) {
        FW_FAT_NODE *node = &mFatNodes[i];

        if (node->handles == 0) {
            unused = node;
        } else if (node->volume == Volume &&
                   fat_node_status(node) == EFI_SUCCESS &&
                   node->file.is_root == Found->is_root &&
                   node->file.directory == Found->directory &&
                   node->file.slot == Found->slot) {
            node->handles++;
            return node;
        }
    }
    if (unused != NULL) {
        unused->handles = 1;
        unused->volume = Volume;
        unused->media_id = Volume->media_id;
        unused->deleted = 0;
        unused->modified = 0;
        unused->clusters = FAT_COUNT_UNKNOWN;
        fw_copy_mem(&unused->file, Found, sizeof(*Found));
        fat_chain_start(Volume, &unused->chain,
                        fat_entry_cluster(Volume, &Found->entry));
    }
    return unused;
}

static EFI_STATUS fat_node_measure(FW_FAT_NODE *Node)
{
    if (Node->clusters != FAT_COUNT_UNKNOWN) {
        return EFI_SUCCESS;
    }
    return fat_chain_measure(Node->volume, fat_node_cluster(Node),
                             &Node->clusters, &Node->last_cluster);
}

static UINT32 fat_clusters_for(const FW_FAT_VOLUME *Volume, UINT32 Size)
{
    return Size / Volume->cluster_size + (Size % Volume->cluster_size != 0);
}

/* Gives a file at least Clusters clusters, or all that the volume has. */
static EFI_STATUS fat_node_grow(FW_FAT_NODE *Node, UINT32 Clusters)
{
    EFI_STATUS st = fat_node_measure(Node);

    while (st == EFI_SUCCESS && Node->clusters < Clusters) {
        UINT32 cluster;

        st = fat_allocate(Node->volume, Node->last_cluster, &cluster);
        if (st == EFI_SUCCESS) {
            if (Node->clusters == 0) {
                fat_set_entry_cluster(&Node->file.entry, cluster);
                fat_chain_start(Node->volume, &Node->chain, cluster);
            }
            Node->last_cluster = cluster;
            Node->clusters++;
        }
    }
    return st;
}

/* Frees the clusters of a file after the first Clusters ones. */
static EFI_STATUS fat_node_cut(FW_FAT_NODE *Node, UINT32 Clusters)
{
    FW_FAT_VOLUME *volume = Node->volume;
    UINT32 rest = fat_node_cluster(Node);
    EFI_STATUS st = fat_node_measure(Node);

    if (st != EFI_SUCCESS || Node->clusters <= Clusters) {
        return st;
    }
    if (Clusters == 0) {
        fat_set_entry_cluster(&Node->file.entry, 0);
        Node->last_cluster = 0;
    } else {
        st = fat_chain_seek(volume, &Node->chain, Clusters - 1U);
        if (st == EFI_SUCCESS) {
            Node->last_cluster = Node->chain.cluster;
            st = fat_next_cluster(volume, Node->last_cluster, &rest);
        }
        if (st == EFI_SUCCESS) {
            st = fat_table_set(volume, Node->last_cluster, FAT_CHAIN_END);
        }
    }
    if (st != EFI_SUCCESS) {
        return st;
    }
    Node->clusters = Clusters;
    fat_chain_start(volume, &Node->chain, fat_node_cluster(Node));
    return fat_free_chain(volume, rest);
}

/*
 * Moves *Size bytes of the file at Position; a write without a Buffer
 * writes zeros.  *Size gets the bytes moved: a chain that ends before the
 * size of its file, as on the OpenVMS V8.1 DVD, gives a short read.
 */
static EFI_STATUS fat_node_transfer(FW_FAT_NODE *Node, BOOLEAN Write,
                                    UINT32 Position, UINT8 *Buffer,
                                    UINT32 *Size)
{
    FW_FAT_VOLUME *volume = Node->volume;
    EFI_STATUS st = EFI_SUCCESS;
    UINT32 done = 0;

    while (done < *Size) {
        UINT32 within = Position % volume->cluster_size;
        UINT32 offset = Position % FAT_SECTOR_SIZE;
        UINT32 chunk = *Size - done;
        UINT32 lba;

        st = fat_chain_seek(volume, &Node->chain,
                            Position / volume->cluster_size);
        if (st != EFI_SUCCESS || Node->chain.cluster == 0) {
            break;
        }
        lba = fat_cluster_lba(volume, Node->chain.cluster) +
              within / FAT_SECTOR_SIZE;
        if (chunk > volume->cluster_size - within) {
            chunk = volume->cluster_size - within;
        }
        if (offset == 0 && chunk >= FAT_SECTOR_SIZE) {
            VOID *data = Buffer != NULL ? Buffer + done : mFatZero;

            if (Buffer == NULL && chunk > sizeof(mFatZero)) {
                chunk = sizeof(mFatZero);
            }
            chunk -= chunk % FAT_SECTOR_SIZE;
            st = Write ? fat_write_data(volume, lba, chunk / FAT_SECTOR_SIZE,
                                        data) :
                         fat_transfer(volume, 0, lba, chunk / FAT_SECTOR_SIZE,
                                      data);
        } else {
            UINT8 sector[FAT_SECTOR_SIZE];

            if (chunk > FAT_SECTOR_SIZE - offset) {
                chunk = FAT_SECTOR_SIZE - offset;
            }
            st = fat_transfer(volume, 0, lba, 1, sector);
            if (st == EFI_SUCCESS && Write) {
                fw_copy_mem(sector + offset,
                            Buffer != NULL ? Buffer + done : mFatZero, chunk);
                st = fat_write_data(volume, lba, 1, sector);
            } else if (st == EFI_SUCCESS) {
                fw_copy_mem(Buffer + done, sector + offset, chunk);
            }
        }
        if (st != EFI_SUCCESS) {
            break;
        }
        done += chunk;
        Position += chunk;
    }
    *Size = done;
    return st;
}

/* Changes the size of a file; new bytes are 0. */
static EFI_STATUS fat_node_resize(FW_FAT_NODE *Node, UINT32 Size)
{
    FW_FAT_VOLUME *volume = Node->volume;
    UINT32 old_size = Node->file.entry.size;
    UINT32 gap = Size > old_size ? Size - old_size : 0;
    EFI_STATUS st = fat_node_grow(Node, fat_clusters_for(volume, Size));

    if (st == EFI_SUCCESS && gap != 0) {
        st = fat_node_transfer(Node, 1, old_size, NULL, &gap);
    }
    if (st == EFI_SUCCESS) {
        Node->file.entry.size = Size;
        return fat_node_cut(Node, fat_clusters_for(volume, Size));
    }
    (void)fat_node_cut(Node, fat_clusters_for(volume, old_size));
    return st;
}

static UINT32 fat_file_start_directory(const FW_FILE *Base)
{
    const FW_FAT_NODE *node = Base->fat_node;

    return fat_node_is_directory(node) ? fat_node_cluster(node) :
                                         node->file.directory;
}

static EFI_STATUS fat_file_attach(FW_FILE *File, FW_FAT_VOLUME *Volume,
                                  const FW_FAT_FOUND *Found,
                                  BOOLEAN Writable)
{
    File->fat_node = fat_node_open(Volume, Found);
    if (File->fat_node == NULL) {
        return EFI_OUT_OF_RESOURCES;
    }
    File->fs_kind = FW_FS_FAT;
    File->is_root = Found->is_root;
    File->is_dir = fat_node_is_directory(File->fat_node);
    File->writable = Writable;
    return EFI_SUCCESS;
}

EFI_STATUS fw_fat_open_root(FW_FAT_VOLUME *Volume, FW_FILE *File)
{
    FW_FAT_FOUND found;
    EFI_STATUS st = fat_refresh_volume(Volume);

    if (st == EFI_SUCCESS) {
        st = fat_find_directory(Volume, Volume->root_cluster, &found);
    }
    return st != EFI_SUCCESS ? st :
           fat_file_attach(File, Volume, &found,
                           !Volume->block_io->Media->ReadOnly);
}

/* Creates a file or a directory with its "." and "..". */
static EFI_STATUS fat_create(FW_FAT_VOLUME *Volume, FW_FAT_FOUND *Found,
                             const CHAR16 *Name, UINTN Length,
                             UINT8 Attributes)
{
    FAT_DIR_ENTRY *entry = &Found->entry;
    UINT32 cluster = 0;
    EFI_STATUS st = EFI_SUCCESS;

    fw_set_mem(entry, sizeof(*entry), 0);
    entry->attr = Attributes;
    entry->crt_time_tenth = (UINT8)(fat_stamp_modified(entry) * 100U);
    entry->crt_date = entry->mod_date;
    entry->crt_time = entry->mod_time;
    if ((Attributes & FAT_ATTR_DIRECTORY) != 0) {
        FW_FAT_CHAIN chain;
        FAT_DIR_ENTRY *slot;

        st = fat_allocate(Volume, 0, &cluster);
        if (st != EFI_SUCCESS) {
            return st;
        }
        fat_set_entry_cluster(entry, cluster);
        fat_chain_start(Volume, &chain, cluster);
        st = fat_clear_cluster(Volume, cluster);
        if (st == EFI_SUCCESS) {
            st = fat_directory_slot(Volume, &chain, 0, &slot);
        }
        if (st == EFI_SUCCESS) {
            UINTN i;

            for (i = 0; i < 2U; i++) {
                fw_copy_mem(&slot[i], entry, sizeof(*entry));
                fw_set_mem(slot[i].name, sizeof(slot[i].name), ' ');
                fw_set_mem(slot[i].name, i + 1U, '.');
                slot[i].attr = FAT_ATTR_DIRECTORY;
            }
            fat_set_entry_cluster(&slot[1],
                                  Found->directory == Volume->root_cluster ?
                                  0 : Found->directory);
            mFatDirectorySector.dirty = 1;
        }
    }
    if (st == EFI_SUCCESS) {
        st = fat_add_entry(Volume, Found, Name, Length);
    }
    if (st != EFI_SUCCESS && cluster != 0) {
        (void)fat_free_chain(Volume, cluster);
    }
    return st;
}

EFI_STATUS fw_fat_open(const FW_FILE *Base, FW_FILE *File, const CHAR16 *Path,
                       UINT64 OpenMode, UINT64 Attributes)
{
    FW_FAT_VOLUME *volume = Base->fat_node->volume;
    BOOLEAN writable = (OpenMode & EFI_FILE_MODE_WRITE) != 0;
    FW_FAT_FOUND found;
    const CHAR16 *leaf;
    UINTN leaf_length;
    EFI_STATUS st = fat_node_status(Base->fat_node);

    if (st != EFI_SUCCESS) {
        return st;
    }
    if (*Path == 0) {
        return EFI_INVALID_PARAMETER;
    }
    if (writable && volume->block_io->Media->ReadOnly) {
        return EFI_WRITE_PROTECTED;
    }
    st = fat_walk(volume, fat_file_start_directory(Base), Path, &found, &leaf,
                  &leaf_length);
    if (st == EFI_NOT_FOUND && leaf != NULL &&
        (OpenMode & EFI_FILE_MODE_CREATE) != 0) {
        st = fat_sync(volume, fat_create(volume, &found, leaf, leaf_length,
                                         (UINT8)Attributes));
    } else if (st == EFI_SUCCESS && writable &&
               (found.entry.attr & (FAT_ATTR_READ_ONLY |
                                    FAT_ATTR_DIRECTORY)) ==
                   FAT_ATTR_READ_ONLY) {
        st = EFI_ACCESS_DENIED;
    }
    return st != EFI_SUCCESS ? st :
                               fat_file_attach(File, volume, &found, writable);
}

static EFI_STATUS fat_flush_device(FW_FAT_NODE *Node)
{
    EFI_BLOCK_IO_PROTOCOL *block = Node->volume->block_io;

    if (!Node->modified) {
        return EFI_SUCCESS;
    }
    Node->modified = 0;
    return block->FlushBlocks(block);
}

EFI_STATUS fw_fat_close(FW_FILE *File)
{
    FW_FAT_NODE *node = File->fat_node;

    if (fat_node_status(node) == EFI_SUCCESS) {
        (void)fat_flush_device(node);
    }
    node->handles--;
    File->fat_node = NULL;
    return EFI_SUCCESS;
}

EFI_STATUS fw_fat_flush(FW_FILE *File)
{
    EFI_STATUS st = fat_write_status(File);

    return st != EFI_SUCCESS ? st : fat_flush_device(File->fat_node);
}

static EFI_STATUS fat_directory_empty(FW_FAT_NODE *Node)
{
    FW_FAT_FOUND found;
    FW_FAT_CHAIN chain;
    UINT32 index = 0;
    EFI_STATUS st;

    fat_chain_start(Node->volume, &chain, fat_node_cluster(Node));
    do {
        st = fat_next_file(Node->volume, &chain, &index, &found);
    } while (st == EFI_SUCCESS && fat_is_dot_entry(&found.entry));
    return st == EFI_NOT_FOUND ? EFI_SUCCESS :
           st == EFI_SUCCESS ? EFI_ACCESS_DENIED : st;
}

/* Does not close File. */
EFI_STATUS fw_fat_delete(FW_FILE *File)
{
    FW_FAT_NODE *node = File->fat_node;
    EFI_STATUS st = fat_write_status(File);

    if (st != EFI_SUCCESS) {
        return st;
    }
    if (node->file.is_root) {
        return EFI_ACCESS_DENIED;
    }
    if (fat_node_is_directory(node)) {
        st = fat_directory_empty(node);
        if (st != EFI_SUCCESS) {
            return st;
        }
    }
    st = fat_remove_entry(node->volume, &node->file);
    if (st == EFI_SUCCESS) {
        node->deleted = 1;
        node->modified = 1;
        st = fat_free_chain(node->volume, fat_node_cluster(node));
    }
    st = fat_sync(node->volume, st);
    (void)fat_flush_device(node);
    return st;
}

UINT64 fw_fat_file_size(const FW_FILE *File)
{
    return File->fat_node->file.entry.size;
}

static EFI_STATUS fat_fill_info(FW_FAT_VOLUME *Volume,
                                const FAT_DIR_ENTRY *Entry,
                                FW_EFI_FILE_INFO *Info)
{
    UINT32 clusters;
    UINT32 last;

    Info->FileSize = Entry->size;
    Info->PhysicalSize = (UINT64)fat_clusters_for(Volume, Entry->size) *
                         Volume->cluster_size;
    Info->Attribute = Entry->attr & EFI_FILE_VALID_ATTR;
    fat_time_to_efi(Entry->crt_date, Entry->crt_time, Entry->crt_time_tenth,
                    Info->CreateTime);
    fat_time_to_efi(Entry->acc_date, 0, 0, Info->LastAccessTime);
    fat_time_to_efi(Entry->mod_date, Entry->mod_time, 0,
                    Info->ModificationTime);
    if ((Entry->attr & FAT_ATTR_DIRECTORY) != 0) {
        UINT32 first = fat_entry_cluster(Volume, Entry);
        EFI_STATUS st;

        /* The entry of a directory has no size. */
        if (first == 0) {
            first = Volume->root_cluster;
        }
        st = fat_chain_measure(Volume, first, &clusters, &last);
        if (st != EFI_SUCCESS) {
            return st;
        }
        Info->PhysicalSize = first == 0 ?
            (UINT64)Volume->root_slots * FAT_SLOT_SIZE :
            (UINT64)clusters * Volume->cluster_size;
        Info->FileSize = Info->PhysicalSize;
    }
    return EFI_SUCCESS;
}

EFI_STATUS fw_fat_file_info(FW_FILE *File, FW_EFI_FILE_INFO *Info,
                            const CHAR16 **Name)
{
    FW_FAT_NODE *node = File->fat_node;
    EFI_STATUS st = fat_node_status(node);

    *Name = node->file.name;
    return st != EFI_SUCCESS ? st : fat_fill_info(node->volume,
                                                  &node->file.entry, Info);
}

/* The next entry of a directory; EFI_NOT_FOUND after the last one. */
EFI_STATUS fw_fat_read_directory(FW_FILE *File, FW_EFI_FILE_INFO *Info,
                                 const CHAR16 **Name, UINT64 *Next)
{
    static FW_FAT_FOUND found;
    FW_FAT_NODE *node = File->fat_node;
    UINT32 index = (UINT32)File->position;
    EFI_STATUS st = fat_node_status(node);

    if (st == EFI_SUCCESS) {
        st = fat_next_file(node->volume, &node->chain, &index, &found);
    }
    if (st != EFI_SUCCESS) {
        return st;
    }
    *Name = found.name;
    *Next = index;
    return fat_fill_info(node->volume, &found.entry, Info);
}

EFI_STATUS fw_fat_read(FW_FILE *File, UINTN *BufferSize, VOID *Buffer)
{
    FW_FAT_NODE *node = File->fat_node;
    UINT32 file_size = node->file.entry.size;
    UINT32 size = 0;
    EFI_STATUS st = fat_node_status(node);

    if (st == EFI_SUCCESS && File->position < file_size) {
        size = file_size - (UINT32)File->position;
        size = *BufferSize < size ? (UINT32)*BufferSize : size;
        st = fat_node_transfer(node, 0, (UINT32)File->position, Buffer, &size);
    }
    File->position += size;
    *BufferSize = size;
    return st;
}

EFI_STATUS fw_fat_write(FW_FILE *File, UINTN *BufferSize, VOID *Buffer)
{
    FW_FAT_NODE *node = File->fat_node;
    FAT_DIR_ENTRY *entry = &node->file.entry;
    UINT32 cluster_size = node->volume->cluster_size;
    UINT32 position = (UINT32)File->position;
    UINT32 size = (UINT32)*BufferSize;
    EFI_STATUS full = EFI_SUCCESS;
    EFI_STATUS st = fat_write_status(File);

    if (st != EFI_SUCCESS || *BufferSize == 0) {
        return st;
    }
    /* The size of a file has 32 bits. */
    if (File->position >= 0xffffffffU) {
        *BufferSize = 0;
        return EFI_VOLUME_FULL;
    }
    if (*BufferSize > 0xffffffffU - position) {
        size = 0xffffffffU - position;
        full = EFI_VOLUME_FULL;
    }
    if (position > entry->size) {
        st = fat_node_resize(node, position);
    }
    if (st == EFI_SUCCESS) {
        st = fat_node_grow(node, fat_clusters_for(node->volume,
                                                  position + size));
    }
    if (st == EFI_VOLUME_FULL) {
        /* A partial write is for "file space full" (EFI 1.10 11.4). */
        UINT64 room = (UINT64)node->clusters * cluster_size;

        if (position > entry->size || room <= position) {
            size = 0;
        } else if (size > room - position) {
            size = (UINT32)(room - position);
        }
        full = st;
        st = EFI_SUCCESS;
    }
    if (st == EFI_SUCCESS) {
        st = fat_node_transfer(node, 1, position, Buffer, &size);
    } else {
        size = 0;
    }
    if (size != 0) {
        File->position += size;
        entry->size = position + size > entry->size ? position + size :
                                                      entry->size;
        (void)fat_stamp_modified(entry);
        node->modified = 1;
    }
    (void)fat_node_cut(node, fat_clusters_for(node->volume, entry->size));
    if (st == EFI_SUCCESS) {
        st = fat_store_entry(node->volume, &node->file);
    } else {
        (void)fat_store_entry(node->volume, &node->file);
    }
    st = fat_sync(node->volume, st);
    *BufferSize = size;
    return st != EFI_SUCCESS ? st : full;
}

/* True if Directory is Below or a directory above it. */
static EFI_STATUS fat_is_above(FW_FAT_VOLUME *Volume, UINT32 Directory,
                               UINT32 Below, BOOLEAN *Above)
{
    UINTN depth;

    *Above = 0;
    for (depth = 0; depth < FAT_DIRECTORY_SLOTS; depth++) {
        EFI_STATUS st;

        if (Below == Directory) {
            *Above = 1;
            return EFI_SUCCESS;
        }
        if (Below == Volume->root_cluster) {
            return EFI_SUCCESS;
        }
        st = fat_parent(Volume, Below, &Below);
        if (st != EFI_SUCCESS) {
            return st;
        }
    }
    return EFI_VOLUME_CORRUPTED;
}

/* Gives a file the name Path, which can be in another directory. */
static EFI_STATUS fat_rename(FW_FAT_NODE *Node, const CHAR16 *Path)
{
    static FW_FAT_FOUND target;
    FW_FAT_VOLUME *volume = Node->volume;
    BOOLEAN directory = fat_node_is_directory(Node);
    const CHAR16 *leaf;
    UINTN leaf_length;
    EFI_STATUS st = fat_walk(volume, Node->file.directory, Path, &target,
                             &leaf, &leaf_length);

    if (st == EFI_SUCCESS) {
        /* Another file has the name, or only its case is new. */
        if (target.is_root || target.directory != Node->file.directory ||
            target.slot != Node->file.slot) {
            return EFI_ACCESS_DENIED;
        }
        for (leaf = Path; *Path != 0; Path++) {
            leaf = fat_is_separator(*Path) ? Path + 1 : leaf;
        }
        leaf_length = (UINTN)(Path - leaf);
        fat_trim_name(&leaf, &leaf_length);
        if (!fat_name_valid(leaf, leaf_length)) {
            return EFI_INVALID_PARAMETER;
        }
    } else if (st != EFI_NOT_FOUND || leaf == NULL) {
        return st;
    }
    if (directory && target.directory != Node->file.directory) {
        BOOLEAN above;

        st = fat_is_above(volume, fat_node_cluster(Node), target.directory,
                          &above);
        if (st != EFI_SUCCESS || above) {
            return st != EFI_SUCCESS ? st : EFI_ACCESS_DENIED;
        }
    }
    fw_copy_mem(&target.entry, &Node->file.entry, sizeof(target.entry));
    st = fat_add_entry(volume, &target, leaf, leaf_length);
    if (st != EFI_SUCCESS) {
        return st;
    }
    st = fat_remove_entry(volume, &Node->file);
    if (st == EFI_SUCCESS && directory &&
        target.directory != Node->file.directory) {
        FAT_DIR_ENTRY *slot;

        st = fat_directory_slot(volume, &Node->chain, 1, &slot);
        if (st == EFI_SUCCESS && slot != NULL) {
            fat_set_entry_cluster(slot,
                                  target.directory == volume->root_cluster ?
                                  0 : target.directory);
            mFatDirectorySector.dirty = 1;
        }
    }
    target.is_root = 0;
    fw_copy_mem(&Node->file, &target, sizeof(target));
    return st;
}

/*
 * A time of EFI_FILE_INFO: 0 leaves the one of the entry as it is.  The
 * result is false for a time that FAT does not have.
 */
static BOOLEAN fat_new_time(const UINT8 *Buffer, FW_FAT_TIME *Stamp)
{
    EFI_TIME time;
    UINTN i;

    for (i = 0; i < sizeof(time) && Buffer[i] == 0; i++) {
    }
    if (i == sizeof(time)) {
        return 1;
    }
    fw_copy_mem(&time, Buffer, sizeof(time));
    return fat_time_from_efi(&time, Stamp);
}

/* The caller checked that Info->FileName ends with a null. */
EFI_STATUS fw_fat_set_file_info(FW_FILE *File, const FW_EFI_FILE_INFO *Info)
{
    FW_FAT_NODE *node = File->fat_node;
    FAT_DIR_ENTRY *entry = &node->file.entry;
    FW_FAT_TIME created = { entry->crt_date, entry->crt_time,
                            entry->crt_time_tenth / 100U };
    FW_FAT_TIME accessed = { entry->acc_date, 0, 0 };
    FW_FAT_TIME modified = { entry->mod_date, entry->mod_time, 0 };
    BOOLEAN directory = fat_node_is_directory(node);
    BOOLEAN new_times;
    BOOLEAN rename;
    BOOLEAN resize;
    UINTN i;
    EFI_STATUS st = fat_write_status(File);

    if (st != EFI_SUCCESS && st != EFI_ACCESS_DENIED) {
        return st;
    }
    if (node->file.is_root || (Info->Attribute & ~EFI_FILE_VALID_ATTR) != 0) {
        return EFI_INVALID_PARAMETER;
    }
    if (((Info->Attribute & EFI_FILE_DIRECTORY) != 0) != directory) {
        return EFI_ACCESS_DENIED;
    }
    if (!fat_new_time(Info->CreateTime, &created) ||
        !fat_new_time(Info->LastAccessTime, &accessed) ||
        !fat_new_time(Info->ModificationTime, &modified)) {
        return EFI_INVALID_PARAMETER;
    }
    new_times = created.date != entry->crt_date ||
                created.time != entry->crt_time ||
                created.odd_second != entry->crt_time_tenth / 100U ||
                accessed.date != entry->acc_date ||
                modified.date != entry->mod_date ||
                modified.time != entry->mod_time;
    resize = !directory && Info->FileSize != entry->size;
    for (i = 0; node->file.name[i] != 0 &&
                node->file.name[i] == Info->FileName[i]; i++) {
    }
    rename = node->file.name[i] != Info->FileName[i];
    /*
     * A file with the read-only attribute cannot be opened for writing, so
     * a read-only handle must be able to remove it, as on the rx2600.  Later
     * specifications (UEFI, EFI_FILE_PROTOCOL.SetInfo) say so.
     */
    if (!File->writable && (rename || resize || new_times)) {
        return EFI_ACCESS_DENIED;
    }
    if (resize && Info->FileSize > 0xffffffffU) {
        return EFI_VOLUME_FULL;
    }

    st = rename ? fat_rename(node, Info->FileName) : EFI_SUCCESS;
    if (st == EFI_SUCCESS && resize) {
        st = fat_node_resize(node, (UINT32)Info->FileSize);
    }
    if (st == EFI_SUCCESS) {
        entry->attr = (entry->attr & FAT_ATTR_RESERVED) |
                      (UINT8)Info->Attribute;
        if (rename || resize) {
            entry->attr |= FAT_ATTR_ARCHIVE;
        }
        if (new_times) {
            entry->crt_date = created.date;
            entry->crt_time = created.time;
            entry->crt_time_tenth = (UINT8)(created.odd_second * 100U);
            entry->acc_date = accessed.date;
            entry->mod_date = modified.date;
            entry->mod_time = modified.time;
        }
        st = fat_store_entry(node->volume, &node->file);
        node->modified = 1;
    }
    return fat_sync(node->volume, st);
}

EFI_STATUS fw_fat_volume_info(FW_FILE *File, FW_EFI_FILE_SYSTEM_INFO *Info)
{
    FW_FAT_VOLUME *volume = File->fat_node->volume;
    EFI_STATUS st = fat_node_status(File->fat_node);

    if (st == EFI_SUCCESS) {
        st = fat_count_free(volume);
    }
    if (st == EFI_SUCCESS) {
        Info->ReadOnly = volume->block_io->Media->ReadOnly;
        Info->VolumeSize = (UINT64)volume->cluster_count *
                           volume->cluster_size;
        Info->FreeSpace = (UINT64)volume->free_clusters *
                          volume->cluster_size;
        Info->BlockSize = volume->cluster_size;
    }
    return st;
}

/* Label has room for 11 characters and the null. */
EFI_STATUS fw_fat_get_label(FW_FILE *File, CHAR16 *Label)
{
    FW_FAT_CHAIN chain;
    FAT_DIR_ENTRY *slot;
    UINTN end = 0;
    UINTN i;
    EFI_STATUS st = fat_node_status(File->fat_node);

    if (st == EFI_SUCCESS) {
        st = fat_label_slot(File->fat_node->volume, &chain, &slot);
    }
    if (st == EFI_SUCCESS && slot != NULL) {
        for (end = 11; end != 0 && slot->name[end - 1U] == ' '; end--) {
        }
        for (i = 0; i < end; i++) {
            Label[i] = slot->name[i];
        }
    }
    Label[end] = 0;
    return st;
}

/*
 * The boot sector also has the label of the volume, if its extended boot
 * signature is there, and a FAT32 volume can have a copy of this sector.
 */
static EFI_STATUS fat_set_boot_label(FW_FAT_VOLUME *Volume, const UINT8 *Name)
{
    UINT32 signature = Volume->fat_type == 32U ? 66U : 38U;
    UINT32 lba = 0;
    UINTN i;

    for (i = 0; i < 2U; i++) {
        UINT8 sec[FAT_SECTOR_SIZE];
        EFI_STATUS st = fat_transfer(Volume, 0, lba, 1, sec);

        if (st == EFI_SUCCESS && sec[signature] == 0x29U &&
            fw_le16(sec + 510) == 0xaa55U) {
            fw_copy_mem(sec + signature + 5U, Name, 11U);
            st = fat_transfer(Volume, 1, lba, 1, sec);
        }
        if (st != EFI_SUCCESS || i != 0 || Volume->fat_type != 32U ||
            fw_le16(sec + 50) == 0 || fw_le16(sec + 50) >= fw_le16(sec + 14)) {
            return st;
        }
        lba = fw_le16(sec + 50) * (fw_le16(sec + 11) / FAT_SECTOR_SIZE);
    }
    return EFI_SUCCESS;
}

/* An empty label removes the entry. */
EFI_STATUS fw_fat_set_label(FW_FILE *File, const CHAR16 *Label)
{
    FW_FAT_VOLUME *volume = File->fat_node->volume;
    FW_FAT_CHAIN chain;
    FAT_DIR_ENTRY *slot;
    UINT8 name[] = "NO NAME    ";
    UINT32 index;
    EFI_STATUS st = fat_write_status(File);

    while (*Label == ' ') {
        Label++;
    }
    if (st == EFI_SUCCESS) {
        st = fat_label_slot(volume, &chain, &slot);
    }
    if (st != EFI_SUCCESS || (slot == NULL && Label[0] == 0)) {
        return st;
    }
    if (slot == NULL) {
        st = fat_reserve_slots(volume, &chain, 1, &index);
        if (st == EFI_SUCCESS) {
            st = fat_directory_slot(volume, &chain, index, &slot);
        }
        if (st != EFI_SUCCESS) {
            return fat_sync(volume, st);
        }
        fw_set_mem(slot, sizeof(*slot), 0);
    }
    if (Label[0] == 0) {
        slot->name[0] = FAT_SLOT_FREE;
    } else {
        BOOLEAN exact;
        UINTN i;

        fw_set_mem(slot->name, sizeof(slot->name), ' ');
        for (i = 0; i < sizeof(slot->name) && Label[i] != 0; i++) {
            slot->name[i] = Label[i] == ' ' ? ' ' :
                fat_name_valid(&Label[i], 1) ?
                fat_short_name_character(Label[i], &exact) : '_';
        }
        fw_copy_mem(name, slot->name, sizeof(slot->name));
        (void)fat_stamp_modified(slot);
        slot->acc_date = 0;
        slot->attr = (slot->attr & FAT_ATTR_RESERVED) | FAT_ATTR_LABEL;
    }
    mFatDirectorySector.dirty = 1;
    File->fat_node->modified = 1;
    st = fat_sync(volume, EFI_SUCCESS);
    return st != EFI_SUCCESS ? st : fat_set_boot_label(volume, name);
}

/* Reads a whole file into pool memory, which the caller frees. */
EFI_STATUS fw_fat_load_file(FW_FAT_VOLUME *Volume, const CHAR16 *Path,
                            VOID **Buffer, UINT32 *Size)
{
    FW_FILE file;
    UINTN size;
    EFI_STATUS st;

    *Buffer = NULL;
    *Size = 0;
    fw_set_mem(&file, sizeof(file), 0);
    st = fw_fat_open_root(Volume, &file);
    if (st == EFI_SUCCESS) {
        FW_FILE root = file;

        st = fw_fat_open(&root, &file, Path, EFI_FILE_MODE_READ, 0);
        (void)fw_fat_close(&root);
    }
    if (st != EFI_SUCCESS) {
        return st;
    }
    size = fw_fat_file_size(&file);
    st = file.is_dir ? EFI_NOT_FOUND : EFI_SUCCESS;
    if (st == EFI_SUCCESS && size != 0) {
        st = bs_allocate_pool(EfiBootServicesData, size, Buffer);
    }
    if (st == EFI_SUCCESS && size != 0) {
        st = fw_fat_read(&file, &size, *Buffer);
        *Size = (UINT32)size;
        if (st != EFI_SUCCESS) {
            (void)bs_free_pool(*Buffer);
            *Buffer = NULL;
        }
    }
    (void)fw_fat_close(&file);
    return st;
}

/* --- Selftest ------------------------------------------------------------ */

typedef struct {
    EFI_BLOCK_IO_PROTOCOL protocol;
    EFI_BLOCK_IO_MEDIA media;
    UINT8 table[2][FAT_SECTOR_SIZE];
    UINT32 read_count;
} FW_FAT_CACHE_TEST;

static EFI_STATUS fat_cache_test_read(EFI_BLOCK_IO_PROTOCOL *This,
                                      UINT32 MediaId, UINT64 Lba,
                                      UINTN BufferSize, VOID *Buffer)
{
    FW_FAT_CACHE_TEST *test = (FW_FAT_CACHE_TEST *)This;

    if (MediaId != test->media.MediaId) {
        return EFI_MEDIA_CHANGED;
    }
    if (Lba < 1U || Lba > 2U || BufferSize != FAT_SECTOR_SIZE) {
        return EFI_INVALID_PARAMETER;
    }
    fw_copy_mem(Buffer, test->table[Lba - 1U], FAT_SECTOR_SIZE);
    test->read_count++;
    return EFI_SUCCESS;
}

/* A chain walk goes on from its last place and reads a table sector once. */
BOOLEAN fat_cursor_cache_selftest(VOID)
{
    FW_FAT_CACHE_TEST test;
    FW_FAT_VOLUME volume;
    FW_FAT_CHAIN chain;
    BOOLEAN ok;

    fw_set_mem(&test, sizeof(test), 0);
    fw_set_mem(&volume, sizeof(volume), 0);
    test.media.MediaId = 7U;
    test.media.MediaPresent = 1;
    test.media.BlockSize = FAT_SECTOR_SIZE;
    test.media.LastBlock = 1023U;
    test.protocol.Media = &test.media;
    test.protocol.ReadBlocks = fat_cache_test_read;
    volume.media_id = 7U;
    volume.fat_type = 12U;
    volume.table_start = 1U;
    volume.total_sectors = 1024U;
    volume.cluster_count = 400U;
    volume.block_io = &test.protocol;

    /* 2 -> 341, whose 12 bits are in both sectors, -> 3 -> end */
    test.table[0][3] = 0x55U;
    test.table[0][4] = 0xf1U;
    test.table[0][5] = 0xffU;
    test.table[0][511] = 0x30U;
    fat_chain_start(&volume, &chain, 2U);
    ok = fat_chain_seek(&volume, &chain, 1U) == EFI_SUCCESS &&
         chain.cluster == 341U && test.read_count == 1U &&
         fat_chain_seek(&volume, &chain, 2U) == EFI_SUCCESS &&
         chain.cluster == 3U && test.read_count == 2U &&
         fat_chain_seek(&volume, &chain, 3U) == EFI_SUCCESS &&
         chain.cluster == 0 && test.read_count == 3U &&
         fat_chain_seek(&volume, &chain, 1U) == EFI_SUCCESS &&
         chain.cluster == 341U && test.read_count == 3U;
    test.media.MediaId++;
    fat_sector_forget(&volume);
    ok = ok && fat_chain_seek(&volume, &chain, 0) == EFI_SUCCESS &&
         fat_chain_seek(&volume, &chain, 1U) == EFI_MEDIA_CHANGED;
    fat_sector_forget(&volume);
    return ok;
}
