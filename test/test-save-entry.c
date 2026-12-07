/** \file test-save-entry.c
 * \brief Check that an entry whose data cannot be saved is still written out
 * fully initialized.
 *
 * Copyright (C) 2026 Kaif Khan <kaif@bugqore.com>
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

/* Bytes that realloc adds to a block are set to this value, so that any of
 * them which end up in the saved data unchanged can be recognized. */
#define POISON 0xa5

/* Each block is prefixed by its size, so realloc knows which bytes are new. */
#define HDR 16

static void *
poison_alloc (ExifLong s)
{
	unsigned char *p = calloc ((size_t) s + HDR, 1);

	if (!p)
		return NULL;
	memcpy (p, &s, sizeof (s));
	return p + HDR;
}

static void *
poison_realloc (void *d, ExifLong s)
{
	unsigned char *p = NULL;
	ExifLong old = 0;

	if (d) {
		p = (unsigned char *) d - HDR;
		memcpy (&old, p, sizeof (old));
	}
	p = realloc (p, (size_t) s + HDR);
	if (!p)
		return NULL;
	if (s > old)
		memset (p + HDR + old, POISON, s - old);
	memcpy (p, &s, sizeof (s));
	return p + HDR;
}

static void
poison_free (void *d)
{
	if (d)
		free ((unsigned char *) d - HDR);
}

static void put16 (unsigned char *b, unsigned int o, unsigned int v)
{
	b[o]     = (unsigned char) (v & 0xff);
	b[o + 1] = (unsigned char) ((v >> 8) & 0xff);
}

static void put32 (unsigned char *b, unsigned int o, unsigned int v)
{
	b[o]     = (unsigned char) (v & 0xff);
	b[o + 1] = (unsigned char) ((v >> 8) & 0xff);
	b[o + 2] = (unsigned char) ((v >> 16) & 0xff);
	b[o + 3] = (unsigned char) ((v >> 24) & 0xff);
}

static unsigned int get16 (const unsigned char *b, unsigned int o)
{
	return b[o] | (b[o + 1] << 8);
}

static unsigned int get32 (const unsigned char *b, unsigned int o)
{
	return b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) |
		((unsigned int) b[o + 3] << 24);
}

/* Largest APP1 payload a JPEG segment can carry (65535 minus the length). */
#define APP1_SIZE 65533
#define TIFF_SIZE (APP1_SIZE - 6)

/*! Build a JPEG whose APP1 segment is as large as possible and holds a Canon
 * MakerNote with a single entry. That entry refers to the whole TIFF block as
 * its data, which the Canon loader accepts. Saved again, the MakerNote is its
 * directory plus that data, slightly over the 64 KiB that
 * exif_data_save_data_entry() is willing to write.
 */
static unsigned char *
build (unsigned int *size)
{
	unsigned char *j, *b;

	*size = 4 + 2 + APP1_SIZE;
	j = calloc (*size, 1);
	if (!j)
		return NULL;
	j[0] = 0xff; j[1] = 0xd8;		/* SOI */
	j[2] = 0xff; j[3] = 0xe1;		/* APP1 */
	j[4] = ((APP1_SIZE + 2) >> 8) & 0xff;
	j[5] = (APP1_SIZE + 2) & 0xff;

	b = j + 6;
	memcpy (b, "Exif\0\0", 6);
	b += 6;					/* offsets below are TIFF offsets */
	b[0] = 'I';
	b[1] = 'I';
	put16 (b, 2, 42);
	put32 (b, 4, 8);			/* IFD 0 */

	put16 (b, 8, 2);
	put16 (b, 10, EXIF_TAG_MAKE);
	put16 (b, 12, EXIF_FORMAT_ASCII);
	put32 (b, 14, 6);
	put32 (b, 18, 38);
	put16 (b, 22, EXIF_TAG_EXIF_IFD_POINTER);
	put16 (b, 24, EXIF_FORMAT_LONG);
	put32 (b, 26, 1);
	put32 (b, 30, 44);
	put32 (b, 34, 0);
	memcpy (b + 38, "Canon", 6);

	put16 (b, 44, 1);			/* EXIF IFD */
	put16 (b, 46, EXIF_TAG_MAKER_NOTE);
	put16 (b, 48, EXIF_FORMAT_UNDEFINED);
	put32 (b, 50, 18);
	put32 (b, 54, 62);
	put32 (b, 58, 0);

	put16 (b, 62, 1);			/* Canon MakerNote */
	put16 (b, 64, 0x00f0);
	put16 (b, 66, EXIF_FORMAT_UNDEFINED);
	put32 (b, 68, TIFF_SIZE);
	put32 (b, 72, 0);
	put32 (b, 76, 0);

	return j;
}

/*! Return the offset of the 12 byte directory entry for \c tag in the IFD at
 * TIFF offset \c ifd, or 0 if there is none. */
static unsigned int
find_tag (const unsigned char *t, unsigned int ts, unsigned int ifd,
	  unsigned int tag)
{
	unsigned int n, i, o;

	if (ifd + 2 > ts)
		return 0;
	n = get16 (t, ifd);
	for (i = 0; i < n; i++) {
		o = ifd + 2 + i * 12;
		if (o + 12 > ts)
			return 0;
		if (get16 (t, o) == tag)
			return o;
	}
	return 0;
}

int
main (void)
{
	ExifMem *mem;
	ExifData *ed;
	unsigned char *jpeg, *d = NULL, *t;
	unsigned int jsize, ds = 0, ts, o, comps, value;
	int ret = 0;

	mem = exif_mem_new (poison_alloc, poison_realloc, poison_free);
	jpeg = build (&jsize);
	if (!mem || !jpeg) {
		fprintf (stderr, "Out of memory\n");
		exit (1);
	}

	ed = exif_data_new_mem (mem);
	if (!ed) {
		fprintf (stderr, "Out of memory\n");
		exit (1);
	}
	exif_data_load_data (ed, jpeg, jsize);
	if (!exif_data_get_mnote_data (ed)) {
		fprintf (stderr, "MakerNote was not recognized as Canon\n");
		exit (1);
	}

	exif_data_save_data (ed, &d, &ds);
	if (!d || ds < 14) {
		fprintf (stderr, "Saving failed\n");
		exit (1);
	}
	t = d + 6;
	ts = ds - 6;

	o = find_tag (t, ts, get32 (t, 4), EXIF_TAG_EXIF_IFD_POINTER);
	if (o)
		o = find_tag (t, ts, get32 (t, o + 8), EXIF_TAG_MAKER_NOTE);
	if (!o) {
		fprintf (stderr, "MakerNote entry missing from saved data\n");
		exit (1);
	}

	comps = get32 (t, o + 4);
	value = get32 (t, o + 8);
	printf ("Saved MakerNote entry: %u component(s), offset 0x%08x\n",
		comps, value);
	if (value == 0xa5a5a5a5U) {
		fprintf (stderr, "MakerNote offset field was never written\n");
		ret = 13;
	}
	if (comps > 65536) {
		fprintf (stderr, "MakerNote entry claims %u component(s) but "
			 "its data was not saved\n", comps);
		ret = 13;
	}

	exif_mem_free (mem, d);
	exif_data_unref (ed);
	exif_mem_unref (mem);
	free (jpeg);
	return ret;
}
