/*
 * QEMU ATAPI Emulation
 *
 * Copyright (c) 2003 Fabrice Bellard
 * Copyright (c) 2006 Openedhand Ltd.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "qemu/osdep.h"
#include "qemu/cutils.h"
#include "hw/scsi/scsi.h"
#include "system/block-backend.h"
#include "scsi/constants.h"
#include "ide-internal.h"
#include "trace.h"

#define ATAPI_SECTOR_BITS (2 + BDRV_SECTOR_BITS)
#define ATAPI_SECTOR_SIZE (1 << ATAPI_SECTOR_BITS)

static void ide_atapi_cmd_read_dma_cb(void *opaque, int ret);

static void padstr8(uint8_t *buf, int buf_size, const char *src)
{
    int i;
    for(i = 0; i < buf_size; i++) {
        if (*src)
            buf[i] = *src++;
        else
            buf[i] = ' ';
    }
}

static inline int media_present(IDEState *s)
{
    return !s->tray_open && s->nb_sectors > 0;
}

/* XXX: DVDs that could fit on a CD will be reported as a CD */
static inline int media_is_dvd(IDEState *s)
{
    return (media_present(s) && s->nb_sectors > CD_MAX_SECTORS);
}

static inline int media_is_cd(IDEState *s)
{
    return (media_present(s) && s->nb_sectors <= CD_MAX_SECTORS);
}

/* READ CD for more than the user data */
static inline bool cd_read_raw(IDEState *s)
{
    return s->cd_sector_size != ATAPI_SECTOR_SIZE;
}

/*
 * The user data of the sector is at io_buffer + 16.  Leave the part that
 * READ CD selects at the start of io_buffer.  The error flags follow it, all
 * zero.
 */
static void cd_select_raw_data(IDEState *s, int lba)
{
    cdrom_make_raw_sector(s->io_buffer, lba);
    memmove(s->io_buffer, s->io_buffer + s->cd_raw_offset, s->cd_raw_size);
    memset(s->io_buffer + s->cd_raw_size, 0,
           s->cd_sector_size - s->cd_raw_size);
}

static int
cd_read_sector_sync(IDEState *s)
{
    int ret;
    block_acct_start(blk_get_stats(s->blk), &s->acct,
                     ATAPI_SECTOR_SIZE, BLOCK_ACCT_READ);

    trace_cd_read_sector_sync(s->lba);

    ret = blk_pread(s->blk, (int64_t)s->lba << ATAPI_SECTOR_BITS,
                    ATAPI_SECTOR_SIZE,
                    s->io_buffer + (cd_read_raw(s) ? 16 : 0), 0);
    if (ret >= 0 && cd_read_raw(s)) {
        cd_select_raw_data(s, s->lba);
    }

    if (ret < 0) {
        block_acct_failed(blk_get_stats(s->blk), &s->acct);
    } else {
        block_acct_done(blk_get_stats(s->blk), &s->acct);
        s->lba++;
        s->io_buffer_index = 0;
    }

    return ret;
}

static void cd_read_sector_cb(void *opaque, int ret)
{
    IDEState *s = opaque;

    trace_cd_read_sector_cb(s->lba, ret);

    if (ret < 0) {
        block_acct_failed(blk_get_stats(s->blk), &s->acct);
        ide_atapi_io_error(s, ret);
        return;
    }

    block_acct_done(blk_get_stats(s->blk), &s->acct);

    if (cd_read_raw(s)) {
        cd_select_raw_data(s, s->lba);
    }

    s->lba++;
    s->io_buffer_index = 0;
    s->status &= ~BUSY_STAT;

    ide_atapi_cmd_reply_end(s);
}

static int cd_read_sector(IDEState *s)
{
    qemu_iovec_init_buf(&s->qiov, s->io_buffer + (cd_read_raw(s) ? 16 : 0),
                        ATAPI_SECTOR_SIZE);

    trace_cd_read_sector(s->lba);

    block_acct_start(blk_get_stats(s->blk), &s->acct,
                     ATAPI_SECTOR_SIZE, BLOCK_ACCT_READ);

    ide_buffered_readv(s, (int64_t)s->lba << 2, &s->qiov, 4,
                       cd_read_sector_cb, s);

    s->status |= BUSY_STAT;
    return 0;
}

void ide_atapi_cmd_ok(IDEState *s)
{
    s->error = 0;
    s->status = READY_STAT | SEEK_STAT;
    s->nsector = (s->nsector & ~7) | ATAPI_INT_REASON_IO | ATAPI_INT_REASON_CD;
    ide_transfer_stop(s);
    ide_bus_set_irq(s->bus);
}

void ide_atapi_cmd_error(IDEState *s, int sense_key, int asc)
{
    trace_ide_atapi_cmd_error(s, sense_key, asc);
    s->error = sense_key << 4;
    s->status = READY_STAT | ERR_STAT;
    s->nsector = (s->nsector & ~7) | ATAPI_INT_REASON_IO | ATAPI_INT_REASON_CD;
    s->sense_key = sense_key;
    s->asc = asc;
    ide_transfer_stop(s);
    ide_bus_set_irq(s->bus);
}

void ide_atapi_io_error(IDEState *s, int ret)
{
    /* XXX: handle more errors */
    if (ret == -ENOMEDIUM) {
        ide_atapi_cmd_error(s, NOT_READY,
                            ASC_MEDIUM_NOT_PRESENT);
    } else {
        ide_atapi_cmd_error(s, MEDIUM_ERROR, ASC_UNRECOVERED_READ_ERROR);
    }
}

static uint16_t atapi_byte_count_limit(IDEState *s)
{
    uint16_t bcl;

    bcl = s->lcyl | (s->hcyl << 8);
    if (bcl == 0xffff) {
        return 0xfffe;
    }
    return bcl;
}

/* The whole ATAPI transfer logic is handled in this function */
void ide_atapi_cmd_reply_end(IDEState *s)
{
    int byte_count_limit, size, ret;
    while (s->packet_transfer_size > 0) {
        trace_ide_atapi_cmd_reply_end(s, s->packet_transfer_size,
                                      s->elementary_transfer_size,
                                      s->io_buffer_index);

        /* see if a new sector must be read */
        if (s->lba != -1 && s->io_buffer_index >= s->cd_sector_size) {
            if (!s->elementary_transfer_size) {
                ret = cd_read_sector(s);
                if (ret < 0) {
                    ide_atapi_io_error(s, ret);
                }
                return;
            } else {
                /* rebuffering within an elementary transfer is
                 * only possible with a sync request because we
                 * end up with a race condition otherwise */
                ret = cd_read_sector_sync(s);
                if (ret < 0) {
                    ide_atapi_io_error(s, ret);
                    return;
                }
            }
        }
        if (s->elementary_transfer_size > 0) {
            /* there are some data left to transmit in this elementary
               transfer */
            size = s->cd_sector_size - s->io_buffer_index;
            if (size > s->elementary_transfer_size)
                size = s->elementary_transfer_size;
        } else {
            /* a new transfer is needed */
            s->nsector = (s->nsector & ~7) | ATAPI_INT_REASON_IO;
            ide_bus_set_irq(s->bus);
            byte_count_limit = atapi_byte_count_limit(s);
            trace_ide_atapi_cmd_reply_end_bcl(s, byte_count_limit);
            size = s->packet_transfer_size;
            if (size > byte_count_limit) {
                /* byte count limit must be even if this case */
                if (byte_count_limit & 1)
                    byte_count_limit--;
                size = byte_count_limit;
            }
            s->lcyl = size & 0xff;
            s->hcyl = size >> 8;
            s->elementary_transfer_size = size;
            /* we cannot transmit more than one sector at a time */
            if (s->lba != -1) {
                if (size > (s->cd_sector_size - s->io_buffer_index))
                    size = (s->cd_sector_size - s->io_buffer_index);
            }
            trace_ide_atapi_cmd_reply_end_new(s, s->status);
        }
        s->packet_transfer_size -= size;
        s->elementary_transfer_size -= size;
        s->io_buffer_index += size;
        assert(size <= s->io_buffer_total_len);
        assert(s->io_buffer_index <= s->io_buffer_total_len);

        /* Some adapters process PIO data right away.  In that case, we need
         * to avoid mutual recursion between ide_transfer_start
         * and ide_atapi_cmd_reply_end.
         */
        if (!ide_transfer_start_norecurse(s,
                                          s->io_buffer + s->io_buffer_index - size,
                                          size, ide_atapi_cmd_reply_end)) {
            return;
        }
    }

    /* end of transfer */
    trace_ide_atapi_cmd_reply_end_eot(s, s->status);
    ide_atapi_cmd_ok(s);
    ide_bus_set_irq(s->bus);
}

