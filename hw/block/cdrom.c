/*
 * QEMU ATAPI CD-ROM Emulator
 *
 * Copyright (c) 2006 Fabrice Bellard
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

/* ??? Most of the ATAPI emulation is still in ide.c.  It should be moved
   here.  */

#include "qemu/osdep.h"
#include "qemu/bcd.h"
#include "qemu/bswap.h"
#include "hw/scsi/scsi.h"

static void lba_to_msf(uint8_t *buf, int lba)
{
    lba += 150;
    buf[0] = (lba / 75) / 60;
    buf[1] = (lba / 75) % 60;
    buf[2] = lba % 75;
}

/* same toc as bochs. Return -1 if error or the toc length */
/* XXX: check this */
int cdrom_read_toc(int nb_sectors, uint8_t *buf, int msf, int start_track)
{
    uint8_t *q;
    int len;

    if (start_track > 1 && start_track != 0xaa)
        return -1;
    q = buf + 2;
    *q++ = 1; /* first session */
    *q++ = 1; /* last session */
    if (start_track <= 1) {
        *q++ = 0; /* reserved */
        *q++ = 0x14; /* ADR, control */
        *q++ = 1;    /* track number */
        *q++ = 0; /* reserved */
        if (msf) {
            *q++ = 0; /* reserved */
            lba_to_msf(q, 0);
            q += 3;
        } else {
            /* sector 0 */
            stl_be_p(q, 0);
            q += 4;
        }
    }
    /* lead out track */
    *q++ = 0; /* reserved */
    *q++ = 0x16; /* ADR, control */
    *q++ = 0xaa; /* track number */
    *q++ = 0; /* reserved */
    if (msf) {
        *q++ = 0; /* reserved */
        lba_to_msf(q, nb_sectors);
        q += 3;
    } else {
        stl_be_p(q, nb_sectors);
        q += 4;
    }
    len = q - buf;
    stw_be_p(buf, len - 2);
    return len;
}

/* The only session holds track 1, a data track at LBA 0 (MMC-3 5.23.3). */
int cdrom_read_toc_session(uint8_t *buf, int msf)
{
    memset(buf, 0, 12);
    buf[1] = 0x0a;
    buf[2] = 1; /* first session */
    buf[3] = 1; /* last session */
    buf[5] = 0x14; /* ADR, control */
    buf[6] = 1; /* first track number in last session */
    if (msf) {
        lba_to_msf(buf + 9, 0);
    }
    return 12;
}

/* mostly same info as PearPc */
int cdrom_read_toc_raw(int nb_sectors, uint8_t *buf, int msf, int session_num)
{
    uint8_t *q;
    int len;

    q = buf + 2;
    *q++ = 1; /* first session */
    *q++ = 1; /* last session */

    *q++ = 1; /* session number */
    *q++ = 0x14; /* data track */
    *q++ = 0; /* track number */
    *q++ = 0xa0; /* lead-in */
    *q++ = 0; /* min */
    *q++ = 0; /* sec */
    *q++ = 0; /* frame */
    *q++ = 0;
    *q++ = 1; /* first track */
    *q++ = 0x00; /* disk type */
    *q++ = 0x00;

    *q++ = 1; /* session number */
    *q++ = 0x14; /* data track */
    *q++ = 0; /* track number */
    *q++ = 0xa1;
    *q++ = 0; /* min */
    *q++ = 0; /* sec */
    *q++ = 0; /* frame */
    *q++ = 0;
    *q++ = 1; /* last track */
    *q++ = 0x00;
    *q++ = 0x00;

    *q++ = 1; /* session number */
    *q++ = 0x14; /* data track */
    *q++ = 0; /* track number */
    *q++ = 0xa2; /* lead-out */
    *q++ = 0; /* min */
    *q++ = 0; /* sec */
    *q++ = 0; /* frame */
    if (msf) {
        *q++ = 0; /* reserved */
        lba_to_msf(q, nb_sectors);
        q += 3;
    } else {
        stl_be_p(q, nb_sectors);
        q += 4;
    }

    *q++ = 1; /* session number */
    *q++ = 0x14; /* ADR, control */
    *q++ = 0;    /* track number */
    *q++ = 1;    /* point */
    *q++ = 0; /* min */
    *q++ = 0; /* sec */
    *q++ = 0; /* frame */
    if (msf) {
        *q++ = 0;
        lba_to_msf(q, 0);
        q += 3;
    } else {
        *q++ = 0;
        *q++ = 0;
        *q++ = 0;
        *q++ = 0;
    }

    len = q - buf;
    stw_be_p(buf, len - 2);
    return len;
}

