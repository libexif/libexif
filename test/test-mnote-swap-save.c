/** \file test-mnote-swap-save.c
 * \brief Check that a MakerNote survives a byte order change and a save.
 *
 * The MakerNote of the given file is formatted, the byte order of the
 * EXIF data is swapped, the data is saved and loaded again. The
 * MakerNote that is read back must have the same entries and values.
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

#include <config.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libexif/exif-data.h>

#define MAX_ENTRIES 512

typedef struct {
	unsigned int count;
	unsigned int id[MAX_ENTRIES];
	char value[MAX_ENTRIES][256];
} MnoteDump;

static int
dump_mnote (ExifData *d, MnoteDump *dump)
{
	ExifMnoteData *md;
	unsigned int i;

	md = exif_data_get_mnote_data (d);
	if (!md)
		return 0;

	dump->count = exif_mnote_data_count (md);
	if (dump->count > MAX_ENTRIES)
		dump->count = MAX_ENTRIES;
	for (i = 0; i < dump->count; i++) {
		dump->id[i] = exif_mnote_data_get_id (md, i);
		if (!exif_mnote_data_get_value (md, i, dump->value[i],
						sizeof (dump->value[i])))
			strcpy (dump->value[i], "(null)");
	}
	return 1;
}

static int
check_order (const char *fn, ExifByteOrder order)
{
	ExifData *d, *d2;
	unsigned char *buf = NULL;
	unsigned int buf_size = 0, i;
	static MnoteDump before, after;

	d = exif_data_new_from_file (fn);
	if (!d) {
		fprintf (stderr, "Could not load '%s'\n", fn);
		return 1;
	}
	if (!dump_mnote (d, &before)) {
		/* No MakerNote that libexif can interpret */
		exif_data_unref (d);
		return 0;
	}

	exif_data_set_byte_order (d, order);
	exif_data_save_data (d, &buf, &buf_size);
	exif_data_unref (d);
	if (!buf) {
		fprintf (stderr, "Could not save '%s'\n", fn);
		return 1;
	}

	d2 = exif_data_new_from_data (buf, buf_size);
	free (buf);
	if (!d2) {
		fprintf (stderr, "Could not reload '%s'\n", fn);
		return 1;
	}
	if (!dump_mnote (d2, &after)) {
		fprintf (stderr, "%s: MakerNote lost after saving in %s byte order\n",
			 fn, exif_byte_order_get_name (order));
		exif_data_unref (d2);
		return 1;
	}
	exif_data_unref (d2);

	if (before.count != after.count) {
		fprintf (stderr, "%s: %u MakerNote entries before and %u after "
			 "saving in %s byte order\n", fn, before.count,
			 after.count, exif_byte_order_get_name (order));
		return 1;
	}
	for (i = 0; i < before.count; i++) {
		if ((before.id[i] != after.id[i]) ||
		    strcmp (before.value[i], after.value[i])) {
			fprintf (stderr, "%s: MakerNote entry %u changed after "
				 "saving in %s byte order: '%s' -> '%s'\n", fn,
				 i, exif_byte_order_get_name (order),
				 before.value[i], after.value[i]);
			return 1;
		}
	}
	return 0;
}

int
main (int argc, char **argv)
{
	int i, ret = 0;

	for (i = 1; i < argc; i++) {
		ret |= check_order (argv[i], EXIF_BYTE_ORDER_INTEL);
		ret |= check_order (argv[i], EXIF_BYTE_ORDER_MOTOROLA);
	}
	return ret;
}
