/*
 * Copyright (c) 2026 Taylor Giampaolo <warchamp7@obsproject.com>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include "semver.h"

#include <stdio.h>

static int binary_comparison(int a, int b)
{
	if (a == b)
		return 0;
	if (a > b)
		return 1;
	return -1;
}

int semantic_version_compare(semantic_version_t a, semantic_version_t b)
{
	int res;

	if ((res = binary_comparison(a.major, b.major)) == 0) {
		if ((res = binary_comparison(a.minor, b.minor)) == 0) {
			return binary_comparison(a.patch, b.patch);
		}
	}

	return res;
}

semantic_version_t parse_semantic_version(const char *version)
{
	if (!version) {
		return (semantic_version_t){0, 0, 0};
	}

	uint32_t major = 0;
	uint32_t minor = 0;
	uint32_t patch = 0;

	sscanf(version, "%u.%u.%u", &major, &minor, &patch);

	return (semantic_version_t){major, minor, patch};
}
