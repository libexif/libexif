/* exif-mnote-data-apple.c
 *
 * Copyright (c) 2018 zhanwang-sky <zhanwang_sky@163.com>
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

#include <config.h>
#include "exif-mnote-data-apple.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libexif/exif-data.h>
#include <libexif/exif-system.h>
#include <libexif/exif-utils.h>

static void
exif_mnote_data_apple_free(ExifMnoteData *md) {
    ExifMnoteDataApple *d = (ExifMnoteDataApple *) md;
    unsigned int i;

    /*printf("%s\n", __FUNCTION__);*/

    if (!d) {
        return;
    }

    if (d->entries) {
        for (i = 0; i < d->count; i++) {
            if (d->entries[i].data) {
                exif_mem_free(md->mem, d->entries[i].data);
            }
        }
        exif_mem_free(md->mem, d->entries);
        d->entries = NULL;
        d->count = 0;
    }

    return;
}

static void
exif_mnote_data_apple_load(ExifMnoteData *md, const unsigned char *buf, unsigned int buf_size) {
    ExifMnoteDataApple *d = (ExifMnoteDataApple *) md;
    unsigned int c;
    size_t i, tcount = 0;
    size_t dsize;
    size_t ofs, dofs, copied_size = 0;

    /*printf("%s\n", __FUNCTION__);*/

    if (!d) {
        return;
    }
    if (!buf || (buf_size < 6 + 16)) {
        exif_log(md->log, EXIF_LOG_CODE_CORRUPT_DATA,
                 "ExifMnoteDataApple", "Short MakerNote");
        return;
    }

    /* Start of interesting data */
    if (exif_check_overflow(d->offset, buf_size, 6 + 16)) {
        exif_log(md->log, EXIF_LOG_CODE_CORRUPT_DATA,
                 "ExifMnoteDataApple", "Short MakerNote");
        return;
    }
    ofs = (size_t)d->offset + 6;

    if ((buf[ofs + 12] == 'M') && (buf[ofs + 13] == 'M')) {
        d->order = EXIF_BYTE_ORDER_MOTOROLA;
    } else if ((buf[ofs + 12] == 'I') && (buf[ofs + 13] == 'I')) {
        d->order = EXIF_BYTE_ORDER_INTEL;
    } else {
        exif_log(md->log, EXIF_LOG_CODE_CORRUPT_DATA,
                "ExifMnoteDataApple", "Unrecognized byte order");
        return;
    }

    c = (unsigned int) exif_get_short(buf + ofs + 14, d->order);
    ofs += 16;

    /* Sanity check the offset */
    if (exif_check_mul_overflow(c, 12, buf_size - ofs, &dsize) ||
        exif_check_overflow(ofs + dsize, buf_size, 4)) {
        exif_log(md->log, EXIF_LOG_CODE_CORRUPT_DATA,
                 "ExifMnoteDataApple", "Short MakerNote");
        return;
    }

    exif_mnote_data_apple_free(md);
    if (c == 0) {
        return;
    }

    /* Reserve enough space for all the possible MakerNote tags */
    d->entries = exif_mem_alloc(md->mem, sizeof(MnoteAppleEntry) * c);
    if (!d->entries) {
        EXIF_LOG_NO_MEMORY(md->log, "ExifMnoteDataApple", sizeof(MnoteAppleEntry) * c);
        return;
    }
    memset(d->entries, 0, sizeof(MnoteAppleEntry) * c);

    for (i = 0; i < c; i++, ofs += 12) {
        if (exif_check_overflow(ofs, buf_size, 12)) {
            exif_log(md->log, EXIF_LOG_CODE_CORRUPT_DATA,
                     "ExifMnoteDataApple", "Short MakerNote");
            break;
        }
        memset(&d->entries[tcount], 0, sizeof(MnoteAppleEntry));
        d->entries[tcount].tag = exif_get_short(buf + ofs, d->order);
        d->entries[tcount].format = exif_get_short(buf + ofs + 2, d->order);
        d->entries[tcount].components = exif_get_long(buf + ofs + 4, d->order);
        d->entries[tcount].order = d->order;

        if (exif_check_mul_overflow(exif_format_get_size(d->entries[tcount].format),
                                    d->entries[tcount].components,
                                    buf_size, &dsize) ||
            dsize > 65536) {
            exif_log(md->log, EXIF_LOG_CODE_CORRUPT_DATA,
                     "ExifMnoteDataApple",
                     "Tag size overflow detected (components %lu vs size %u)",
                     (unsigned long)d->entries[tcount].components, buf_size);
            continue;
        }

        if (dsize > 0) {
            if (dsize > 4) {
                ExifLong rel_ofs = exif_get_long(buf + ofs + 8, d->order);
                if (exif_check_overflow(d->offset, buf_size, rel_ofs)) {
                    exif_log(md->log, EXIF_LOG_CODE_CORRUPT_DATA,
                             "ExifMnoteDataApple", "Tag data offset overflow");
                    continue;
                }
                dofs = (size_t)d->offset + (size_t)rel_ofs;
            } else {
                dofs = ofs + 8;
            }

            if (exif_check_overflow(dofs, buf_size, dsize)) {
                exif_log(md->log, EXIF_LOG_CODE_CORRUPT_DATA,
                         "ExifMnoteDataApple",
                         "Tag data past end of buffer (%lu + %lu > %u)",
                         (unsigned long)dofs, (unsigned long)dsize, buf_size);
                continue;
            }

            if (dsize > buf_size - copied_size) {
                exif_log(md->log, EXIF_LOG_CODE_CORRUPT_DATA,
                         "ExifMnoteDataApple",
                         "MakerNote data exceeds input size");
                break;
            }

            d->entries[tcount].data = exif_mem_alloc(md->mem, dsize);
            if (!d->entries[tcount].data) {
                EXIF_LOG_NO_MEMORY(md->log, "ExifMnoteDataApple", dsize);
                continue;
            }
            memcpy(d->entries[tcount].data, buf + dofs, dsize);
            d->entries[tcount].size = (unsigned int)dsize;
            copied_size += dsize;
        }

        ++tcount;
    }
    d->count = (unsigned int)tcount;

    return;
}