/* send a reply of 'size' bytes in s->io_buffer to an ATAPI command */
static void ide_atapi_cmd_reply(IDEState *s, int size, int max_size)
{
    if (size > max_size)
        size = max_size;
    s->lba = -1; /* no sector read */
    s->packet_transfer_size = size;
    s->io_buffer_size = size;    /* dma: send the reply data as one chunk */
    s->elementary_transfer_size = 0;

    if (s->atapi_dma) {
        block_acct_start(blk_get_stats(s->blk), &s->acct, size,
                         BLOCK_ACCT_READ);
        s->status = READY_STAT | SEEK_STAT | DRQ_STAT;
        ide_start_dma(s, ide_atapi_cmd_read_dma_cb);
    } else {
        s->status = READY_STAT | SEEK_STAT;
        s->io_buffer_index = 0;
        ide_atapi_cmd_reply_end(s);
    }
}

/* start a CD-ROM read command */
static void ide_atapi_cmd_read_pio(IDEState *s, int lba, int nb_sectors,
                                   int sector_size)
{
    assert(0 <= lba && lba < (s->nb_sectors >> 2));

    s->lba = lba;
    s->packet_transfer_size = nb_sectors * sector_size;
    s->elementary_transfer_size = 0;
    s->io_buffer_index = sector_size;
    s->cd_sector_size = sector_size;

    ide_atapi_cmd_reply_end(s);
}

static void ide_atapi_cmd_check_status(IDEState *s)
{
    trace_ide_atapi_cmd_check_status(s);
    ide_atapi_cmd_error(s, s->sense_key, s->asc);
}
/* ATAPI DMA support */

static void ide_atapi_cmd_read_dma_cb(void *opaque, int ret)
{
    IDEState *s = opaque;
    int data_offset, n;
    bool raise_irq = false;

    if (ret < 0) {
        if (ide_handle_rw_error(s, -ret, ide_dma_cmd_to_retry(s->dma_cmd))) {
            if (s->bus->error_status) {
                s->bus->dma->aiocb = NULL;
                return;
            }
            goto eot;
        }
    }

    if (s->io_buffer_size > 0) {
        /*
         * For a cdrom read sector command (s->lba != -1),
         * adjust the lba for the next s->io_buffer_size chunk
         * and dma the current chunk.
         * For a command != read (s->lba == -1), just transfer
         * the reply data.
         */
        if (s->lba != -1) {
            if (cd_read_raw(s)) {
                n = 1;
                cd_select_raw_data(s, s->lba);
            } else {
                n = s->io_buffer_size >> 11;
            }
            s->lba += n;
        }
        s->packet_transfer_size -= s->io_buffer_size;
        if (s->bus->dma->ops->rw_buf(s->bus->dma, 1) == 0)
            goto eot;
    }

    if (s->packet_transfer_size <= 0) {
        s->status = READY_STAT | SEEK_STAT;
        s->nsector = (s->nsector & ~7) | ATAPI_INT_REASON_IO | ATAPI_INT_REASON_CD;
        /*
         * Raise the completion interrupt only after ide_set_inactive() has
         * cleared the bus-master Active bit (below), so a guest that samples
         * the BMIDE status from the interrupt sees the transfer already
         * finished -- (dma_stat & 7) == BM_STATUS_INT, which Linux'
         * ide_dma_end() requires.  Raising here, with Active still set, let a
         * guest observe dma_stat = INT|Active, mis-read the DMA as an error
         * and retry, storming the shared IDE interrupt line.
         */
        raise_irq = true;
        goto eot;
    }

    s->io_buffer_index = 0;
    if (cd_read_raw(s)) {
        n = 1;
        s->io_buffer_size = s->cd_sector_size;
        data_offset = 16;
    } else {
        n = s->packet_transfer_size >> 11;
        if (n > (IDE_DMA_BUF_SECTORS / 4))
            n = (IDE_DMA_BUF_SECTORS / 4);
        s->io_buffer_size = n * 2048;
        data_offset = 0;
    }
    trace_ide_atapi_cmd_read_dma_cb_aio(s, s->lba, n);
    qemu_iovec_init_buf(&s->bus->dma->qiov, s->io_buffer + data_offset,
                        n * ATAPI_SECTOR_SIZE);

    s->bus->dma->aiocb = ide_buffered_readv(s, (int64_t)s->lba << 2,
                                            &s->bus->dma->qiov, n * 4,
                                            ide_atapi_cmd_read_dma_cb, s);
    return;

eot:
    if (ret < 0) {
        block_acct_failed(blk_get_stats(s->blk), &s->acct);
    } else {
        block_acct_done(blk_get_stats(s->blk), &s->acct);
    }
    ide_set_inactive(s, false);
    if (raise_irq) {
        ide_bus_set_irq(s->bus);
    }
}

/* start a CD-ROM read command with DMA */
/* XXX: test if DMA is available */
static void ide_atapi_cmd_read_dma(IDEState *s, int lba, int nb_sectors,
                                   int sector_size)
{
    assert(0 <= lba && lba < (s->nb_sectors >> 2));

    s->lba = lba;
    s->packet_transfer_size = nb_sectors * sector_size;
    s->io_buffer_size = 0;
    s->cd_sector_size = sector_size;

    block_acct_start(blk_get_stats(s->blk), &s->acct, s->packet_transfer_size,
                     BLOCK_ACCT_READ);

    /* XXX: check if BUSY_STAT should be set */
    s->status = READY_STAT | SEEK_STAT | DRQ_STAT | BUSY_STAT;
    ide_start_dma(s, ide_atapi_cmd_read_dma_cb);
}

static void ide_atapi_cmd_read(IDEState *s, int lba, int nb_sectors,
                               int sector_size)
{
    trace_ide_atapi_cmd_read(s, s->atapi_dma ? "dma" : "pio",
                             lba, nb_sectors);
    s->cd_position = lba + nb_sectors - 1;
    if (s->atapi_dma) {
        ide_atapi_cmd_read_dma(s, lba, nb_sectors, sector_size);
    } else {
        ide_atapi_cmd_read_pio(s, lba, nb_sectors, sector_size);
    }
}

void ide_atapi_dma_restart(IDEState *s)
{
    /*
     * At this point we can just re-evaluate the packet command and start over.
     * The presence of ->dma_cb callback in the pre_save ensures that the packet
     * command has been completely sent and we can safely restart command.
     */
    s->unit = s->bus->retry_unit;
    s->bus->dma->ops->restart_dma(s->bus->dma);
    ide_atapi_cmd(s);
}

