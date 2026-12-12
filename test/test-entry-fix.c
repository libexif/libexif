/* test-entry-fix.c
 *
 * Checks that exif_entry_fix() leaves an entry whose format it has corrected
 * in a state that the rest of the library accepts, i.e. that the entry size
 * still matches the number of components times the size of the format.
 *
 * Copyright 2026 Kaif Khan <kaif@bugqore.com>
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

#include <libexif/exif-data.h>
#include <libexif/exif-entry.h>
#include <libexif/exif-utils.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A UserComment holding the 8 byte character code plus the comment itself,
 * stored with a format that is against specification. */
static const char user_comment[] = "ASCII\0\0\0abcd";

int
main (void)
{
	ExifData *data;
	ExifEntry *e;
	ExifMem *mem;
	char v[1024];
	unsigned int size = sizeof (user_comment) - 1;

	data = exif_data_new ();
	if (!data) {
		fprintf (stderr, "Error running exif_data_new()\n");
		exit (13);
	}

	mem = exif_mem_new_default ();
	if (!mem) {
		fprintf (stderr, "Out of memory\n");
		exit (13);
	}

	e = exif_entry_new_mem (mem);
	if (!e) {
		fprintf (stderr, "Out of memory\n");
		exit (13);
	}
	exif_content_add_entry (data->ifd[EXIF_IFD_EXIF], e);
	exif_entry_initialize (e, EXIF_TAG_USER_COMMENT);

	e->format = EXIF_FORMAT_SHORT;
	e->size = size;
	e->components = size / exif_format_get_size (EXIF_FORMAT_SHORT);
	e->data = exif_mem_alloc (mem, e->size);
	if (!e->data) {
		fprintf (stderr, "Out of memory\n");
		exit (13);
	}
	memcpy (e->data, user_comment, e->size);

	exif_entry_fix (e);

	if (e->format != EXIF_FORMAT_UNDEFINED) {
		fprintf (stderr, "Format was not corrected to 'undefined'\n");
		exit (1);
	}
	if (e->size != e->components * exif_format_get_size (e->format)) {
		fprintf (stderr, "Entry of %u byte(s) claims %lu component(s) "
			 "of format '%s'\n", e->size, e->components,
			 exif_format_get_name (e->format));
		exit (1);
	}

	exif_entry_get_value (e, v, sizeof (v));
	printf ("UserComment: '%s'\n", v);
	if (strcmp (v, "abcd")) {
		fprintf (stderr, "Expected 'abcd'\n");
		exit (1);
	}

	exif_content_remove_entry (data->ifd[EXIF_IFD_EXIF], e);
	exif_entry_unref (e);
	exif_mem_unref (mem);
	exif_data_unref (data);

	return 0;
}
