/** \file test-mnote-save.c
 * \brief Check that writing out a MakerNote leaves its ExifEntry usable.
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
#include "libexif/exif-entry.h"
#include "libexif/exif-system.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int broken;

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

static void check_entry (ExifEntry *e, void *UNUSED(data))
{
	if (e->tag != EXIF_TAG_MAKER_NOTE)
		return;
	if (e->size && !e->data) {
		fprintf (stderr, "MakerNote entry claims %u byte(s) but has no data\n",
			 e->size);
		broken = 1;
	}
}

static void check_content (ExifContent *c, void *data)
{
	exif_content_foreach_entry (c, check_entry, data);
}

/*! Build an EXIF block whose only EXIF IFD entry is a MakerNote of \c comps
 * BYTE components holding \c payload. The block is \c total bytes long, which
 * is too short for the MakerNote loader to read the header it needs, so the
 * loader gives up before recording which variant it is dealing with.
 */
static void build (unsigned char *b, unsigned int comps, const char *payload,
		   unsigned int plen, unsigned int total)
{
	memset (b, 0, total);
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
	put16 (b, 36, EXIF_FORMAT_BYTE);
	put32 (b, 38, comps);
	if (comps <= 4) {
		memcpy (b + 42, payload, plen);
	} else {
		put32 (b, 42, total - plen - 6);
		memcpy (b + total - plen, payload, plen);
	}
}

static void save_and_check (const char *what, const unsigned char *b,
			    unsigned int len)
{
	ExifData *ed;
	ExifEntry *e;
	unsigned char *out = NULL;
	unsigned int outlen = 0;
	char v[256];

	ed = exif_data_new_from_data (b, len);
	if (!ed) {
		fprintf (stderr, "Could not parse the %s block\n", what);
		exit (13);
	}
	if (!exif_data_get_mnote_data (ed)) {
		fprintf (stderr, "The %s MakerNote was not recognized\n", what);
		exit (13);
	}

	exif_data_save_data (ed, &out, &outlen);
	free (out);

	exif_data_foreach_content (ed, check_content, NULL);
	if (broken) {
		fprintf (stderr, "Inconsistent MakerNote entry after saving %s\n",
			 what);
		exit (13);
	}

	/* Reading the entry back must not follow a NULL data pointer */
	e = exif_content_get_entry (ed->ifd[EXIF_IFD_EXIF], EXIF_TAG_MAKER_NOTE);
	if (e)
		exif_entry_get_value (e, v, sizeof (v));

	exif_data_unref (ed);
}

int main (void)
{
	unsigned char b[64];

	/* Pentax v1 is recognized from the 0x00 0x1b signature alone */
	build (b, 2, "\x00\x1b", 2, 46);
	save_and_check ("Pentax", b, 46);

	/* Olympus v1 is recognized from its "OLYMP" header */
	build (b, 8, "OLYMP\x00\x01\x00", 8, 54);
	save_and_check ("Olympus", b, 54);

	return 0;
}