static int ide_dvd_read_structure(IDEState *s, int format, int layer,
                                  uint8_t *buf)
{
    switch (format) {
        case 0x0: /* Physical format information */
            {
                uint64_t total_sectors;

                if (layer != 0)
                    return -ASC_INV_FIELD_IN_CMD_PACKET;

                total_sectors = s->nb_sectors >> 2;
                if (total_sectors == 0) {
                    return -ASC_MEDIUM_NOT_PRESENT;
                }

                buf[4] = 1;   /* DVD-ROM, part version 1 */
                buf[5] = 0xf; /* 120mm disc, minimum rate unspecified */
                buf[6] = 1;   /* one layer, read-only (per MMC-2 spec) */
                buf[7] = 0;   /* default densities */

                /*
                 * Physical sector numbers: the data area of a DVD-ROM starts
                 * at 30000h (MMC-3 Table 178).
                 */
                stl_be_p(buf + 8, 0x30000); /* start sector */
                stl_be_p(buf + 12, 0x30000 + total_sectors - 1); /* end sector */
                stl_be_p(buf + 16, 0x30000 + total_sectors - 1); /* l0 end */

                /* Size of buffer, not including 2 byte size field */
                stw_be_p(buf, 2048 + 2);

                /* 2k data + 4 byte header */
                return (2048 + 4);
            }

        case 0x01: /* DVD copyright information */
            buf[4] = 0; /* no copyright data */
            buf[5] = 0; /* no region restrictions */

            /* Size of buffer, not including 2 byte size field */
            stw_be_p(buf, 4 + 2);

            /* 4 byte header + 4 byte data */
            return (4 + 4);

        case 0x03: /* BCA information - invalid field for no BCA info */
            return -ASC_INV_FIELD_IN_CMD_PACKET;

        case 0x04: /* DVD disc manufacturing information */
            /* Size of buffer, not including 2 byte size field */
            stw_be_p(buf, 2048 + 2);

            /* 2k data + 4 byte header */
            return (2048 + 4);

        case 0xff:
            /*
             * This lists all the command capabilities above.  Add new ones
             * in order and update the length and buffer return values.
             */

            buf[4] = 0x00; /* Physical format */
            buf[5] = 0x40; /* Not writable, is readable */
            stw_be_p(buf + 6, 2048 + 4);

            buf[8] = 0x01; /* Copyright info */
            buf[9] = 0x40; /* Not writable, is readable */
            stw_be_p(buf + 10, 4 + 4);

            buf[12] = 0x03; /* BCA info */
            buf[13] = 0x40; /* Not writable, is readable */
            stw_be_p(buf + 14, 188 + 4);

            buf[16] = 0x04; /* Manufacturing info */
            buf[17] = 0x40; /* Not writable, is readable */
            stw_be_p(buf + 18, 2048 + 4);

            /* Size of buffer, not including 2 byte size field */
            stw_be_p(buf, 16 + 2);

            /* data written + 4 byte header */
            return (16 + 4);

        default: /* TODO: formats beyond DVD-ROM requires */
            return -ASC_INV_FIELD_IN_CMD_PACKET;
    }
}

static unsigned int event_status_media(IDEState *s, uint8_t *buf,
                                       bool clear)
{
    uint8_t event_code, media_status;

    media_status = 0;
    if (s->tray_open) {
        media_status = MS_TRAY_OPEN;
    } else if (blk_is_inserted(s->blk)) {
        media_status = MS_MEDIA_PRESENT;
    }

    /* Event notification descriptor */
    event_code = MEC_NO_CHANGE;
    if (media_status != MS_TRAY_OPEN) {
        if (s->events.new_media) {
            event_code = MEC_NEW_MEDIA;
            s->events.new_media &= !clear;
        } else if (s->events.eject_request) {
            event_code = MEC_EJECT_REQUESTED;
            s->events.eject_request &= !clear;
        }
    }

    buf[4] = event_code;
    buf[5] = media_status;

    /* These fields are reserved, just clear them. */
    buf[6] = 0;
    buf[7] = 0;

    return 8; /* We wrote to 4 extra bytes from the header */
}

/*
 * Before transferring data or otherwise signalling acceptance of a command
 * marked CONDDATA, we must check the validity of the byte_count_limit.
 */
static bool validate_bcl(IDEState *s)
{
    /* TODO: Check IDENTIFY data word 125 for defacult BCL (currently 0) */
    if (s->atapi_dma || atapi_byte_count_limit(s)) {
        return true;
    }

    /* TODO: Move abort back into core.c and introduce proper error flow between
     *       ATAPI layer and IDE core layer */
    ide_abort_command(s);
    return false;
}

static void cmd_get_event_status_notification(IDEState *s,
                                              uint8_t *buf)
{
    const uint8_t *packet = buf;

    struct {
        uint8_t opcode;
        uint8_t polled;        /* lsb bit is polled; others are reserved */
        uint8_t reserved2[2];
        uint8_t class;
        uint8_t reserved3[2];
        uint16_t len;
        uint8_t control;
    } QEMU_PACKED *gesn_cdb;

    struct {
        uint16_t len;
        uint8_t notification_class;
        uint8_t supported_events;
    } QEMU_PACKED *gesn_event_header;
    unsigned int max_len, used_len;

    gesn_cdb = (void *)packet;
    gesn_event_header = (void *)buf;

    max_len = be16_to_cpu(gesn_cdb->len);

    /* It is fine by the MMC spec to not support async mode operations */
    if (!(gesn_cdb->polled & 0x01)) { /* asynchronous mode */
        /* Only polling is supported, asynchronous mode is not. */
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                            ASC_INV_FIELD_IN_CMD_PACKET);
        return;
    }

    /* polling mode operation */

    /*
     * These are the supported events.
     *
     * We currently only support requests of the 'media' type.
     * Notification class requests and supported event classes are bitmasks,
     * but they are build from the same values as the "notification class"
     * field.
     */
    gesn_event_header->supported_events = 1 << GESN_MEDIA;

    /*
     * We use |= below to set the class field; other bits in this byte
     * are reserved now but this is useful to do if we have to use the
     * reserved fields later.
     */
    gesn_event_header->notification_class = 0;

    /*
     * Responses to requests are to be based on request priority.  The
     * notification_class_request_type enum above specifies the
     * priority: upper elements are higher prio than lower ones.
     */
    if (gesn_cdb->class & (1 << GESN_MEDIA)) {
        gesn_event_header->notification_class |= GESN_MEDIA;
        /*
         * An allocation length of 4 or less returns the header only and
         * leaves the event pending (MMC-3 5.6).
         */
        used_len = event_status_media(s, buf,
                                      max_len > sizeof(*gesn_event_header));
    } else {
        gesn_event_header->notification_class = 0x80; /* No event available */
        used_len = sizeof(*gesn_event_header);
    }
    gesn_event_header->len = cpu_to_be16(used_len
                                         - sizeof(*gesn_event_header));
    ide_atapi_cmd_reply(s, used_len, max_len);
}

