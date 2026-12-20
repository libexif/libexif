/** \file test-thumbnail-load.c
 * \brief Check that repeated thumbnail tags in an IFD only load the thumbnail
 * once after the IFD loop finishes, preserving last-seen offset/length.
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
#include "libexif/exif-mem.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned int thumb_alloc_count = 0;
static ExifLong thumb_alloc_threshold = 512;

static void *
count_alloc (ExifLong s)
{
	if (s >= thumb_alloc_threshold)
		thumb_alloc_count++;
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

/*! Repeated 0x0202 entries in IFD 1 followed by a final 0x0201 must allocate
 * the thumbnail only once and use the last-seen offset and length.
 */
static int
test_repeated_in_single_ifd (void)
{
	unsigned char buf[4096];
	unsigned char *t;
	unsigned int n_len_tags = 60;
	unsigned int n_entries = n_len_tags + 2;
	unsigned int ifd1_off = 20;
	unsigned int thumb1_off, thumb2_off;
	unsigned int thumb_len = 1000;
	unsigned int i, pos;
	ExifMem *mem;
	ExifData *ed;

	memset (buf, 0, sizeof (buf));
	memcpy (buf, "Exif\0\0", 6);
	t = buf + 6;
	t[0] = 'I';
	t[1] = 'I';
	put16 (t, 2, 42);
	put32 (t, 4, 8);			/* IFD 0 at offset 8 */

	/* IFD 0: 0 entries, next IFD = IFD 1 at offset 20 */
	put16 (t, 8, 0);
	put32 (t, 10, ifd1_off);

	/* IFD 1: 0x0201 -> thumb1, 60x 0x0202 -> 1000, final 0x0201 -> thumb2 */
	thumb1_off = ifd1_off + 2 + n_entries * 12 + 4;
	thumb2_off = thumb1_off + thumb_len;
	memset (t + thumb1_off, 0x11, thumb_len);
	memset (t + thumb2_off, 0x22, thumb_len);

	put16 (t, ifd1_off, n_entries);
	pos = ifd1_off + 2;
	put_entry (t, pos, EXIF_TAG_JPEG_INTERCHANGE_FORMAT,
		   EXIF_FORMAT_LONG, 1, thumb1_off);
	pos += 12;
	for (i = 0; i < n_len_tags; i++) {
		put_entry (t, pos, EXIF_TAG_JPEG_INTERCHANGE_FORMAT_LENGTH,
			   EXIF_FORMAT_LONG, 1, thumb_len);
		pos += 12;
	}
	put_entry (t, pos, EXIF_TAG_JPEG_INTERCHANGE_FORMAT,
		   EXIF_FORMAT_LONG, 1, thumb2_off);
	pos += 12;
	put32 (t, pos, 0);

	thumb_alloc_count = 0;
	thumb_alloc_threshold = 512;
	mem = exif_mem_new (count_alloc, count_realloc, count_free);
	if (!mem) {
		fprintf (stderr, "Out of memory\n");
		return 1;
	}
	ed = exif_data_new_mem (mem);
	if (!ed) {
		exif_mem_unref (mem);
		fprintf (stderr, "Out of memory\n");
		return 1;
	}

	exif_data_load_data (ed, buf, (unsigned int) (6 + thumb2_off + thumb_len));

	if (!ed->data || ed->size != thumb_len) {
		fprintf (stderr, "Expected %u-byte thumbnail, got %u\n",
			 thumb_len, ed->size);
		exif_data_unref (ed);
		exif_mem_unref (mem);
		return 1;
	}
	if (ed->data[0] != 0x22 || ed->data[thumb_len - 1] != 0x22) {
		fprintf (stderr, "Thumbnail does not match last-seen offset\n");
		exif_data_unref (ed);
		exif_mem_unref (mem);
		return 1;
	}
	if (thumb_alloc_count != 1) {
		fprintf (stderr, "Expected 1 thumbnail allocation, got %u\n",
			 thumb_alloc_count);
		exif_data_unref (ed);
		exif_mem_unref (mem);
		return 1;
	}

	exif_data_unref (ed);
	exif_mem_unref (mem);
	return 0;
}

