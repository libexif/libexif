/** \file test-entry-alloc-limit.c
 * \brief Check that aggregate out-of-line entry allocations are bounded
 * relative to the EXIF input size, while valid shared offsets still load.
 *
 * Copyright (C) 2026 Zheng Yu <dataisland@outlook.com>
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
#include "libexif/exif-log.h"
#include "libexif/exif-mem.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t payload_alloc_bytes = 0;
static ExifLong payload_alloc_threshold = 1024;
static unsigned int corrupt_log_count = 0;

static void *
count_alloc (ExifLong s)
{
	if (s >= payload_alloc_threshold)
		payload_alloc_bytes += (size_t) s;
	return calloc (1, (size_t) s);
}

static void *
count_realloc (void *d, ExifLong s)
{
	return realloc (d, (size_t) s);
}

static void
count_free (void *d)
{
	free (d);
}

static void
log_cb (ExifLog *log, ExifLogCode code, const char *domain,
	const char *format, va_list args, void *data)
{
	(void) log;
	(void) domain;
	(void) format;
	(void) args;
	(void) data;
	if (code == EXIF_LOG_CODE_CORRUPT_DATA)
		corrupt_log_count++;
}

static void
put16 (unsigned char *b, unsigned int o, unsigned int v)
{
	b[o]     = (unsigned char) (v & 0xff);
	b[o + 1] = (unsigned char) ((v >> 8) & 0xff);
}

static void
put32 (unsigned char *b, unsigned int o, unsigned int v)
{
	b[o]     = (unsigned char) (v & 0xff);
	b[o + 1] = (unsigned char) ((v >> 8) & 0xff);
	b[o + 2] = (unsigned char) ((v >> 16) & 0xff);
	b[o + 3] = (unsigned char) ((v >> 24) & 0xff);
}

static void
put_entry (unsigned char *b, unsigned int o, unsigned int tag,
	   unsigned int fmt, unsigned int count, unsigned int val)
{
	put16 (b, o, tag);
	put16 (b, o + 2, fmt);
	put32 (b, o + 4, count);
	put32 (b, o + 8, val);
}

/*! Many distinct known IFD0 tags all pointing to the same 2048-byte slice of
 * a 4096-byte EXIF block must be capped at 2 * tiff_size bytes copied.
 */
static int
test_overlapping_known_tags (void)
{
	static const unsigned int tags[] = {
		0x010e, 0x010f, 0x0110, 0x0112, 0x011a, 0x011b, 0x0128,
		0x0131, 0x0132, 0x013b, 0x013e, 0x013f, 0x0211, 0x0213,
		0x0214, 0x8298, 0x9c9b, 0x9c9c, 0x9c9d, 0x9c9e
	};
	unsigned char buf[4096];
	unsigned char *t;
	unsigned int n_tags = (unsigned int) (sizeof (tags) / sizeof (tags[0]));
	unsigned int tiff_size = (unsigned int) sizeof (buf) - 6;
	unsigned int i, pos;
	ExifMem *mem;
	ExifLog *log;
	ExifData *ed;

	memset (buf, 0x41, sizeof (buf));
	memcpy (buf, "Exif\0\0", 6);
	t = buf + 6;
	t[0] = 'I';
	t[1] = 'I';
	put16 (t, 2, 42);
	put32 (t, 4, 8);			/* IFD 0 at offset 8 */

	put16 (t, 8, n_tags);
	pos = 10;
	for (i = 0; i < n_tags; i++) {
		/* 256 RATIONALs = 2048 bytes each, all starting at offset 0 */
		put_entry (t, pos, tags[i], EXIF_FORMAT_RATIONAL, 256, 0);
		pos += 12;
	}
	put32 (t, pos, 0);

	payload_alloc_bytes = 0;
	payload_alloc_threshold = 1024;
	corrupt_log_count = 0;

	mem = exif_mem_new (count_alloc, count_realloc, count_free);
	log = exif_log_new_mem (mem);
	if (!mem || !log) {
		exif_log_unref (log);
		exif_mem_unref (mem);
		return 1;
	}
	exif_log_set_func (log, log_cb, NULL);

	ed = exif_data_new_mem (mem);
	if (!ed) {
		exif_log_unref (log);
		exif_mem_unref (mem);
		return 1;
	}
	exif_data_log (ed, log);
	exif_data_load_data (ed, buf, (unsigned int) sizeof (buf));

	if (payload_alloc_bytes > (size_t) tiff_size * 2) {
		fprintf (stderr, "known tags: allocated %lu bytes (limit %lu)\n",
			 (unsigned long) payload_alloc_bytes,
			 (unsigned long) ((size_t) tiff_size * 2));
		exif_data_unref (ed);
		exif_log_unref (log);
		exif_mem_unref (mem);
		return 1;
	}
	if (corrupt_log_count == 0) {
		fprintf (stderr, "known tags: expected CORRUPT_DATA log when limit hit\n");
		exif_data_unref (ed);
		exif_log_unref (log);
		exif_mem_unref (mem);
		return 1;
	}

	exif_data_unref (ed);
	exif_log_unref (log);
	exif_mem_unref (mem);
	return 0;
}

/*! With IGNORE_UNKNOWN_TAGS cleared, 100 distinct unknown tags aliasing the
 * same 2048-byte slice must also stay within 2 * tiff_size.
 */