static void cmd_request_sense(IDEState *s, uint8_t *buf)
{
    int max_len = buf[4];

    memset(buf, 0, 18);
    buf[0] = 0x70 | (1 << 7);
    buf[2] = s->sense_key;
    buf[7] = 10;
    buf[12] = s->asc;
    if (s->asc == ASC_MEDIA_REMOVAL_PREVENTED) {
        buf[13] = 2; /* the only sense code here with an ASCQ */
    }

    /*
     * Sense data is kept only until a REQUEST SENSE retrieves it; with none
     * left the drive reports NO SENSE (SFF-8020i 10.8.20).  A condition that
     * persists, such as an empty tray, is reported again by the next command
     * that checks for it.  The EFI 1.10.14.61 IDE driver in the HP rx2600
     * firmware fetches sense data until it reads NO SENSE, with no limit.
     */
    s->sense_key = NO_SENSE;
    s->asc = 0;

    ide_atapi_cmd_reply(s, 18, max_len);
}

static void cmd_inquiry(IDEState *s, uint8_t *buf)
{
    uint8_t page_code = buf[2];
    int max_len = buf[4];

    unsigned idx = 0;
    unsigned size_idx;
    unsigned preamble_len;

    /* If the EVPD (Enable Vital Product Data) bit is set in byte 1,
     * we are being asked for a specific page of info indicated by byte 2. */
    if (buf[1] & 0x01) {
        preamble_len = 4;
        size_idx = 3;

        buf[idx++] = 0x05;      /* CD-ROM */
        buf[idx++] = page_code; /* Page Code */
        buf[idx++] = 0x00;      /* reserved */
        idx++;                  /* length (set later) */

        switch (page_code) {
        case 0x00:
            /* Supported Pages: List of supported VPD responses. */
            buf[idx++] = 0x00; /* 0x00: Supported Pages, and: */
            buf[idx++] = 0x83; /* 0x83: Device Identification. */
            break;

        case 0x83:
            /* Device Identification. Each entry is optional, but the entries
             * included here are modeled after libata's VPD responses.
             * If the response is given, at least one entry must be present. */

            /* Entry 1: Serial */
            buf[idx++] = 0x02; /* Ascii */
            buf[idx++] = 0x00; /* Vendor Specific */
            buf[idx++] = 0x00;
            buf[idx++] = 20;   /* Remaining length */
            padstr8(buf + idx, 20, s->drive_serial_str);
            idx += 20;

            /* Entry 2: Drive Model and Serial */
            buf[idx++] = 0x02; /* Ascii */
            buf[idx++] = 0x01; /* T10 Vendor */
            buf[idx++] = 0x00;
            buf[idx++] = 68;
            padstr8(buf + idx, 8, "ATA"); /* Generic T10 vendor */
            idx += 8;
            padstr8(buf + idx, 40, s->drive_model_str);
            idx += 40;
            padstr8(buf + idx, 20, s->drive_serial_str);
            idx += 20;

            /* Entry 3: WWN */
            if (s->wwn) {
                /* 4 byte header + 8 byte wwn */
                buf[idx++] = 0x01; /* Binary */
                buf[idx++] = 0x03; /* NAA */
                buf[idx++] = 0x00;
                buf[idx++] = 0x08;
                stq_be_p(&buf[idx], s->wwn);
                idx += 8;
            }
            break;

        default:
            /* SPC-3, revision 23 sec. 6.4 */
            ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                                ASC_INV_FIELD_IN_CMD_PACKET);
            return;
        }
    } else {
        preamble_len = 5;
        size_idx = 4;

        buf[0] = 0x05; /* CD-ROM */
        buf[1] = 0x80; /* removable */
        buf[2] = 0x00; /* ISO */
        buf[3] = 0x21; /* ATAPI-2 (XXX: put ATAPI-4 ?) */
        /* buf[size_idx] set below. */
        buf[5] = 0;    /* reserved */
        buf[6] = 0;    /* reserved */
        buf[7] = 0;    /* reserved */
        padstr8(buf + 8, 8, "QEMU");
        padstr8(buf + 16, 16, "QEMU DVD-ROM");
        padstr8(buf + 32, 4, s->version);
        idx = 36;
    }

    buf[size_idx] = idx - preamble_len;
    ide_atapi_cmd_reply(s, idx, max_len);
}

/* Add a feature descriptor (MMC-3 5.5.2) and return its data. */
static uint8_t *atapi_add_feature(uint8_t *buf, int *len, uint16_t feature,
                                  int version, bool persistent, bool current,
                                  int size)
{
    uint8_t *p = buf + *len;

    stw_be_p(p, feature);
    p[2] = version << 2 | persistent << 1 | current;
    p[3] = size;
    *len += 4 + size;
    return p + 4;
}

static void cmd_get_configuration(IDEState *s, uint8_t *buf)
{
    uint8_t cdb[ATAPI_PACKET_SIZE];
    int max_len = lduw_be_p(buf + 7);
    int len = 8;
    uint8_t *p;

    memcpy(cdb, buf, sizeof(cdb));
    memset(buf, 0, 128);
    /*
     * the number of sectors from the media tells us which profile
     * to use as current.  0 means there is no media
     */
    if (media_is_dvd(s)) {
        stw_be_p(buf + 6, MMC_PROFILE_DVD_ROM);
    } else if (media_is_cd(s)) {
        stw_be_p(buf + 6, MMC_PROFILE_CD_ROM);
    }

    /* The features of MMC-3 6.4.3 whose commands the drive has */
    p = atapi_add_feature(buf, &len, 0x0000, 0, true, true, 8); /* profiles */
    stw_be_p(p, MMC_PROFILE_DVD_ROM);
    p[2] = media_is_dvd(s);
    stw_be_p(p + 4, MMC_PROFILE_CD_ROM);
    p[6] = media_is_cd(s);
    p = atapi_add_feature(buf, &len, 0x0001, 0, true, true, 4); /* core */
    stl_be_p(p, 2); /* ATAPI */
    p = atapi_add_feature(buf, &len, 0x0003, 0, true, true, 4);
    p[0] = 0x29; /* removable medium: tray, eject, lock */
    /* random readable */
    p = atapi_add_feature(buf, &len, 0x0010, 0, false, media_present(s), 8);
    stl_be_p(p, ATAPI_SECTOR_SIZE);
    stw_be_p(p + 4, media_is_dvd(s) ? 16 : 1);
    p[6] = 1; /* the error recovery page is present */
    /* CD read and DVD read */
    atapi_add_feature(buf, &len, 0x001e, 1, false, media_is_cd(s), 4);
    atapi_add_feature(buf, &len, 0x001f, 0, false, media_is_dvd(s), 0);

    len = cdrom_select_features(cdb, buf, len);
    if (len < 0) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                            ASC_INV_FIELD_IN_CMD_PACKET);
        return;
    }
    ide_atapi_cmd_reply(s, len, max_len);
}

/* The mode parameters that MODE SELECT can change, in atapi_mode[] */
enum {
    ATAPI_MODE_RECOVERY,        /* page 01h */
    ATAPI_MODE_RETRIES,
    ATAPI_MODE_INACTIVITY,      /* page 0Dh */
    ATAPI_MODE_AUDIO,           /* page 0Eh, byte 2 */
    ATAPI_MODE_PORT0_CHANNEL,
    ATAPI_MODE_PORT0_VOLUME,
    ATAPI_MODE_PORT1_CHANNEL,
    ATAPI_MODE_PORT1_VOLUME,
};

static const uint8_t atapi_mode_defaults[ATAPI_MODE_VALUES] = {
    [ATAPI_MODE_RETRIES] = 5,
    [ATAPI_MODE_AUDIO] = 0x04,          /* Immed is always 1 */
    [ATAPI_MODE_PORT0_CHANNEL] = 1,
    [ATAPI_MODE_PORT0_VOLUME] = 0xff,
    [ATAPI_MODE_PORT1_CHANNEL] = 2,
    [ATAPI_MODE_PORT1_VOLUME] = 0xff,
};