/*! Length tag appearing before offset tag must still load the thumbnail once. */
static int
test_length_before_offset (void)
{
	unsigned char buf[1024];
	unsigned char *t;
	unsigned int thumb_off = 64;
	unsigned int thumb_len = 512;
	ExifMem *mem;
	ExifData *ed;

	memset (buf, 0, sizeof (buf));
	memcpy (buf, "Exif\0\0", 6);
	t = buf + 6;
	t[0] = 'I';
	t[1] = 'I';
	put16 (t, 2, 42);
	put32 (t, 4, 8);

	put16 (t, 8, 0);
	put32 (t, 10, 16);			/* IFD 1 at offset 16 */

	put16 (t, 16, 2);
	put_entry (t, 18, EXIF_TAG_JPEG_INTERCHANGE_FORMAT_LENGTH,
		   EXIF_FORMAT_LONG, 1, thumb_len);
	put_entry (t, 30, EXIF_TAG_JPEG_INTERCHANGE_FORMAT,
		   EXIF_FORMAT_LONG, 1, thumb_off);
	put32 (t, 42, 0);
	memset (t + thumb_off, 0x33, thumb_len);

	thumb_alloc_count = 0;
	thumb_alloc_threshold = 512;
	mem = exif_mem_new (count_alloc, count_realloc, count_free);
	if (!mem)
		return 1;
	ed = exif_data_new_mem (mem);
	if (!ed) {
		exif_mem_unref (mem);
		return 1;
	}

	exif_data_load_data (ed, buf, (unsigned int) (6 + thumb_off + thumb_len));

	if (!ed->data || ed->size != thumb_len || ed->data[0] != 0x33 ||
	    thumb_alloc_count != 1) {
		fprintf (stderr, "length-before-offset failed: size=%u allocs=%u\n",
			 ed->size, thumb_alloc_count);
		exif_data_unref (ed);
		exif_mem_unref (mem);
		return 1;
	}

	exif_data_unref (ed);
	exif_mem_unref (mem);
	return 0;
}

/*! Overlapping sub-IFD pointers pointing at the same repeated thumbnail table
 * must perform at most one thumbnail allocation per visited IFD.
 */
static int
test_overlapping_ifds (void)
{
	unsigned char buf[2048];
	unsigned char *t;
	unsigned int n_shared = 50;
	unsigned int n_ifd0 = n_shared + 4;
	unsigned int shared_off = 56;
	unsigned int thumb_len = 512;
	unsigned int i, pos;
	ExifMem *mem;
	ExifData *ed;

	memset (buf, 0, sizeof (buf));
	memcpy (buf, "Exif\0\0", 6);
	t = buf + 6;
	t[0] = 'I';
	t[1] = 'I';
	put16 (t, 2, 42);
	put32 (t, 4, 8);			/* IFD 0 at offset 8 */

	put16 (t, 8, n_ifd0);
	pos = 10;
	put_entry (t, pos, EXIF_TAG_EXIF_IFD_POINTER,
		   EXIF_FORMAT_LONG, 1, shared_off);
	pos += 12;
	put_entry (t, pos, EXIF_TAG_GPS_INFO_IFD_POINTER,
		   EXIF_FORMAT_LONG, 1, shared_off);
	pos += 12;
	put_entry (t, pos, EXIF_TAG_INTEROPERABILITY_IFD_POINTER,
		   EXIF_FORMAT_LONG, 1, shared_off);
	pos += 12;
	/* Unknown tag skipped in IFD 0; its upper 16 bits at offset 56 hold
	 * the entry count n_shared for the other 4 IFDs. */
	put_entry (t, pos, 0xffff, EXIF_FORMAT_LONG, 1, n_shared << 16);
	pos += 12;
	put_entry (t, pos, EXIF_TAG_JPEG_INTERCHANGE_FORMAT,
		   EXIF_FORMAT_LONG, 1, 10);
	pos += 12;
	for (i = 1; i < n_shared; i++) {
		put_entry (t, pos, EXIF_TAG_JPEG_INTERCHANGE_FORMAT_LENGTH,
			   EXIF_FORMAT_LONG, 1, thumb_len);
		pos += 12;
	}
	put32 (t, pos, shared_off);		/* IFD 1 -> shared_off */

	thumb_alloc_count = 0;
	thumb_alloc_threshold = 512;
	mem = exif_mem_new (count_alloc, count_realloc, count_free);
	if (!mem)
		return 1;
	ed = exif_data_new_mem (mem);
	if (!ed) {
		exif_mem_unref (mem);
		return 1;
	}

	exif_data_load_data (ed, buf, (unsigned int) sizeof (buf));

	if (!ed->data || ed->size != thumb_len) {
		fprintf (stderr, "overlapping IFDs: expected %u-byte thumbnail, got %u\n",
			 thumb_len, ed->size);
		exif_data_unref (ed);
		exif_mem_unref (mem);
		return 1;
	}
	if (thumb_alloc_count > 5) {
		fprintf (stderr, "overlapping IFDs: expected <= 5 thumbnail allocations, got %u\n",
			 thumb_alloc_count);
		exif_data_unref (ed);
		exif_mem_unref (mem);
		return 1;
	}

	exif_data_unref (ed);
	exif_mem_unref (mem);
	return 0;
}

int
main (void)
{
	if (test_repeated_in_single_ifd ())
		return 1;
	if (test_length_before_offset ())
		return 1;
	if (test_overlapping_ifds ())
		return 1;
	return 0;
}
