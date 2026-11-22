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

#pragma once

#include <stdint.h>

/*
 * Semantic version
 *
 *   Basic struct/functions for very simple semantic versions.
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct semantic_version {
	uint32_t major;
	uint32_t minor;
	uint32_t patch;

} semantic_version_t;

/**
 * Performs a major, minor and patch comparison.
 *
 * Returns:
 * `0` if versions are equal
 * `1` if a is higher than b
 * `-1` if a is lower than b
 */
int semantic_version_compare(semantic_version_t a, semantic_version_t b);

semantic_version_t parse_semantic_version(const char *version);

#ifdef __cplusplus
}
#endif
