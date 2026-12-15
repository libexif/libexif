/** \file test-mnote-pentax-v1-order.c
 * \brief Check that a Pentax v1 MakerNote survives a byte order change.
 *
 * A Pentax v1 MakerNote has no header and is only recognized by its
 * entry count of 0x001b stored in Motorola byte order. Build EXIF data
 * with such a MakerNote, save it in Intel byte order and check that the
 * MakerNote is still recognized with the same values when loaded again.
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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N_ENTRIES 0x1b
#define MNOTE_OFS 58	/* offset of the MakerNote in the TIFF data */
#define MNOTE_SIZE (2 + N_ENTRIES * 12 + 4)
#define TOTAL (6 + MNOTE_OFS + MNOTE_SIZE)

static void put16 (unsigned char *b, unsigned int o, unsigned int v)
{
	b[o]     = (unsigned char) ((v >> 8) & 0xff);
	b[o + 1] = (unsigned char) (v & 0xff);
}

static void put32 (unsigned char *b, unsigned int o, unsigned int v)
{
	put16 (b, o, (v >> 16) & 0xffff);
	put16 (b, o + 2, v & 0xffff);
}

/*! Build Motorola EXIF data with Make "PENTAX" and a Pentax v1 MakerNote
 * of N_ENTRIES SHORT entries.
 */
static void build (unsigned char *b)
{
	unsigned char *t = b + 6;
	unsigned int i, o;

	memset (b, 0, TOTAL);
	memcpy (b, "Exif\0\0", 6);
	t[0] = 'M';
	t[1] = 'M';
	put16 (t, 2, 42);
	put32 (t, 4, 8);		/* IFD 0 is at offset 8 */
	put16 (t, 8, 2);		/* IFD 0 holds two entries */
	put16 (t, 10, EXIF_TAG_MAKE);
	put16 (t, 12, EXIF_FORMAT_ASCII);
	put32 (t, 14, 7);
	put32 (t, 18, 38);		/* "PENTAX" is at offset 38 */
	put16 (t, 22, EXIF_TAG_EXIF_IFD_POINTER);
	put16 (t, 24, EXIF_FORMAT_LONG);
	put32 (t, 26, 1);
	put32 (t, 30, 40);		/* the EXIF IFD is at offset 40 */
	put32 (t, 34, 0);		/* no IFD 1 */
	memcpy (t + 38, "PENTAX", 6);	/* NUL from memset */
	put16 (t, 40, 1);		/* the EXIF IFD holds one entry */
	put16 (t, 42, EXIF_TAG_MAKER_NOTE);
	put16 (t, 44, EXIF_FORMAT_UNDEFINED);
	put32 (t, 46, MNOTE_SIZE);
	put32 (t, 50, MNOTE_OFS);
	put32 (t, 54, 0);		/* no next IFD */

	put16 (t, MNOTE_OFS, N_ENTRIES);
	for (i = 0; i < N_ENTRIES; i++) {
		o = MNOTE_OFS + 2 + i * 12;
		put16 (t, o, i + 1);
		put16 (t, o + 2, EXIF_FORMAT_SHORT);
		put32 (t, o + 4, 1);
		put16 (t, o + 8, 0x0100 + i);
	}
}

static unsigned int dump (ExifData *d, char v[N_ENTRIES][64])
{
	ExifMnoteData *md = exif_data_get_mnote_data (d);
	unsigned int i, c;

	if (!md)
		return 0;
	c = exif_mnote_data_count (md);
	for (i = 0; (i < c) && (i < N_ENTRIES); i++)
		if (!exif_mnote_data_get_value (md, i, v[i], sizeof (v[i])))
			strcpy (v[i], "(null)");
	return c;
}

int main (void)
{
	static unsigned char b[TOTAL];
	static char before[N_ENTRIES][64], after[N_ENTRIES][64];
	unsigned char *out = NULL;
	unsigned int outlen = 0, c, i;
	ExifData *ed;

	build (b);

	ed = exif_data_new_from_data (b, TOTAL);
	if (!ed) {
		fprintf (stderr, "Could not parse the EXIF block\n");
		return 1;
	}
	c = dump (ed, before);
	if (c != N_ENTRIES) {
		fprintf (stderr, "Pentax v1 MakerNote not loaded (%u entries)\n", c);
		return 1;
	}

	exif_data_set_byte_order (ed, EXIF_BYTE_ORDER_INTEL);
	exif_data_save_data (ed, &out, &outlen);
	exif_data_unref (ed);
	if (!out) {
		fprintf (stderr, "Could not save the EXIF data\n");
		return 1;
	}

	ed = exif_data_new_from_data (out, outlen);
	free (out);
	if (!ed) {
		fprintf (stderr, "Could not parse the saved EXIF data\n");
		return 1;
	}
	c = dump (ed, after);
	exif_data_unref (ed);
	if (c != N_ENTRIES) {
		fprintf (stderr, "Pentax v1 MakerNote lost after saving in Intel "
			 "byte order (%u entries)\n", c);
		return 1;
	}
	for (i = 0; i < N_ENTRIES; i++) {
		if (strcmp (before[i], after[i])) {
			fprintf (stderr, "Entry %u changed: '%s' -> '%s'\n",
				 i, before[i], after[i]);
			return 1;
		}
	}
	return 0;
}
