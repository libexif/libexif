/** \file test-mnote-apple.c
 * \brief Regression tests for Apple MakerNote bounds and allocation limits.
 *
 * Copyright (C) 2026 libexif contributors
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA  02110-1301  USA.
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "libexif/exif-data.h"
#include "libexif/exif-mem.h"
#include "libexif/exif-mnote-data.h"
#include "libexif/exif-mnote-data-priv.h"
#include "libexif/apple/exif-mnote-data-apple.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MNOTE_OFFSET 50

static void put16_le(unsigned char *b, unsigned int o, unsigned int v) {
    b[o]     = (unsigned char)(v & 0xff);
    b[o + 1] = (unsigned char)((v >> 8) & 0xff);
}

static void put32_le(unsigned char *b, unsigned int o, unsigned int v) {
    b[o]     = (unsigned char)(v & 0xff);
    b[o + 1] = (unsigned char)((v >> 8) & 0xff);
    b[o + 2] = (unsigned char)((v >> 16) & 0xff);
    b[o + 3] = (unsigned char)((v >> 24) & 0xff);
}

static unsigned int build_exif(unsigned char *b, const unsigned char *mnote,
                               unsigned int mlen) {
    memset(b, 0, MNOTE_OFFSET);
    memcpy(b, "Exif\0\0", 6);
    b[6] = 'I';
    b[7] = 'I';
    put16_le(b, 8, 42);
    put32_le(b, 10, 8);
    put16_le(b, 14, 1);
    put16_le(b, 16, EXIF_TAG_EXIF_IFD_POINTER);
    put16_le(b, 18, EXIF_FORMAT_LONG);
    put32_le(b, 20, 1);
    put32_le(b, 24, 26);
    put32_le(b, 28, 0);

    put16_le(b, 32, 1);
    put16_le(b, 34, EXIF_TAG_MAKER_NOTE);
    put16_le(b, 36, EXIF_FORMAT_UNDEFINED);
    put32_le(b, 38, mlen);
    put32_le(b, 42, MNOTE_OFFSET - 6);
    put32_le(b, 46, 0);

    memcpy(b + MNOTE_OFFSET, mnote, mlen);
    return MNOTE_OFFSET + mlen;
}

/* Load the MakerNote directly, since Apple support is not built into
 * libexif yet and exif_data_get_mnote_data() would not find it. */
static ExifMnoteData *load_apple_mnote(const unsigned char *exif,
                                       unsigned int total) {
    ExifMem *mem = exif_mem_new_default();
    ExifMnoteData *md;

    if (!mem) return NULL;
    md = exif_mnote_data_apple_new(mem);
    exif_mem_unref(mem);
    if (!md) return NULL;

    exif_mnote_data_set_offset(md, MNOTE_OFFSET - 6);
    exif_mnote_data_load(md, exif, total);
    return md;
}

static void put_apple_entry_le(unsigned char *m, unsigned int o,
                               unsigned int tag, unsigned int fmt,
                               unsigned int count, unsigned int val_or_ofs) {
    put16_le(m, o + 0, tag);
    put16_le(m, o + 2, fmt);
    put32_le(m, o + 4, count);
    put32_le(m, o + 8, val_or_ofs);
}

/* 1. Invalid offset entry must advance ofs and not be counted; valid entry after it must load. */
static int test_skip_invalid_entry(void) {
    unsigned char mnote[16 + 2 * 12 + 4];
    unsigned char exif[MNOTE_OFFSET + sizeof(mnote)];
    ExifMnoteData *md;
    unsigned int total;

    memset(mnote, 0, sizeof(mnote));
    memcpy(mnote, "Apple iOS\0\0\x01", 12);
    mnote[12] = 'I';
    mnote[13] = 'I';
    put16_le(mnote, 14, 2);

    /* Entry 0: out-of-bounds offset (relative offset 0x10000) */
    put_apple_entry_le(mnote, 16, 0x0001, EXIF_FORMAT_BYTE, 8, 0x10000);
    /* Entry 1: valid inline 4-byte entry */
    put_apple_entry_le(mnote, 28, 0x0002, EXIF_FORMAT_LONG, 1, 42);

    total = build_exif(exif, mnote, (unsigned int)sizeof(mnote));
    md = load_apple_mnote(exif, total);
    if (!md) return 1;

    if (exif_mnote_data_count(md) != 1 || exif_mnote_data_get_id(md, 0) != 0x0002) {
        fprintf(stderr, "Expected 1 valid entry (tag 0x0002), got count=%u id=0x%x\n",
                exif_mnote_data_count(md), exif_mnote_data_get_id(md, 0));
        exif_mnote_data_unref(md);
        return 1;
    }

    exif_mnote_data_unref(md);
    return 0;
}

/* 2. Repeated overlapping entries must be capped by aggregate input size. */
static int test_aggregate_alloc_limit(void) {
    const unsigned int ntags = 10;
    const unsigned int payload_len = 100;
    const unsigned int mlen = 16 + ntags * 12 + 4 + payload_len;
    unsigned char *mnote = calloc(1, mlen);
    unsigned char *exif = calloc(1, MNOTE_OFFSET + mlen);
    ExifMnoteData *md;
    unsigned int i, total, count;

    if (!mnote || !exif) {
        free(mnote);
        free(exif);
        return 1;
    }

    memcpy(mnote, "Apple iOS\0\0\x01", 12);
    mnote[12] = 'I';
    mnote[13] = 'I';
    put16_le(mnote, 14, ntags);

    /* Every tag points to the same 100-byte payload (10 * 100 = 1000 > total). */
    for (i = 0; i < ntags; i++) {
        put_apple_entry_le(mnote, 16 + i * 12, 0x0010 + i,
                           EXIF_FORMAT_UNDEFINED, payload_len,
                           6 + 16 + ntags * 12 + 4);
    }

    total = build_exif(exif, mnote, mlen);
    md = load_apple_mnote(exif, total);
    free(mnote);
    free(exif);
    if (!md) return 1;

    count = exif_mnote_data_count(md);
    if (count == 0 || count >= ntags) {
        fprintf(stderr, "Expected aggregate limit to stop before %u entries, got %u\n",
                ntags, count);
        exif_mnote_data_unref(md);
        return 1;
    }

    exif_mnote_data_unref(md);
    return 0;
}

/* 3. Zero-component entry followed by byte-order swap must remain safe. */
static int test_empty_entry_byte_order_swap(void) {
    unsigned char mnote[16 + 1 * 12 + 4];
    unsigned char exif[MNOTE_OFFSET + sizeof(mnote)];
    ExifMnoteData *md;
    unsigned int total;

    memset(mnote, 0, sizeof(mnote));
    memcpy(mnote, "Apple iOS\0\0\x01", 12);
    mnote[12] = 'I';
    mnote[13] = 'I';
    put16_le(mnote, 14, 1);
    put_apple_entry_le(mnote, 16, 0x0003, EXIF_FORMAT_SHORT, 0, 0);

    total = build_exif(exif, mnote, (unsigned int)sizeof(mnote));
    md = load_apple_mnote(exif, total);
    if (!md) return 1;

    exif_mnote_data_set_byte_order(md, EXIF_BYTE_ORDER_MOTOROLA);
    exif_mnote_data_unref(md);
    return 0;
}

int main(void) {
    if (test_skip_invalid_entry()) return 1;
    if (test_aggregate_alloc_limit()) return 1;
    if (test_empty_entry_byte_order_swap()) return 1;
    return 0;
}