static const uint8_t atapi_mode_changeable[ATAPI_MODE_VALUES] = {
    [ATAPI_MODE_RECOVERY] = 0x37,
    [ATAPI_MODE_RETRIES] = 0xff,
    [ATAPI_MODE_INACTIVITY] = 0x0f,
    [ATAPI_MODE_AUDIO] = 0x02,          /* SOTC */
    [ATAPI_MODE_PORT0_CHANNEL] = 0x0f,
    [ATAPI_MODE_PORT0_VOLUME] = 0xff,
    [ATAPI_MODE_PORT1_CHANNEL] = 0x0f,
    [ATAPI_MODE_PORT1_VOLUME] = 0xff,
};

/* Where the changeable parameters are in their mode page */
static const struct {
    uint8_t page;
    uint8_t offset;
} atapi_mode_fields[ATAPI_MODE_VALUES] = {
    [ATAPI_MODE_RECOVERY]       = { MODE_PAGE_R_W_ERROR, 2 },
    [ATAPI_MODE_RETRIES]        = { MODE_PAGE_R_W_ERROR, 3 },
    [ATAPI_MODE_INACTIVITY]     = { MODE_PAGE_CDROM, 3 },
    [ATAPI_MODE_AUDIO]          = { MODE_PAGE_AUDIO_CTL, 2 },
    [ATAPI_MODE_PORT0_CHANNEL]  = { MODE_PAGE_AUDIO_CTL, 8 },
    [ATAPI_MODE_PORT0_VOLUME]   = { MODE_PAGE_AUDIO_CTL, 9 },
    [ATAPI_MODE_PORT1_CHANNEL]  = { MODE_PAGE_AUDIO_CTL, 10 },
    [ATAPI_MODE_PORT1_VOLUME]   = { MODE_PAGE_AUDIO_CTL, 11 },
};

void ide_atapi_reset_mode_pages(IDEState *s)
{
    memcpy(s->atapi_mode, atapi_mode_defaults, sizeof(s->atapi_mode));
}

bool ide_atapi_mode_pages_changed(IDEState *s)
{
    return memcmp(s->atapi_mode, atapi_mode_defaults, sizeof(s->atapi_mode));
}

/*
 * Build a mode page (SFF-8020i 10.8.6) for a Page Control value.  Return its
 * length, or 0 for a page that the drive does not have.
 */
static int atapi_mode_page(IDEState *s, uint8_t code, int control, uint8_t *p)
{
    const uint8_t *values = control == 1 ? atapi_mode_changeable :
                            control == 2 ? atapi_mode_defaults :
                                           s->atapi_mode;
    int len, i;

    switch (code) {
    case MODE_PAGE_R_W_ERROR:
    case MODE_PAGE_CDROM:
        len = 8;
        break;
    case MODE_PAGE_AUDIO_CTL:
        len = 16;
        break;
    case MODE_PAGE_CAPABILITIES:
        len = 22;
        break;
    default:
        return 0;
    }

    memset(p, 0, len);
    p[0] = code;
    p[1] = len - 2;
    for (i = 0; i < ATAPI_MODE_VALUES; i++) {
        if (atapi_mode_fields[i].page == code) {
            p[atapi_mode_fields[i].offset] = values[i];
        }
    }
    if (control == 1) {
        return len;
    }

    switch (code) {
    case MODE_PAGE_CDROM:
        stw_be_p(p + 4, 60); /* S units per M unit */
        stw_be_p(p + 6, 75); /* F units per S unit */
        break;
    case MODE_PAGE_AUDIO_CTL:
        stw_be_p(p + 6, 75); /* logical blocks per second */
        break;
    case MODE_PAGE_CAPABILITIES:
        p[2] = 0x3b; /* read CDR/CDRW/DVDROM/DVDR/DVDRAM */
        /* Claim PLAY_AUDIO capability (0x01) since some Linux
           code checks for this to automount media. */
        p[4] = 0x71;
        p[5] = 3 << 5;
        p[6] = (1 << 0) | (1 << 3) | (1 << 5);
        if (s->tray_locked) {
            p[6] |= 1 << 1;
        }
        stw_be_p(p + 8, 704); /* 4x read speed */
        stw_be_p(p + 10, 2); /* Two volume levels */
        stw_be_p(p + 12, 512); /* 512k buffer */
        stw_be_p(p + 14, 704); /* 4x read speed current */
        break;
    }
    return len;
}

/* SFF-8020i Table 59; it has no code for a DVD. */
static uint8_t atapi_medium_type(IDEState *s)
{
    if (s->tray_open) {
        return 0x71;
    }
    if (!media_present(s)) {
        return 0x70;
    }
    return media_is_cd(s) ? 0x01 : 0x00;
}

static void cmd_mode_sense(IDEState *s, uint8_t *buf)
{
    int max_len = lduw_be_p(buf + 7);
    int control = buf[2] >> 6;
    uint8_t code = buf[2] & 0x3f;
    int len = 8;

    if (control == 3) { /* saved values */
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                            ASC_SAVING_PARAMETERS_NOT_SUPPORTED);
        return;
    }

    memset(buf, 0, 8);
    buf[2] = atapi_medium_type(s);
    if (code == 0x3f) {
        for (code = 0; code < 0x3f; code++) {
            len += atapi_mode_page(s, code, control, buf + len);
        }
    } else {
        len += atapi_mode_page(s, code, control, buf + len);
        if (len == 8) {
            ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                                ASC_INV_FIELD_IN_CMD_PACKET);
            return;
        }
    }
    stw_be_p(buf, len - 2);
    ide_atapi_cmd_reply(s, len, max_len);
}

/* Return 0, or the additional sense code for a bad list (SFF-8020i 10.8.4). */
static int atapi_mode_select(IDEState *s, const uint8_t *list, int len)
{
    uint8_t mode[ATAPI_MODE_VALUES];
    int pos, i;

    if (len < 8) {
        return ASC_PARAMETER_LIST_LENGTH_ERROR;
    }
    if (lduw_be_p(list + 6)) { /* block descriptors */
        return ASC_INV_FIELD_IN_PARAMETER_LIST;
    }

    memcpy(mode, s->atapi_mode, sizeof(mode));
    for (pos = 8; pos < len; pos += 2 + list[pos + 1]) {
        uint8_t current[22], mask[22];
        uint8_t code = list[pos] & 0x3f;
        int size = atapi_mode_page(s, code, 0, current);

        if (len - pos < 2) {
            return ASC_PARAMETER_LIST_LENGTH_ERROR;
        }
        if (size == 0 || list[pos + 1] != size - 2) {
            return ASC_INV_FIELD_IN_PARAMETER_LIST;
        }
        if (pos + size > len) {
            return ASC_PARAMETER_LIST_LENGTH_ERROR;
        }
        atapi_mode_page(s, code, 1, mask);
        for (i = 2; i < size; i++) {
            if ((list[pos + i] ^ current[i]) & ~mask[i]) {
                return ASC_INV_FIELD_IN_PARAMETER_LIST;
            }
        }
        /* DTE needs PER (Table 66). */
        if (code == MODE_PAGE_R_W_ERROR && (list[pos + 2] & 0x06) == 0x02) {
            return ASC_INV_FIELD_IN_PARAMETER_LIST;
        }
        for (i = 0; i < ATAPI_MODE_VALUES; i++) {
            if (atapi_mode_fields[i].page == code) {
                mode[i] = list[pos + atapi_mode_fields[i].offset];
            }
        }
    }
    memcpy(s->atapi_mode, mode, sizeof(mode));
    return 0;
}

