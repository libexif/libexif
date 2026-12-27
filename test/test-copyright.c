/** \file test-copyright.c
 * \brief Check that a Copyright tag without a NUL separator can be displayed.
 *
 * Copyright (C) 2026 Kaif Khan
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
#include "libexif/exif-entry.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The Copyright value is stored at this offset into the EXIF block */
#define DATA_OFFSET 38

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

/*! Build an EXIF block whose only IFD 0 entry is a Copyright tag holding the
 * \c len bytes at \c copyright. Returns the size of the block.
 */
static unsigned int build (unsigned char *b, const char *copyright,
			   unsigned int len)
{
	memset (b, 0, DATA_OFFSET);
	memcpy (b, "Exif\0\0", 6);
	b[6] = 'I';
	b[7] = 'I';
	put16 (b, 8, 42);
	put32 (b, 10, 8);		/* IFD 0 is at offset 8 */
	put16 (b, 14, 1);		/* IFD 0 holds one entry */
	put16 (b, 16, EXIF_TAG_COPYRIGHT);
	put16 (b, 18, EXIF_FORMAT_ASCII);
	put32 (b, 20, len);
	put32 (b, 24, DATA_OFFSET - 6);	/* offsets count from the TIFF header */
	put32 (b, 28, 0);		/* no IFD 1 */
	memcpy (b + DATA_OFFSET, copyright, len);
	return DATA_OFFSET + len;
}

static void check (const char *what, const char *copyright, unsigned int len,
		   const char *expected)
{
	unsigned char b[128];
	char v[128];
	ExifData *ed;
	ExifEntry *e;

	ed = exif_data_new_from_data (b, build (b, copyright, len));
	if (!ed) {
		fprintf (stderr, "Could not parse the %s block\n", what);
		exit (13);
	}
	e = exif_data_get_entry (ed, EXIF_TAG_COPYRIGHT);
	if (!e) {
		fprintf (stderr, "The %s block has no Copyright entry\n", what);
		exit (13);
	}
	if (e->size != len) {
		fprintf (stderr, "The %s Copyright entry is %u bytes instead of %u\n",
			 what, e->size, len);
		exit (13);
	}
	if (!exif_entry_get_value (e, v, sizeof (v))) {
		fprintf (stderr, "No value for the %s Copyright entry\n", what);
		exit (13);
	}
	if (strcmp (v, expected)) {
		fprintf (stderr, "The %s Copyright entry reads \"%s\" instead of "
			 "\"%s\"\n", what, v, expected);
		exit (13);
	}

	exif_data_unref (ed);
}

int main (void)
{
	/* A value with no NUL at all: there is no editor part to show */
	check ("unterminated", "abcdefgh", 8,
	       "abcdefgh (Photographer) - [None] (Editor)");

	/* The documented layout: photographer, NUL, editor */
	check ("separated", "abcd\0efg", 8,
	       "abcd (Photographer) - efg (Editor)");

	/* A NUL as the last byte leaves no editor bytes behind it */
	check ("terminated", "abcdefg\0", 8,
	       "abcdefg (Photographer) - [None] (Editor)");

	return 0;
}
