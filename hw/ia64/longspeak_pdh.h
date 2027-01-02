/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Longs Peak (HP zx1 board) PDH devices below the flash.
 */

#ifndef HW_IA64_LONGSPEAK_PDH_H
#define HW_IA64_LONGSPEAK_PDH_H

#include "hw/ia64/ia64_vpc_abi.h"
#include "hw/core/sysbus.h"
#include "hw/ipmi/ipmi.h"
#include "system/block-backend.h"
#include "qemu/timer.h"
#include "system/memory.h"
#include "qom/object.h"

#define TYPE_LONGSPEAK_PDH "longspeak-pdh"
#define TYPE_LONGSPEAK_BMC "longspeak-bmc"
#define TYPE_LONGSPEAK_BMC_PORT "longspeak-bmc-port"
#define TYPE_LONGSPEAK_RTC "longspeak-rtc"
OBJECT_DECLARE_SIMPLE_TYPE(LongspeakPDHState, LONGSPEAK_PDH)

#define LONGSPEAK_BMC_TOKEN_BYTES 1024
#define LONGSPEAK_BMC_SEL_RECORDS 1023
#define LONGSPEAK_BMC_SEL_RECORD  16
#define LONGSPEAK_BMC_FPL_RECORDS 400

/*
 * The nvram= file: the battery-backed part, then the BMC's tokens and its
 * logs, which the board keeps in the BMC's own memory.
 */
#define LONGSPEAK_PDH_STORE_BMC   0x1000
#define LONGSPEAK_PDH_STORE_LOGS  0x6000
#define LONGSPEAK_PDH_STORE_SIZE \
    (IA64_PDH_BBSRAM_SIZE + LONGSPEAK_PDH_STORE_BMC + LONGSPEAK_PDH_STORE_LOGS)

/* The register blocks, in sysbus MMIO order after the two SRAMs. */
typedef enum LongspeakPDHBlockId {
    LONGSPEAK_PDH_DEV5B,
    LONGSPEAK_PDH_PRESENCE_BLOCK,
    LONGSPEAK_PDH_UART_BLOCK,
    LONGSPEAK_PDH_DILLON_BLOCK,
    LONGSPEAK_PDH_BLOCKS,
} LongspeakPDHBlockId;

typedef struct LongspeakPDHBlock {
    MemoryRegion container;        /* holds mr, and any device in the block */
    MemoryRegion mr;
    LongspeakPDHState *pdh;
    LongspeakPDHBlockId id;
    hwaddr base;
    /* Offsets already reported as unimplemented, one bit per offset. */
    unsigned long *unimp_read;
    unsigned long *unimp_write;
} LongspeakPDHBlock;

struct LongspeakPDHState {
    SysBusDevice parent_obj;

    MemoryRegion bbsram;           /* the battery-backed part, FF40_0000 */
    MemoryRegion sram;             /* volatile, above the part            */

    /* nvram=: the file that stands in for the battery (see the .c file). */
    BlockBackend *store;
    uint8_t *store_shadow;         /* what the file holds already, whole  */
    QEMUTimer *store_timer;
    VMChangeStateEntry *store_vmstate;
    LongspeakPDHBlock block[LONGSPEAK_PDH_BLOCKS];

    uint32_t sockets;              /* processors present, from -smp */

    uint8_t post;                  /* FF5C_0018 */
    uint8_t semaphore;             /* bit 0 held, bits 7:1 holder id */
    uint64_t reg[IA64_PDH_DILLON_REGS];        /* FF5F_0000 - FF5F_0090 */
    uint64_t control;              /* FF5F_1000 */
    bool reset_requested;          /* the control register asked for it */
    uint64_t scratch1;             /* FF5F_1038 */
    uint64_t misc;                 /* FF5F_31C0 */

    /* The two PDH UARTs, FF5E_0000 and FF5E_2000. */
    DeviceState *uart[IA64_PDH_UARTS];
    DeviceState *bt;               /* IPMI BT, FF5B_00E4 */
    DeviceState *kcs[3];           /* IPMI KCS1, 2, 3: FF5B_0CA2, 0000, 0062 */
    /* The one BMC, and what stands for it on each interface above. */
    IPMIBmc *bmc;
    IPMIBmc *bmc_port[1 + 3];
    IPMIInterface *bmc_requester;  /* sent the command in progress */
    /* The BMC's tokens (longspeak_bmc.c). */
    uint8_t bmc_tokens[LONGSPEAK_BMC_TOKEN_BYTES];
    /* The BMC's event log. */
    uint8_t bmc_sel[LONGSPEAK_BMC_SEL_RECORDS][LONGSPEAK_BMC_SEL_RECORD];
    uint16_t bmc_sel_count;
    uint16_t bmc_sel_reservation;
    bool bmc_sel_overflow;
    uint32_t bmc_sel_last_add;
    uint32_t bmc_sel_last_erase;
    int64_t bmc_sel_time_offset;   /* the log's clock less the machine's */
    /* The BMC's forward progress log: a ring of the last records. */
    uint8_t bmc_fpl[LONGSPEAK_BMC_FPL_RECORDS][LONGSPEAK_BMC_SEL_RECORD];
    uint32_t bmc_fpl_last;         /* number of the last record, 0 = none */
    uint32_t bmc_fpl_start;        /* the log's clock at the last clear */
    uint8_t bmc_session_level;     /* what OPEN_SESSION granted */
    /* The BMC's lock on the system ROM, and its output to the part. */
    bool bmc_rom_unlocked;
    qemu_irq rom_unlock;
    DeviceState *rtc;              /* the clock, FF5B_8000 */
};

/* Output: high while the BMC lets the system ROM be programmed. */
#define LONGSPEAK_PDH_GPIO_ROM_UNLOCK "rom-unlock"

/* Re-sync the store's file copy after the machine seeded its own record. */
void longspeak_pdh_store_seeded(DeviceState *dev);

/* The BMC's tokens in and out of their area of the nvram= file. */
void longspeak_bmc_tokens_save(const uint8_t *tokens, uint8_t *area);
void longspeak_bmc_tokens_load(uint8_t *tokens, const uint8_t *area);
/* The BMC's two logs in and out of theirs. */
void longspeak_bmc_logs_save(const LongspeakPDHState *pdh, uint8_t *area);
void longspeak_bmc_logs_load(LongspeakPDHState *pdh, const uint8_t *area);
/* The values the BMC has before the firmware writes any: the system UUID. */
void longspeak_bmc_tokens_reset(uint8_t *tokens);
void longspeak_bmc_tokens_init(uint8_t *tokens);

/* sysbus MMIO indexes */
#define LONGSPEAK_PDH_MMIO_BBSRAM  0
#define LONGSPEAK_PDH_MMIO_SRAM    1
#define LONGSPEAK_PDH_MMIO_BLOCK0  2

#endif /* HW_IA64_LONGSPEAK_PDH_H */
