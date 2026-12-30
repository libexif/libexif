/** \file test-entry-nomem.c
 * \brief Check that a UserComment which cannot be grown is not leaked.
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

/* Bytes of UserComment data, chosen so that the size exif_entry_fix() grows
 * the entry to is not a size anything else in the library asks for. */
#define COMMENT 7

/* Blocks handed out by the allocator below and not yet given back. */
static long live;

/* Set while the one reallocation that grows the UserComment must fail. */
static int no_mem;

static void *
counting_alloc (ExifLong s)
{
	void *p = calloc ((size_t) s, 1);

	if (p)
		live++;
	return p;
}

static void *
counting_realloc (void *d, ExifLong s)
{
	void *p;

	if (no_mem && s == 8 + COMMENT)
		return NULL;
	p = realloc (d, (size_t) s);
	if (p && !d)
		live++;
	return p;
}

static void
counting_free (void *d)
{
	if (d)
		live--;
	free (d);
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

/*! Build EXIF data holding a single UserComment shorter than the 8 byte
 * character code that the specification requires, which is what makes
 * exif_entry_fix() reallocate it. */
static unsigned int
build (unsigned char *d, unsigned int ds)
{
	unsigned char *b;

	memset (d, 0, ds);
	memcpy (d, "Exif\0\0", 6);
	b = d + 6;				/* offsets below are TIFF offsets */
	b[0] = 'I';
	b[1] = 'I';
	put16 (b, 2, 42);
	put32 (b, 4, 8);			/* IFD 0 */

	put16 (b, 8, 1);
	put16 (b, 10, EXIF_TAG_EXIF_IFD_POINTER);
	put16 (b, 12, EXIF_FORMAT_LONG);
	put32 (b, 14, 1);
	put32 (b, 18, 26);
	put32 (b, 22, 0);

	put16 (b, 26, 1);			/* EXIF IFD */
	put16 (b, 28, EXIF_TAG_USER_COMMENT);
	put16 (b, 30, EXIF_FORMAT_UNDEFINED);
	put32 (b, 32, COMMENT);
	put32 (b, 36, 44);
	put32 (b, 40, 0);
	memcpy (b + 44, "ASCII\0\0", COMMENT);

	return 6 + 44 + COMMENT;
}

int
main (void)
{
	unsigned char d[128];
	unsigned int ds;
	ExifMem *mem;
	ExifData *ed;
	ExifEntry *e;

	ds = build (d, sizeof (d));

	mem = exif_mem_new (counting_alloc, counting_realloc, counting_free);
	if (!mem) {
		fprintf (stderr, "Out of memory\n");
		exit (1);
	}
	ed = exif_data_new_mem (mem);
	exif_mem_unref (mem);
	if (!ed) {
		fprintf (stderr, "Out of memory\n");
		exit (1);
	}

	/* Fix the data by hand so that the failing reallocation can be aimed
	 * at the UserComment. */
	exif_data_unset_option (ed, EXIF_DATA_OPTION_FOLLOW_SPECIFICATION);
	exif_data_load_data (ed, d, ds);

	e = exif_content_get_entry (ed->ifd[EXIF_IFD_EXIF],
				    EXIF_TAG_USER_COMMENT);
	if (!e || e->size != COMMENT) {
		fprintf (stderr, "UserComment was not loaded\n");
		exit (1);
	}

	printf ("Fixing a %u byte UserComment without memory to grow it...\n",
		e->size);
	no_mem = 1;
	exif_data_fix (ed);
	no_mem = 0;

	exif_data_unref (ed);

	printf ("Blocks still allocated: %ld\n", live);
	if (live != 0) {
		fprintf (stderr, "UserComment data was leaked\n");
		return 1;
	}
	return 0;
}