static void atapi_mode_select_end(IDEState *s, int len)
{
    int asc = atapi_mode_select(s, s->io_buffer, len);

    if (asc) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, asc);
    } else {
        ide_atapi_cmd_ok(s);
    }
}

/* The host has written a block of the parameter list up to data_end. */
void ide_atapi_mode_select_pio(IDEState *s)
{
    uint8_t *start = s->data_end;
    int size = atapi_byte_count_limit(s);

    if (s->packet_transfer_size == 0) {
        atapi_mode_select_end(s, start - s->io_buffer);
        return;
    }
    /* Every block but the last one has an even length. */
    size = MIN(s->packet_transfer_size, MAX(size & ~1, 2));
    s->lcyl = size;
    s->hcyl = size >> 8;
    s->packet_transfer_size -= size;
    s->status = READY_STAT | SEEK_STAT;
    s->nsector &= ~7; /* data from the host */
    ide_bus_set_irq(s->bus);
    ide_transfer_start(s, start, size, ide_atapi_mode_select_pio);
}

static void atapi_mode_select_dma_cb(void *opaque, int ret)
{
    IDEState *s = opaque;
    int len = s->packet_transfer_size;
    bool complete;

    s->io_buffer_index = 0;
    s->io_buffer_size = len;
    complete = s->bus->dma->ops->rw_buf(s->bus->dma, 0);
    ide_set_inactive(s, false);
    if (complete) {
        atapi_mode_select_end(s, len);
    } else {
        ide_atapi_cmd_error(s, ABORTED_COMMAND, ASC_DATA_PHASE_ERROR);
    }
}

static void cmd_mode_select(IDEState *s, uint8_t *buf)
{
    int len = lduw_be_p(buf + 7);

    if (buf[1] & 0x01) { /* save pages */
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_INV_FIELD_IN_CMD_PACKET);
        return;
    }
    if (len == 0) {
        ide_atapi_cmd_ok(s);
        return;
    }
    if (len > ATAPI_SECTOR_SIZE) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                            ASC_PARAMETER_LIST_LENGTH_ERROR);
        return;
    }
    if (!validate_bcl(s)) {
        return;
    }

    s->lba = -1;
    s->packet_transfer_size = len;
    if (s->atapi_dma) {
        s->status = READY_STAT | SEEK_STAT | DRQ_STAT;
        ide_start_dma(s, atapi_mode_select_dma_cb);
    } else {
        s->data_end = s->io_buffer;
        ide_atapi_mode_select_pio(s);
    }
}

static void cmd_test_unit_ready(IDEState *s, uint8_t *buf)
{
    /* Not Ready Conditions are already handled in ide_atapi_cmd(), so if we
     * come here, we know that it's ready. */
    ide_atapi_cmd_ok(s);
}

static void cmd_prevent_allow_medium_removal(IDEState *s, uint8_t* buf)
{
    s->tray_locked = buf[4] & 1;
    blk_lock_medium(s->blk, buf[4] & 1);
    ide_atapi_cmd_ok(s);
}

static void cmd_read(IDEState *s, uint8_t* buf)
{
    unsigned int nb_sectors, lba;

    /* Total logical sectors of ATAPI_SECTOR_SIZE(=2048) bytes */
    uint64_t total_sectors = s->nb_sectors >> 2;

    if (buf[0] == GPCMD_READ_10) {
        nb_sectors = lduw_be_p(buf + 7);
    } else {
        nb_sectors = ldl_be_p(buf + 6);
    }
    if (nb_sectors == 0) {
        ide_atapi_cmd_ok(s);
        return;
    }

    lba = ldl_be_p(buf + 2);
    if (lba >= total_sectors || lba + nb_sectors - 1 >= total_sectors) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_LOGICAL_BLOCK_OOR);
        return;
    }

    ide_atapi_cmd_read(s, lba, nb_sectors, 2048);
}

/*
 * READ CD and READ CD MSF of Mode 1 sectors.  Byte 9 selects a contiguous part
 * of the raw sector, and the error flags follow it (MMC-3 Tables 148-153).
 */
static void atapi_read_cd(IDEState *s, const uint8_t *cdb, unsigned int lba,
                          unsigned int nb_sectors)
{
    /* Total logical sectors of ATAPI_SECTOR_SIZE(=2048) bytes */
    uint64_t total_sectors = s->nb_sectors >> 2;
    uint8_t type = (cdb[1] >> 2) & 7;
    bool sync = cdb[9] & 0x80;
    bool header = cdb[9] & 0x20;
    bool user_data = cdb[9] & 0x10;
    bool ecc = cdb[9] & 0x08;
    uint8_t error_flags = (cdb[9] >> 1) & 3;
    int start, end, size;

    if (nb_sectors == 0) {
        ide_atapi_cmd_ok(s);
        return;
    }

    if (lba >= total_sectors || lba + nb_sectors - 1 >= total_sectors) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_LOGICAL_BLOCK_OOR);
        return;
    }

    /*
     * The selected fields must be contiguous.  A Mode 1 sector has no
     * subheader, and the drive has no sub-channel data.
     */
    if (type > 5 || error_flags == 3 || (cdb[10] & 7) != 0 ||
        (ecc && !user_data) || (sync && !header) ||
        (error_flags && !(cdb[9] & 0xf8))) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_INV_FIELD_IN_CMD_PACKET);
        return;
    }
    if (type != 0 && type != 2) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_ILLEGAL_MODE_FOR_TRACK);
        return;
    }

    start = sync ? 0 : header ? 12 : 16;
    end = ecc ? CDROM_RAW_SECTOR_SIZE : user_data ? 2064 : header ? 16 : start;
    size = end - start;
    if (error_flags) {
        size += error_flags == 1 ? 294 : 296;
    }
    if (size == 0) {
        ide_atapi_cmd_ok(s);
        return;
    }

    /* Check validity of BCL before transferring data */
    if (!validate_bcl(s)) {
        return;
    }

    s->cd_raw_offset = start;
    s->cd_raw_size = end - start;
    ide_atapi_cmd_read(s, lba, nb_sectors, size);
}

static void cmd_read_cd(IDEState *s, uint8_t *buf)
{
    atapi_read_cd(s, buf, ldl_be_p(buf + 2), ldl_be_p(buf + 5) & 0xffffff);
}

/* The end address is the first one that is not read (SFF-8020i 10.8.16). */
static void cmd_read_cd_msf(IDEState *s, uint8_t *buf)
{
    int start = (buf[3] * 60 + buf[4]) * 75 + buf[5];
    int end = (buf[6] * 60 + buf[7]) * 75 + buf[8];

    if (buf[4] >= 60 || buf[5] >= 75 || buf[7] >= 60 || buf[8] >= 75 ||
        start > end) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_INV_FIELD_IN_CMD_PACKET);
        return;
    }
    if (start < 150 && start != end) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_LOGICAL_BLOCK_OOR);
        return;
    }
    atapi_read_cd(s, buf, start - 150, end - start);
}

static void cmd_read_header(IDEState *s, uint8_t *buf)
{
    unsigned int lba = ldl_be_p(buf + 2);
    int msf = buf[1] & 0x02;
    int max_len = lduw_be_p(buf + 7);

    if (lba >= s->nb_sectors >> 2) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_LOGICAL_BLOCK_OOR);
        return;
    }
    if (!media_is_cd(s)) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_ILLEGAL_MODE_FOR_TRACK);
        return;
    }
    ide_atapi_cmd_reply(s, cdrom_read_header(buf, lba, msf), max_len);
}