/*
 * READ HEADER, READ SUB-CHANNEL: every sector of the image is a Mode 1 sector
 * in track 1, index 1, which starts at LBA 0.
 */
int cdrom_read_header(uint8_t *buf, int lba, int msf)
{
    memset(buf, 0, 8);
    buf[0] = 1; /* CD-ROM data mode */
    if (msf) {
        lba_to_msf(buf + 5, lba);
    } else {
        stl_be_p(buf + 4, lba);
    }
    return 8;
}

/* Return -1 for an invalid field in the packet, or the length of the reply */
int cdrom_read_subchannel(const uint8_t *cdb, uint8_t *buf, int lba)
{
    bool msf = cdb[1] & 0x02;
    bool sub_q = cdb[2] & 0x40;
    uint8_t format = cdb[3];
    uint8_t track = cdb[6];
    int len;

    if (format < 1 || format > 3 || track != (format == 3 ? 1 : 0)) {
        return -1;
    }

    memset(buf, 0, 24);
    buf[1] = 0x15; /* no current audio status to return */
    if (!sub_q) {
        return 4;
    }

    buf[4] = format;
    if (format == 1) {
        buf[5] = 0x14; /* ADR, control */
        buf[6] = 1; /* track number */
        buf[7] = 1; /* index number */
        if (msf) {
            lba_to_msf(buf + 9, lba);
            buf[13] = (lba / 75) / 60;
            buf[14] = (lba / 75) % 60;
            buf[15] = lba % 75;
        } else {
            stl_be_p(buf + 8, lba);
            stl_be_p(buf + 12, lba);
        }
        len = 16;
    } else {
        /* An image has no catalogue number and no ISRC: MCVal, TCVal are 0. */
        if (format == 3) {
            buf[5] = 0x34; /* ADR, control */
        }
        len = 24;
    }
    stw_be_p(buf + 2, len - 4);
    return len;
}

/*
 * Keep the features that the RT field and the starting feature number of GET
 * CONFIGURATION select (MMC-3 5.5).  The data length covers the kept ones.
 */
int cdrom_select_features(const uint8_t *cdb, uint8_t *buf, int len)
{
    uint8_t rt = cdb[1] & 3;
    uint16_t start = lduw_be_p(cdb + 2);
    int from = 8, to = 8;

    if (rt == 3) {
        return -1;
    }
    while (from < len) {
        uint16_t feature = lduw_be_p(buf + from);
        int size = 4 + buf[from + 3];

        if (rt == 2 ? feature == start :
            feature >= start && (rt == 0 || (buf[from + 2] & 1))) {
            memmove(buf + to, buf + from, size);
            to += size;
        }
        from += size;
    }
    stl_be_p(buf, to - 4);
    return to;
}

/* x * y in GF(2^8) over x^8 + x^4 + x^3 + x^2 + 1 (ECMA-130 Annex A) */
static uint8_t gf_mul(uint8_t x, uint8_t y)
{
    uint8_t product = 0;

    for (; y; y >>= 1) {
        if (y & 1) {
            product ^= x;
        }
        x = (x << 1) ^ (x & 0x80 ? 0x1d : 0);
    }
    return product;
}

/*
 * One layer of the Reed-Solomon product code.  Each of the code words takes
 * "length" bytes of the "size" bytes at data, "step" 16-bit words apart, and
 * its two parity bytes make the sum and the weighted sum of the word zero.
 */
