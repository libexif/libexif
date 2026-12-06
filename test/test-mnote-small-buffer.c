/** \file test-mnote-small-buffer.c
 * \brief Check that exif_mnote_data_get_value() stays inside small buffers.
 *
 * Every MakerNote entry is formatted into buffers of 0 to 16 bytes that
 * are surrounded by guard bytes. The test fails if any guard byte changes
 * or if a returned non-empty string is not terminated inside the buffer.
 *
 * Without arguments a small Apple MakerNote built in memory is checked.
 * The Apple MakerNote is not part of libexif yet, so its sources are
 * compiled into this test and the MakerNote is loaded directly.
 * With arguments the MakerNotes of the given image files are checked
 * instead.
 *
 * SPDX-FileCopyrightText: 2026 KainanP
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "libexif/exif-data.h"
#include "libexif/exif-mnote-data.h"
#include "libexif/apple/exif-mnote-data-apple.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GUARD_SIZE 16
#define GUARD_BYTE 0xa5
#define MAX_LEN 16

/* EXIF block with a single Apple MakerNote entry: tag 0x000b
 * (BurstUUID), format ASCII, 4 components stored inline ("abc"). */
static const unsigned char apple_exif[] = {
	/* EXIF header */
	'E', 'x', 'i', 'f', 0, 0,
	/* TIFF header, Intel byte order, IFD 0 at offset 8 */
	'I', 'I', 0x2a, 0x00, 0x08, 0x00, 0x00, 0x00,
	/* IFD 0: one entry, ExifIfdPointer (LONG) -> 26 */
	0x01, 0x00,
	0x69, 0x87, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00,
	/* EXIF IFD at 26: one entry, MakerNote (UNDEFINED, 32 bytes) -> 44 */
	0x01, 0x00,
	0x7c, 0x92, 0x07, 0x00, 0x20, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00,
	/* MakerNote at 44 */
	'A', 'p', 'p', 'l', 'e', ' ', 'i', 'O', 'S', 0,
	0x00, 0x01, 'M', 'M',
	0x00, 0x01,
	0x00, 0x0b, 0x00, 0x02, 0x00, 0x00, 0x00, 0x04, 'a', 'b', 'c', 0,
	0x00, 0x00, 0x00, 0x00
};
#define APPLE_MNOTE_OFFSET 44

static int
check_mnote (ExifMnoteData *md, const char *name)
{
	unsigned char area[GUARD_SIZE + MAX_LEN + GUARD_SIZE];
	char *val = (char *) area + GUARD_SIZE;
	unsigned int i, j, count, maxlen;
	int failed = 0;

	count = exif_mnote_data_count (md);
	if (!count) {
		fprintf (stderr, "%s: MakerNote has no entries\n", name);
		return 1;
	}

	for (i = 0; i < count; i++) {
		for (maxlen = 0; maxlen <= MAX_LEN; maxlen++) {
			const char *r;

			memset (area, GUARD_BYTE, sizeof (area));
			r = exif_mnote_data_get_value (md, i, val, maxlen);
			for (j = 0; j < GUARD_SIZE; j++) {
				if (area[j] != GUARD_BYTE) {
					fprintf (stderr, "%s: entry %u, maxlen %u: "
						"write before the buffer\n", name, i, maxlen);
					failed = 1;
					break;
				}
			}
			for (j = GUARD_SIZE + maxlen; j < sizeof (area); j++) {
				if (area[j] != GUARD_BYTE) {
					fprintf (stderr, "%s: entry %u, maxlen %u: "
						"write past the buffer\n", name, i, maxlen);
					failed = 1;
					break;
				}
			}
			if (r && maxlen && !memchr (val, 0, maxlen)) {
				fprintf (stderr, "%s: entry %u, maxlen %u: "
					"value not terminated\n", name, i, maxlen);
				failed = 1;
			}
		}
	}

	return failed;
}

static int
check_apple (void)
{
	ExifMem *mem;
	ExifMnoteData *md;
	int failed;

	mem = exif_mem_new_default ();
	md = mem ? exif_mnote_data_apple_new (mem) : NULL;
	if (!md) {
		fprintf (stderr, "Could not create the Apple MakerNote\n");
		exif_mem_unref (mem);
		return 1;
	}
	exif_mnote_data_set_offset (md, APPLE_MNOTE_OFFSET);
	exif_mnote_data_load (md, apple_exif, sizeof (apple_exif));
	failed = check_mnote (md, "apple");
	exif_mnote_data_unref (md);
	exif_mem_unref (mem);
	return failed;
}

int
main (int argc, char **argv)
{
	ExifData *d;
	ExifMnoteData *md;
	int i, failed = 0;

	if (argc < 2)
		return check_apple ();

	for (i = 1; i < argc; i++) {
		d = exif_data_new_from_file (argv[i]);
		if (!d) {
			fprintf (stderr, "Could not load data from '%s'\n", argv[i]);
			return 1;
		}
		md = exif_data_get_mnote_data (d);
		if (!md) {
			fprintf (stderr, "%s: no MakerNote found\n", argv[i]);
			failed = 1;
		} else
			failed |= check_mnote (md, argv[i]);
		exif_data_unref (d);
	}

	return failed;
}