static void cmd_read_subchannel(IDEState *s, uint8_t *buf)
{
    int max_len = lduw_be_p(buf + 7);
    int len = cdrom_read_subchannel(buf, buf, s->cd_position);

    if (len < 0) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_INV_FIELD_IN_CMD_PACKET);
        return;
    }
    ide_atapi_cmd_reply(s, len, max_len);
}

/* No play or scan operation can be in progress. */
static void cmd_stop_play_scan(IDEState *s, uint8_t *buf)
{
    ide_atapi_cmd_ok(s);
}

static void cmd_seek(IDEState *s, uint8_t* buf)
{
    unsigned int lba;
    uint64_t total_sectors = s->nb_sectors >> 2;

    lba = ldl_be_p(buf + 2);
    if (lba >= total_sectors) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_LOGICAL_BLOCK_OOR);
        return;
    }
    s->cd_position = lba;

    ide_atapi_cmd_ok(s);
}

static void cmd_start_stop_unit(IDEState *s, uint8_t* buf)
{
    bool start = buf[4] & 1;
    bool loej = buf[4] & 2;     /* load on start, eject on !start */
    int pwrcnd = buf[4] & 0xf0;

    if (pwrcnd) {
        /* eject/load only happens for power condition == 0 */
        ide_atapi_cmd_ok(s);
        return;
    }

    if (loej) {
        if (!start && !s->tray_open && s->tray_locked) {
            ide_atapi_cmd_error(s, NOT_READY, ASC_MEDIA_REMOVAL_PREVENTED);
            return;
        }

        if (s->tray_open != !start) {
            blk_eject(s->blk, !start);
            s->tray_open = !start;
        }
    }

    ide_atapi_cmd_ok(s);
}

static void cmd_mechanism_status(IDEState *s, uint8_t* buf)
{
    int max_len = lduw_be_p(buf + 8);

    stw_be_p(buf, 0);
    /* no current LBA */
    buf[2] = 0;
    buf[3] = 0;
    buf[4] = 0;
    buf[5] = 1;
    stw_be_p(buf + 6, 0);
    ide_atapi_cmd_reply(s, 8, max_len);
}

static void cmd_read_toc_pma_atip(IDEState *s, uint8_t* buf)
{
    int format, msf, start_track, len;
    int max_len;
    uint64_t total_sectors = s->nb_sectors >> 2;

    max_len = lduw_be_p(buf + 7);
    /* Byte 9 holds the format only while byte 2 is 0 (SFF-8020i 10.8.19). */
    format = buf[2] & 0xf;
    if (format == 0) {
        format = buf[9] >> 6;
    }
    msf = (buf[1] >> 1) & 1;
    start_track = buf[6];

    switch(format) {
    case 0:
        len = cdrom_read_toc(total_sectors, buf, msf, start_track);
        if (len < 0)
            goto error_cmd;
        ide_atapi_cmd_reply(s, len, max_len);
        break;
    case 1:
        ide_atapi_cmd_reply(s, cdrom_read_toc_session(buf, msf), max_len);
        break;
    case 2:
        len = cdrom_read_toc_raw(total_sectors, buf, msf, start_track);
        if (len < 0)
            goto error_cmd;
        ide_atapi_cmd_reply(s, len, max_len);
        break;
    default:
    error_cmd:
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                            ASC_INV_FIELD_IN_CMD_PACKET);
    }
}

static void cmd_read_cdvd_capacity(IDEState *s, uint8_t* buf)
{
    uint64_t total_sectors = s->nb_sectors >> 2;

    /* NOTE: it is really the number of sectors minus 1 */
    stl_be_p(buf, total_sectors - 1);
    stl_be_p(buf + 4, 2048);
    ide_atapi_cmd_reply(s, 8, 8);
}

static void cmd_read_disc_information(IDEState *s, uint8_t* buf)
{
    uint8_t type = buf[1] & 7;
    uint32_t max_len = lduw_be_p(buf + 7);

    /* Types 1/2 are only defined for Blu-Ray.  */
    if (type != 0) {
        ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                            ASC_INV_FIELD_IN_CMD_PACKET);
        return;
    }

    memset(buf, 0, 34);
    buf[1] = 32;
    buf[2] = 0xe; /* last session complete, disc finalized */
    buf[3] = 1;   /* first track on disc */
    buf[4] = 1;   /* # of sessions */
    buf[5] = 1;   /* first track of last session */
    buf[6] = 1;   /* last track of last session */
    buf[7] = 0x20; /* unrestricted use */
    buf[8] = 0x00; /* CD-ROM or DVD-ROM */
    /* 9-10-11: most significant byte corresponding bytes 4-5-6 */
    /* 12-23: not meaningful for CD-ROM or DVD-ROM */
    /* 24-31: disc bar code */
    /* 32: disc application code */
    /* 33: number of OPC tables */

    ide_atapi_cmd_reply(s, 34, max_len);
}

static void cmd_read_dvd_structure(IDEState *s, uint8_t* buf)
{
    int max_len;
    int media = buf[1];
    int layer = buf[6];
    int format = buf[7];
    int ret;

    max_len = lduw_be_p(buf + 8);

    if (format < 0xff) {
        if (media_is_cd(s)) {
            ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                                ASC_INCOMPATIBLE_FORMAT);
            return;
        } else if (!media_present(s)) {
            ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                                ASC_INV_FIELD_IN_CMD_PACKET);
            return;
        }
    }

    memset(buf, 0, max_len > IDE_DMA_BUF_SECTORS * BDRV_SECTOR_SIZE + 4 ?
           IDE_DMA_BUF_SECTORS * BDRV_SECTOR_SIZE + 4 : max_len);

    switch (format) {
        case 0x00 ... 0x7f:
        case 0xff:
            if (media == 0) {
                ret = ide_dvd_read_structure(s, format, layer, buf);

                if (ret < 0) {
                    ide_atapi_cmd_error(s, ILLEGAL_REQUEST, -ret);
                } else {
                    ide_atapi_cmd_reply(s, ret, max_len);
                }

                break;
            }
            /* TODO: BD support, fall through for now */

        /* Generic disk structures */
        case 0x80: /* TODO: AACS volume identifier */
        case 0x81: /* TODO: AACS media serial number */
        case 0x82: /* TODO: AACS media identifier */
        case 0x83: /* TODO: AACS media key block */
        case 0x90: /* TODO: List of recognized format layers */
        case 0xc0: /* TODO: Write protection status */
        default:
            ide_atapi_cmd_error(s, ILLEGAL_REQUEST,
                                ASC_INV_FIELD_IN_CMD_PACKET);
            break;
    }
}

static void cmd_set_speed(IDEState *s, uint8_t* buf)
{
    ide_atapi_cmd_ok(s);
}

enum {
    /*
     * Only commands flagged as ALLOW_UA are allowed to run under a
     * unit attention condition. (See MMC-5, section 4.1.6.1)
     */
    ALLOW_UA = 0x01,

    /*
     * Commands flagged with CHECK_READY can only execute if a medium is present.
     * Otherwise they report the Not Ready Condition. (See MMC-5, section
     * 4.1.8)
     */
    CHECK_READY = 0x02,

    /*
     * Commands flagged with NONDATA do not in any circumstances return
     * any data via ide_atapi_cmd_reply. These commands are exempt from
     * the normal byte_count_limit constraints.
     * See ATA8-ACS3 "7.21.5 Byte Count Limit"
     */
    NONDATA = 0x04,

    /*
     * CONDDATA implies a command that transfers data only conditionally based
     * on the presence of suboptions. It should be exempt from the BCL check at
     * command validation time, but it needs to be checked at the command
     * handler level instead.
     */
    CONDDATA = 0x08,
};

