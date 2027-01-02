/** \file test-loader-app1.c
 * \brief Regression test for APP1 segment classification in the loader.
 *
 * Copyright (C) 2027 nxn3232-svg <nxn3232@gmail.com>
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

/* Regression test: a non-EXIF APP1 segment (e.g. XMP) must not be
 * classified as EXIF merely because its payload header extends past
 * the loader's small detection buffer. JPEG fill bytes (repeated
 * 0xff) before the APP1 marker shift it towards the end of that
 * buffer; the real EXIF APP1 segment after it must still be found.
 */
#include <stdio.h>
#include <string.h>

#include "libexif/exif-loader.h"
#include "libexif/exif-data.h"

static unsigned char buf[512];
static size_t n;

static void put(const void *p, size_t l) { memcpy(buf + n, p, l); n += l; }

static void seg(unsigned char marker, const void *payload, unsigned plen)
{
	unsigned char h[4] = {0xff, marker, (plen + 2) >> 8, (plen + 2) & 0xff};
	put(h, 4);
	put(payload, plen);
}

static void build(unsigned fill, int with_xmp, int with_exif)
{
	static const char xmp[] = "http://ns.adobe.com/xap/1.0/\0";
	unsigned char exif[38];
	unsigned char *t = exif + 6;
	unsigned i;

	n = 0;
	put("\xff\xd8", 2);
	for (i = 0; i < fill; i++)
		put("\xff", 1);
	if (with_xmp)
		seg(0xe1, xmp, sizeof(xmp) - 1);
	if (with_exif) {
		memset(exif, 0, sizeof(exif));
		memcpy(exif, "Exif\0\0", 6);
		memcpy(t, "II*\0\x08\0\0\0", 8);
		t[8] = 1;			/* one IFD entry */
		t[10] = 0x0f; t[11] = 0x01;	/* Make */
		t[12] = 2;			/* ASCII */
		t[14] = 6;			/* components */
		t[18] = 26;			/* value offset */
		memcpy(t + 26, "Canon\0", 6);
		seg(0xe1, exif, sizeof(exif));
	}
	put("\xff\xd9", 2);
}

static int make_is_canon(int bytewise)
{
	ExifLoader *l = exif_loader_new();
	ExifData *d;
	ExifEntry *e;
	char val[64] = {0};
	size_t i;
	int ok;

	if (bytewise) {
		for (i = 0; i < n; i++)
			if (!exif_loader_write(l, buf + i, 1))
				break;
	} else {
		exif_loader_write(l, buf, n);
	}
	d = exif_loader_get_data(l);
	e = d ? exif_data_get_entry(d, EXIF_TAG_MAKE) : NULL;
	if (e)
		exif_entry_get_value(e, val, sizeof(val));
	ok = e && !strcmp(val, "Canon");
	if (d)
		exif_data_unref(d);
	exif_loader_unref(l);
	return ok;
}

int main(void)
{
	unsigned fill;
	int failures = 0;

	/* XMP APP1 before EXIF APP1, at every fill alignment. */
	for (fill = 0; fill <= 12; fill++) {
		build(fill, 1, 1);
		if (!make_is_canon(0)) {
			printf("FAIL: fill=%u whole-buffer\n", fill);
			failures++;
		}
		build(fill, 1, 1);
		if (!make_is_canon(1)) {
			printf("FAIL: fill=%u bytewise\n", fill);
			failures++;
		}
	}
	/* EXIF APP1 alone, at every fill alignment. */
	for (fill = 0; fill <= 12; fill++) {
		build(fill, 0, 1);
		if (!make_is_canon(0)) {
			printf("FAIL: exif-only fill=%u\n", fill);
			failures++;
		}
	}
	/* APP1 payloads shorter than the EXIF header are skipped. */
	{
		static const char *shorts[] = {"", "E", "Exif\0"};
		size_t k;
		for (k = 0; k < sizeof(shorts) / sizeof(shorts[0]); k++) {
			unsigned char stream[512];
			size_t sn;
			build(0, 0, 1); /* SOI + EXIF APP1 + EOI in buf */
			memcpy(stream, buf, 2);
			sn = 2;
			stream[sn++] = 0xff;
			stream[sn++] = 0xe1;
			stream[sn++] = 0;
			stream[sn++] = strlen(shorts[k]) + 2;
			memcpy(stream + sn, shorts[k], strlen(shorts[k]));
			sn += strlen(shorts[k]);
			memcpy(stream + sn, buf + 2, n - 2);
			sn += n - 2;
			memcpy(buf, stream, sn);
			n = sn;
			if (!make_is_canon(0)) {
				printf("FAIL: short APP1 payload %zu\n", k);
				failures++;
			}
		}
	}
	/* XMP alone must not produce EXIF entries. */
	build(7, 1, 0);
	if (make_is_canon(0)) {
		printf("FAIL: xmp-only produced a Make entry\n");
		failures++;
	}
	if (!failures)
		printf("PASS\n");
	return failures ? 1 : 0;
}