static int
test_overlapping_unknown_tags (void)
{
	unsigned char buf[4096];
	unsigned char *t;
	unsigned int n_tags = 100;
	unsigned int tiff_size = (unsigned int) sizeof (buf) - 6;
	unsigned int i, pos;
	ExifMem *mem;
	ExifData *ed;

	memset (buf, 0x42, sizeof (buf));
	memcpy (buf, "Exif\0\0", 6);
	t = buf + 6;
	t[0] = 'I';
	t[1] = 'I';
	put16 (t, 2, 42);
	put32 (t, 4, 8);

	put16 (t, 8, n_tags);
	pos = 10;
	for (i = 0; i < n_tags; i++) {
		put_entry (t, pos, 0xf000 + i, EXIF_FORMAT_UNDEFINED, 2048, 0);
		pos += 12;
	}
	put32 (t, pos, 0);

	payload_alloc_bytes = 0;
	payload_alloc_threshold = 1024;

	mem = exif_mem_new (count_alloc, count_realloc, count_free);
	if (!mem)
		return 1;
	ed = exif_data_new_mem (mem);
	if (!ed) {
		exif_mem_unref (mem);
		return 1;
	}
	exif_data_unset_option (ed, EXIF_DATA_OPTION_IGNORE_UNKNOWN_TAGS);
	exif_data_load_data (ed, buf, (unsigned int) sizeof (buf));

	if (payload_alloc_bytes > (size_t) tiff_size * 2) {
		fprintf (stderr, "unknown tags: allocated %lu bytes (limit %lu)\n",
			 (unsigned long) payload_alloc_bytes,
			 (unsigned long) ((size_t) tiff_size * 2));
		exif_data_unref (ed);
		exif_mem_unref (mem);
		return 1;
	}

	exif_data_unref (ed);
	exif_mem_unref (mem);
	return 0;
}

/*! Legitimate files that share a timestamp string across tags (and reload
 * into the same ExifData instance) must continue to load every tag intact.
 */
static int
test_shared_valid_tags_and_reload (void)
{
	unsigned char buf[256];
	unsigned char *t;
	unsigned int date_off = 80;
	unsigned int make_off = 104;
	const char *date_str = "2026:12:20 00:00:00";
	const char *make_str = "ExampleCamera";
	ExifData *ed;
	ExifEntry *e;
	int pass;

	memset (buf, 0, sizeof (buf));
	memcpy (buf, "Exif\0\0", 6);
	t = buf + 6;
	t[0] = 'I';
	t[1] = 'I';
	put16 (t, 2, 42);
	put32 (t, 4, 8);			/* IFD 0 at offset 8 */

	/* IFD 0: Make, DateTime (shared), Orientation (inline), EXIF ptr */
	put16 (t, 8, 4);
	put_entry (t, 10, EXIF_TAG_MAKE, EXIF_FORMAT_ASCII, 14, make_off);
	put_entry (t, 22, EXIF_TAG_DATE_TIME, EXIF_FORMAT_ASCII, 20, date_off);
	put_entry (t, 34, EXIF_TAG_ORIENTATION, EXIF_FORMAT_SHORT, 1, 6);
	put_entry (t, 46, EXIF_TAG_EXIF_IFD_POINTER, EXIF_FORMAT_LONG, 1, 62);
	put32 (t, 58, 0);

	/* EXIF IFD at offset 62: DateTimeOriginal sharing date_off */
	put16 (t, 62, 1);
	put_entry (t, 64, EXIF_TAG_DATE_TIME_ORIGINAL, EXIF_FORMAT_ASCII, 20, date_off);
	put32 (t, 76, 0);

	memcpy (t + date_off, date_str, 20);
	memcpy (t + make_off, make_str, 14);

	ed = exif_data_new ();
	if (!ed)
		return 1;

	/* Load twice into the same ExifData to verify copied_size resets */
	for (pass = 0; pass < 2; pass++) {
		exif_data_load_data (ed, buf, 128);
		e = exif_content_get_entry (ed->ifd[EXIF_IFD_0], EXIF_TAG_MAKE);
		if (!e || e->size != 14 || memcmp (e->data, make_str, 14) != 0) {
			fprintf (stderr, "pass %d: Make entry missing or corrupted\n", pass);
			exif_data_unref (ed);
			return 1;
		}
		e = exif_content_get_entry (ed->ifd[EXIF_IFD_0], EXIF_TAG_DATE_TIME);
		if (!e || e->size != 20 || memcmp (e->data, date_str, 20) != 0) {
			fprintf (stderr, "pass %d: DateTime entry missing or corrupted\n", pass);
			exif_data_unref (ed);
			return 1;
		}
		e = exif_content_get_entry (ed->ifd[EXIF_IFD_EXIF],
					    EXIF_TAG_DATE_TIME_ORIGINAL);
		if (!e || e->size != 20 || memcmp (e->data, date_str, 20) != 0) {
			fprintf (stderr, "pass %d: DateTimeOriginal entry missing or corrupted\n", pass);
			exif_data_unref (ed);
			return 1;
		}
	}

	exif_data_unref (ed);
	return 0;
}

int
main (void)
{
	if (test_overlapping_known_tags ())
		return 1;
	if (test_overlapping_unknown_tags ())
		return 1;
	if (test_shared_valid_tags_and_reload ())
		return 1;
	return 0;
}