static void cdrom_parity(const uint8_t *data, int size, int words, int length,
                         int start, int step, uint8_t *parity)
{
    const uint8_t inv_alpha_plus_1 = 0xf4;
    int word, byte, i;

    for (word = 0; word < words; word++) {
        for (byte = 0; byte < 2; byte++) {
            uint8_t sum = 0, weighted = 0, first;

            for (i = 0; i < length; i++) {
                int at = 2 * ((word * start + i * step) % (size / 2)) + byte;

                sum ^= data[at];
                weighted = gf_mul(weighted ^ data[at], 2);
            }
            first = gf_mul(gf_mul(weighted, 2) ^ sum, inv_alpha_plus_1);
            parity[2 * word + byte] = first;
            parity[2 * (word + words) + byte] = first ^ sum;
        }
    }
}

/*
 * Make a complete Mode 1 sector (MMC-3 4.2.3.7.2) around the 2048 bytes of
 * user data at raw + 16.
 */
void cdrom_make_raw_sector(uint8_t *raw, int lba)
{
    uint32_t edc = 0;
    int i, bit;

    memset(raw, 0xff, 12);
    raw[0] = 0;
    raw[11] = 0;
    lba_to_msf(raw + 12, lba);
    for (i = 12; i < 15; i++) {
        raw[i] = to_bcd(raw[i]);
    }
    raw[15] = 1; /* mode */

    for (i = 0; i < 2064; i++) {
        edc ^= raw[i];
        for (bit = 0; bit < 8; bit++) {
            edc = (edc >> 1) ^ (edc & 1 ? 0xd8018001 : 0);
        }
    }
    stl_le_p(raw + 2064, edc);
    memset(raw + 2068, 0, 8);

    /* P has 43 columns of 24 words, Q 26 diagonals of 43 words. */
    cdrom_parity(raw + 12, 2064, 43, 24, 1, 43, raw + 2076);
    cdrom_parity(raw + 12, 2236, 26, 43, 43, 44, raw + 2248);
}

/*
 * The first sector and the number of sectors of READ CD (BEh) and READ CD MSF
 * (B9h), whose end address is the first one that is not read (SFF-8020i
 * 10.8.16).  Return 0, or the additional sense code of an illegal request.
 */
int cdrom_read_cd_range(const uint8_t *cdb, uint32_t *lba, uint32_t *count)
{
    int start, end;

    if (cdb[0] != 0xb9) {
        *lba = ldl_be_p(cdb + 2);
        *count = ldl_be_p(cdb + 5) & 0xffffff;
        return 0;
    }
    start = (cdb[3] * 60 + cdb[4]) * 75 + cdb[5];
    end = (cdb[6] * 60 + cdb[7]) * 75 + cdb[8];
    if (cdb[4] >= 60 || cdb[5] >= 75 || cdb[7] >= 60 || cdb[8] >= 75 ||
        start > end) {
        return 0x24;
    }
    if (start < 150 && start != end) {
        return 0x21;
    }
    *lba = start - 150;
    *count = end - start;
    return 0;
}

/*
 * READ CD and READ CD MSF of Mode 1 sectors.  Byte 9 selects a contiguous part
 * of the raw sector, and the error flags follow it (MMC-3 Tables 148-153).
 * Return 0, or the additional sense code of an illegal request.
 */
int cdrom_read_cd_layout(const uint8_t *cdb, CDROMReadCDLayout *layout)
{
    uint8_t type = (cdb[1] >> 2) & 7;
    bool sync = cdb[9] & 0x80;
    bool header = cdb[9] & 0x20;
    bool user_data = cdb[9] & 0x10;
    bool ecc = cdb[9] & 0x08;
    uint8_t error_flags = (cdb[9] >> 1) & 3;
    int end;

    /*
     * The selected fields must be contiguous.  A Mode 1 sector has no
     * subheader, and the drive has no sub-channel data.
     */
    if (type > 5 || error_flags == 3 || (cdb[10] & 7) != 0 ||
        (ecc && !user_data) || (sync && !header) ||
        (error_flags && !(cdb[9] & 0xf8))) {
        return 0x24;
    }
    if (type != 0 && type != 2) {
        return 0x64; /* illegal mode for this track */
    }

    layout->offset = sync ? 0 : header ? 12 : 16;
    end = ecc ? CDROM_RAW_SECTOR_SIZE : user_data ? 2064 :
          header ? 16 : layout->offset;
    layout->data_size = end - layout->offset;
    layout->size = layout->data_size;
    if (error_flags) {
        layout->size += error_flags == 1 ? 294 : 296;
    }
    return 0;
}