static void
exif_mnote_data_apple_set_offset(ExifMnoteData *md, unsigned int o) {
    /*printf("%s\n", __FUNCTION__);*/

    if (md) {
        ((ExifMnoteDataApple *) md)->offset = o;
    }

    return;
}

static void
exif_mnote_data_apple_set_byte_order(ExifMnoteData *md , ExifByteOrder o) {
    ExifMnoteDataApple *d = (ExifMnoteDataApple *) md;
    unsigned int i;

    /*printf("%s\n", __FUNCTION__);*/

    if (!d || d->order == o) {
        return;
    }

    for (i = 0; i < d->count; i++) {
        if (!d->entries[i].data)
            continue;
	if (d->entries[i].components && (d->entries[i].size/d->entries[i].components < exif_format_get_size (d->entries[i].format)))
		continue;
        exif_array_set_byte_order(d->entries[i].format, d->entries[i].data,
                                  d->entries[i].components, d->entries[i].order, o);
        d->entries[i].order = o;
    }
    d->order = o;

    return;
}

static unsigned int
exif_mnote_data_apple_count(ExifMnoteData *md){
    /*printf("%s\n", __FUNCTION__);*/

    return md ? ((ExifMnoteDataApple *) md)->count : 0;
}

static unsigned int
exif_mnote_data_apple_get_id(ExifMnoteData *md, unsigned int i) {
    ExifMnoteDataApple *d = (ExifMnoteDataApple *) md;

    if (!d || (d->count <= i)) {
        return 0;
    }

    return d->entries[i].tag;
}

static const char *
exif_mnote_data_apple_get_name(ExifMnoteData *md, unsigned int i) {
    ExifMnoteDataApple *d = (ExifMnoteDataApple *) md;

    if (!d || (d->count <= i)) {
        return NULL;
    }

    return mnote_apple_tag_get_name(d->entries[i].tag);
}

static const char *
exif_mnote_data_apple_get_title(ExifMnoteData *md, unsigned int i) {
    ExifMnoteDataApple *d = (ExifMnoteDataApple *) md;

    if (!d || (d->count <= i)) {
        return NULL;
    }

    return mnote_apple_tag_get_title(d->entries[i].tag);
}

static const char *
exif_mnote_data_apple_get_description(ExifMnoteData *md, unsigned int i) {
    ExifMnoteDataApple *d = (ExifMnoteDataApple *) md;

    if (!d || (d->count <= i)) {
        return NULL;
    }

    return mnote_apple_tag_get_description(d->entries[i].tag);
}

static char *
exif_mnote_data_apple_get_value(ExifMnoteData *md, unsigned int i, char *val, unsigned int maxlen) {
    ExifMnoteDataApple *d = (ExifMnoteDataApple *) md;

    if (!val || !d || (d->count <= i)) {
        return NULL;
    }

    return mnote_apple_entry_get_value(&d->entries[i], val, maxlen);
}

int
exif_mnote_data_apple_identify(const ExifData *ed, const ExifEntry *e) {
    (void) ed;

    if (e->size < strlen("Apple iOS")+1)
	return 0;

    return !memcmp((const char *) e->data, "Apple iOS", strlen("Apple iOS"));
}

ExifMnoteData *
exif_mnote_data_apple_new(ExifMem *mem) {
    ExifMnoteData *md;

    /*printf("%s\n", __FUNCTION__);*/

    if (!mem) {
        return NULL;
    }

    md = exif_mem_alloc(mem, sizeof(ExifMnoteDataApple));
    if (!md) {
        return NULL;
    }

    exif_mnote_data_construct(md, mem);

    md->methods.free = exif_mnote_data_apple_free;
    md->methods.load = exif_mnote_data_apple_load;
    md->methods.set_offset = exif_mnote_data_apple_set_offset;
    md->methods.set_byte_order = exif_mnote_data_apple_set_byte_order;
    md->methods.count = exif_mnote_data_apple_count;
    md->methods.get_id = exif_mnote_data_apple_get_id;
    md->methods.get_name = exif_mnote_data_apple_get_name;
    md->methods.get_title = exif_mnote_data_apple_get_title;
    md->methods.get_description = exif_mnote_data_apple_get_description;
    md->methods.get_value = exif_mnote_data_apple_get_value;

    return md;
}