static const struct AtapiCmd {
    void (*handler)(IDEState *s, uint8_t *buf);
    int flags;
} atapi_cmd_table[0x100] = {
    [ 0x00 ] = { cmd_test_unit_ready,               CHECK_READY | NONDATA },
    [ 0x03 ] = { cmd_request_sense,                 ALLOW_UA },
    [ 0x12 ] = { cmd_inquiry,                       ALLOW_UA },
    [ 0x1b ] = { cmd_start_stop_unit,               NONDATA }, /* [1] */
    [ 0x1e ] = { cmd_prevent_allow_medium_removal,  NONDATA },
    [ 0x25 ] = { cmd_read_cdvd_capacity,            CHECK_READY },
    [ 0x28 ] = { cmd_read, /* (10) */               CHECK_READY },
    [ 0x2b ] = { cmd_seek,                          CHECK_READY | NONDATA },
    [ 0x42 ] = { cmd_read_subchannel,               CHECK_READY },
    [ 0x43 ] = { cmd_read_toc_pma_atip,             CHECK_READY },
    [ 0x44 ] = { cmd_read_header,                   CHECK_READY },
    [ 0x46 ] = { cmd_get_configuration,             ALLOW_UA },
    [ 0x4a ] = { cmd_get_event_status_notification, ALLOW_UA },
    [ 0x4e ] = { cmd_stop_play_scan,                CHECK_READY | NONDATA },
    [ 0x51 ] = { cmd_read_disc_information,         CHECK_READY },
    [ 0x55 ] = { cmd_mode_select, /* (10) */        CONDDATA },
    [ 0x5a ] = { cmd_mode_sense, /* (10) */         0 },
    [ 0xa8 ] = { cmd_read, /* (12) */               CHECK_READY },
    [ 0xad ] = { cmd_read_dvd_structure,            CHECK_READY },
    [ 0xb9 ] = { cmd_read_cd_msf,                   CHECK_READY | CONDDATA },
    [ 0xbb ] = { cmd_set_speed,                     NONDATA },
    [ 0xbd ] = { cmd_mechanism_status,              0 },
    [ 0xbe ] = { cmd_read_cd,                       CHECK_READY | CONDDATA },
    /* [1] handler detects and reports not ready condition itself */
};

/*
 * A drive works on a packet behind BSY for longer than a host takes to arm
 * its bus master after the packet: Windows' atapi.sys arms it right after the
 * last packet word and clears its interrupt bit as it does (WSRV03
 * drivers/storage/ide/atapi/atapi.c:2826-2833, pciidex/bm.c:589-591).  The
 * emulated host can take any time to get there, so a DMA packet waits for the
 * bus master start; without one the drive answers after 10 ms.  A command
 * that failed inside the packet write lost its interrupt to that clear, and
 * on a native PCI channel the line then stayed asserted with no driver
 * claiming it.
 */
#define ATAPI_DMA_PACKET_TIMEOUT_NS (10 * SCALE_MS)

static void ide_atapi_cmd_exec(IDEState *s);

void ide_atapi_cmd(IDEState *s)
{
    /*
     * The packet has just been delivered; a device raises BSY while it
     * processes it (ATA/ATAPI-5 packet command protocol), and the vendor
     * i2000 firmware waits for that before it waits for DRQ.
     */
    ide_bus_open_bsy_window(s);

    /* AHCI moves the packet itself and expects the command to run now. */
    if (!s->atapi_dma || s->bus->dma->ops->pio_transfer) {
        ide_atapi_cmd_exec(s);
        return;
    }
    s->status |= BUSY_STAT;
    timer_mod(s->atapi_packet_timer, qemu_clock_get_ns(QEMU_CLOCK_VIRTUAL) +
              ATAPI_DMA_PACKET_TIMEOUT_NS);
}

void ide_atapi_packet_timer_cb(void *opaque)
{
    IDEState *s = opaque;

    s->status &= ~BUSY_STAT;
    ide_atapi_cmd_exec(s);
}

void ide_atapi_bus_master_started(IDEState *s)
{
    if (timer_pending(s->atapi_packet_timer)) {
        timer_del(s->atapi_packet_timer);
        ide_atapi_packet_timer_cb(s);
    }
}

static void ide_atapi_cmd_exec(IDEState *s)
{
    uint8_t *buf = s->io_buffer;
    const struct AtapiCmd *cmd = &atapi_cmd_table[s->io_buffer[0]];

    trace_ide_atapi_cmd(s, s->io_buffer[0]);

    if (trace_event_get_state_backends(TRACE_IDE_ATAPI_CMD_PACKET)) {
        g_autoptr(GString) str =
            qemu_hexdump_line(NULL, buf, ATAPI_PACKET_SIZE, 1, 0);
        trace_ide_atapi_cmd_packet(s, s->lcyl | (s->hcyl << 8), str->str);
    }

    /*
     * If there's a UNIT_ATTENTION condition pending, only command flagged with
     * ALLOW_UA are allowed to complete. with other commands getting a CHECK
     * condition response unless a higher priority status, defined by the drive
     * here, is pending.
     */
    if (s->sense_key == UNIT_ATTENTION && !(cmd->flags & ALLOW_UA)) {
        ide_atapi_cmd_check_status(s);
        return;
    }
    /*
     * Any other command loses the sense data of the last one (SFF-8020i
     * 10.8.20, 10.8.20.4); a unit attention stays until REQUEST SENSE
     * reports it, and INQUIRY does not clear it (10.6).
     */
    if (buf[0] != GPCMD_REQUEST_SENSE && s->sense_key != UNIT_ATTENTION) {
        s->sense_key = NO_SENSE;
        s->asc = 0;
    }
    /*
     * When a CD gets changed, we have to report an ejected state and
     * then a loaded state to guests so that they detect tray
     * open/close and media change events.  Guests that do not use
     * GET_EVENT_STATUS_NOTIFICATION to detect such tray open/close
     * states rely on this behavior.
     */
    if (!(cmd->flags & ALLOW_UA) &&
        !s->tray_open && blk_is_inserted(s->blk) && s->cdrom_changed) {

        if (s->cdrom_changed == 1) {
            ide_atapi_cmd_error(s, NOT_READY, ASC_MEDIUM_NOT_PRESENT);
            s->cdrom_changed = 2;
        } else {
            ide_atapi_cmd_error(s, UNIT_ATTENTION, ASC_MEDIUM_MAY_HAVE_CHANGED);
            s->cdrom_changed = 0;
        }

        return;
    }

    /* Report a Not Ready condition if appropriate for the command */
    if ((cmd->flags & CHECK_READY) &&
        (!media_present(s) || !blk_is_inserted(s->blk)))
    {
        ide_atapi_cmd_error(s, NOT_READY, ASC_MEDIUM_NOT_PRESENT);
        return;
    }

    /* Commands that don't transfer DATA permit the byte_count_limit to be 0.
     * If this is a data-transferring PIO command and BCL is 0,
     * we abort at the /ATA/ level, not the ATAPI level.
     * See ATA8 ACS3 section 7.17.6.49 and 7.21.5 */
    if (cmd->handler && !(cmd->flags & (NONDATA | CONDDATA))) {
        if (!validate_bcl(s)) {
            return;
        }
    }

    /* Execute the command */
    if (cmd->handler) {
        cmd->handler(s, buf);
        return;
    }

    ide_atapi_cmd_error(s, ILLEGAL_REQUEST, ASC_ILLEGAL_OPCODE);
}
