/** \file test-mnote-empty.c
 * \brief Check that MakerNote entries without any data can be displayed.
 *
 * Copyright (C) 2026 Hikmetullah Çevik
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
#include "libexif/exif-mnote-data.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The MakerNote starts at this offset into the EXIF block built below */
#define MNOTE_OFFSET 50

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

/*! Build an EXIF block whose only EXIF IFD entry is a MakerNote of \c mlen
 * bytes, placed at #MNOTE_OFFSET. Returns the size of the block.
 */
static unsigned int build (unsigned char *b, const unsigned char *mnote,
			   unsigned int mlen)
{
	memset (b, 0, MNOTE_OFFSET);
	memcpy (b, "Exif\0\0", 6);
	b[6] = 'I';
	b[7] = 'I';
	put16 (b, 8, 42);
	put32 (b, 10, 8);			/* IFD 0 is at offset 8 */
	put16 (b, 14, 1);			/* IFD 0 holds one entry */
	put16 (b, 16, EXIF_TAG_EXIF_IFD_POINTER);
	put16 (b, 18, EXIF_FORMAT_LONG);
	put32 (b, 20, 1);
	put32 (b, 24, 26);			/* the EXIF IFD is at offset 26 */
	put32 (b, 28, 0);			/* no IFD 1 */
	put16 (b, 32, 1);			/* the EXIF IFD holds one entry */
	put16 (b, 34, EXIF_TAG_MAKER_NOTE);
	put16 (b, 36, EXIF_FORMAT_UNDEFINED);
	put32 (b, 38, mlen);
	put32 (b, 42, MNOTE_OFFSET - 6);	/* offsets count from the TIFF header */
	put32 (b, 46, 0);			/* no next IFD */
	memcpy (b + MNOTE_OFFSET, mnote, mlen);
	return MNOTE_OFFSET + mlen;
}

/*! Write an IFD of \c n entries at \c o, each with tag \c tags[i], format
 * ASCII and 0 components. Returns the offset just past the IFD.
 */
static unsigned int put_ifd (unsigned char *b, unsigned int o,
			     const unsigned int *tags, unsigned int n)
{
	unsigned int i;

	put16 (b, o, n);
	o += 2;
	for (i = 0; i < n; i++, o += 12) {
		put16 (b, o, tags[i]);
		put16 (b, o + 2, EXIF_FORMAT_ASCII);
		put32 (b, o + 4, 0);
		put32 (b, o + 8, 0);
	}
	put32 (b, o, 0);
	return o + 4;
}

static void check (const char *what, const unsigned char *mnote,
		   unsigned int mlen, unsigned int count)
{
	unsigned char b[256];
	unsigned int len, i;
	ExifData *ed;
	ExifMnoteData *md;
	char v[64];

	len = build (b, mnote, mlen);
	ed = exif_data_new_from_data (b, len);
	if (!ed) {
		fprintf (stderr, "Could not parse the %s block\n", what);
		exit (13);
	}
	md = exif_data_get_mnote_data (ed);
	if (!md) {
		fprintf (stderr, "The %s MakerNote was not recognized\n", what);
		exit (13);
	}
	if (exif_mnote_data_count (md) != count) {
		fprintf (stderr, "The %s MakerNote has %u entries instead of %u\n",
			 what, exif_mnote_data_count (md), count);
		exit (13);
	}

	/* An ASCII entry with 0 components has no data to copy from */
	for (i = 0; i < count; i++) {
		memset (v, 'x', sizeof (v));
		if (exif_mnote_data_get_value (md, i, v, sizeof (v)) != v ||
		    v[0] != '\0') {
			fprintf (stderr, "Unexpected value for entry %u of the %s "
				 "MakerNote\n", i, what);
			exit (13);
		}
	}

	exif_data_unref (ed);
}

int main (void)
{
	unsigned char m[128];
	unsigned int o;

	/* Fuji: an unknown tag and the serial number, both in the default
	 * branch of the value formatter */
	{
		const unsigned int tags[] = { 0x0010, 0x7fff };
		memset (m, 0, sizeof (m));
		memcpy (m, "FUJIFILM", 8);
		put32 (m, 8, 12);
		o = put_ifd (m, 12, tags, 2);
		check ("Fuji", m, o, 2);
	}

	/* Olympus v1: the second serial number and an unknown tag */
	{
		const unsigned int tags[] = { 0x101a, 0x7fff };
		memset (m, 0, sizeof (m));
		memcpy (m, "OLYMP\0\1\0", 8);
		o = put_ifd (m, 8, tags, 2);
		check ("Olympus", m, o, 2);
	}

	/* Nikon v2: the quality, which is an ASCII tag */
	{
		const unsigned int tags[] = { 0x0004 };
		memset (m, 0, sizeof (m));
		memcpy (m, "Nikon\0\2\0\0\0II", 12);
		put16 (m, 12, 42);
		put32 (m, 14, 8);
		o = put_ifd (m, 18, tags, 1);
		check ("Nikon", m, o, 1);
	}

	/* Pentax v3: an unknown tag, in the default branch */
	{
		const unsigned int tags[] = { 0x0fff };
		memset (m, 0, sizeof (m));
		memcpy (m, "AOC\0II", 6);
		o = put_ifd (m, 6, tags, 1);
		check ("Pentax", m, o, 1);
	}

	return 0;
}
