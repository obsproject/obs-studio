/******************************************************************************
    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/

#include "rtmp-server-message.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <util/darray.h>
#include <util/dstr.h>

#define MAX_MESSAGE_CODEPOINTS 200

/* Decodes one UTF-8 sequence. Returns its length in bytes, or 0 if invalid. */
static size_t decode_utf8(const unsigned char *s, size_t len, uint32_t *out)
{
	uint32_t c = s[0];
	uint32_t min;
	size_t n;

	if (c < 0x80) {
		*out = c;
		return 1;
	} else if ((c & 0xE0) == 0xC0) {
		n = 2;
		c &= 0x1F;
		min = 0x80;
	} else if ((c & 0xF0) == 0xE0) {
		n = 3;
		c &= 0x0F;
		min = 0x800;
	} else if ((c & 0xF8) == 0xF0) {
		n = 4;
		c &= 0x07;
		min = 0x10000;
	} else {
		return 0;
	}

	if (n > len)
		return 0;

	for (size_t i = 1; i < n; i++) {
		if ((s[i] & 0xC0) != 0x80)
			return 0;
		c = (c << 6) | (s[i] & 0x3F);
	}

	if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
		return 0;

	*out = c;
	return n;
}

static void cat_codepoint(struct dstr *out, uint32_t c)
{
	char buf[4];
	size_t n;

	if (c < 0x80) {
		buf[0] = (char)c;
		n = 1;
	} else if (c < 0x800) {
		buf[0] = (char)(0xC0 | (c >> 6));
		buf[1] = (char)(0x80 | (c & 0x3F));
		n = 2;
	} else if (c < 0x10000) {
		buf[0] = (char)(0xE0 | (c >> 12));
		buf[1] = (char)(0x80 | ((c >> 6) & 0x3F));
		buf[2] = (char)(0x80 | (c & 0x3F));
		n = 3;
	} else {
		buf[0] = (char)(0xF0 | (c >> 18));
		buf[1] = (char)(0x80 | ((c >> 12) & 0x3F));
		buf[2] = (char)(0x80 | ((c >> 6) & 0x3F));
		buf[3] = (char)(0x80 | (c & 0x3F));
		n = 4;
	}

	dstr_ncat(out, buf, n);
}

static bool is_space(uint32_t c)
{
	return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 ||
	       (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

/* Control, bidi, zero-width and other invisible characters. */
static bool is_invisible(uint32_t c)
{
	return c < 0x20 || (c >= 0x7F && c <= 0x9F) || c == 0xAD || c == 0x34F || c == 0x61C || c == 0x115F ||
	       c == 0x1160 || c == 0x17B4 || c == 0x17B5 || (c >= 0x180B && c <= 0x180F) ||
	       (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) ||
	       c == 0x3164 || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || c == 0xFFA0 ||
	       (c >= 0xFFF9 && c <= 0xFFFB) || (c >= 0x1BCA0 && c <= 0x1BCA3) || (c >= 0xE0000 && c <= 0xE0FFF);
}

/* Full stop and the look-alikes that some software accepts in host names. */
static bool is_dot(uint32_t c)
{
	return c == '.' || c == 0x2024 || c == 0x3002 || c == 0xFE52 || c == 0xFF0E || c == 0xFF61;
}

static bool is_trailing_punct(uint32_t c)
{
	return is_dot(c) || (c < 0x80 && strchr(",;:!)]}'\"", (int)c)) || c == 0xBB || c == 0x2019 || c == 0x201D ||
	       c == 0x3001 || c == 0xFF01 || c == 0xFF09 || c == 0xFF0C;
}

static bool is_letter(uint32_t c)
{
	/* Any non-ASCII character counts, so internationalized TLDs are caught. */
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80;
}

static uint32_t ascii_lower(uint32_t c)
{
	return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static bool has_prefix(const uint32_t *w, size_t n, const char *prefix)
{
	for (size_t i = 0; prefix[i]; i++) {
		if (i >= n || ascii_lower(w[i]) != (uint32_t)prefix[i])
			return false;
	}
	return true;
}

/*
 * A word is a link if it has a scheme, starts with "www.", is an IPv4 address
 * or looks like a host name: a dot-separated name whose last label starts with
 * a letter and is at least two characters long ("example.com", "user@mail.ru",
 * "evil.com:8080/x"). "e.g.", "v1.2" and "3.5Mbps" are not links.
 */
static bool is_link(const uint32_t *w, size_t n)
{
	for (size_t i = 0; i + 2 < n; i++) {
		if (w[i] == ':' && w[i + 1] == '/' && w[i + 2] == '/')
			return true;
	}

	/* Schemes that do not need "//"; a generic "word:" check would hit "Error:". */
	if (has_prefix(w, n, "javascript:") || has_prefix(w, n, "vbscript:") || has_prefix(w, n, "data:") ||
	    has_prefix(w, n, "file:"))
		return true;

	if (n >= 4 && ascii_lower(w[0]) == 'w' && ascii_lower(w[1]) == 'w' && ascii_lower(w[2]) == 'w' && is_dot(w[3]))
		return true;

	/* UNC path such as "\\host\share". */
	while (n > 0 && (w[0] == '\\' || w[0] == '/')) {
		w++;
		n--;
	}

	size_t host_end = 0;
	while (host_end < n && w[host_end] != '/' && w[host_end] != '\\' && w[host_end] != '?' && w[host_end] != '#')
		host_end++;
	while (host_end > 0 && is_trailing_punct(w[host_end - 1]))
		host_end--;

	size_t dot = 0;
	size_t dots = 0;
	bool numeric = true;
	for (size_t i = 0; i < host_end && w[i] != ':'; i++) {
		if (is_dot(w[i])) {
			dot = i;
			dots++;
		} else if (w[i] < '0' || w[i] > '9') {
			numeric = false;
		}
	}
	/* IPv4 address such as "203.0.113.7". */
	if (numeric && dots == 3)
		return true;
	if (!dots || dot == 0 || is_dot(w[dot - 1]))
		return false;

	size_t tld_end = dot + 1;
	while (tld_end < host_end && w[tld_end] != ':')
		tld_end++;
	if (tld_end - dot - 1 < 2 || !is_letter(w[dot + 1]))
		return false;

	for (size_t i = dot + 1; i < tld_end; i++) {
		if (!is_letter(w[i]) && !(w[i] >= '0' && w[i] <= '9') && w[i] != '-')
			return false;
	}
	return true;
}

char *rtmp_server_message_sanitize(const char *text, size_t len, bool truncated, const char *link_placeholder)
{
	const unsigned char *bytes = (const unsigned char *)text;
	DARRAY(uint32_t) cps;
	bool pending_space = false;
	/* Whether the last kept word may continue past the cut: the caller's or ours. */
	bool cut_mid_word = false;
	size_t pos = 0;

	da_init(cps);

	/* Invisible characters are dropped, not replaced, so "evil\u200B.com" is still seen as a link. */
	while (pos < len) {
		uint32_t c;
		size_t n = decode_utf8(bytes + pos, len - pos, &c);
		if (!n) {
			pos++;
			continue;
		}
		pos += n;

		if (is_space(c)) {
			pending_space = cps.num > 0;
			cut_mid_word = false;
			continue;
		}
		if (is_invisible(c))
			continue;

		if (cps.num + (pending_space ? 2 : 1) > MAX_MESSAGE_CODEPOINTS) {
			truncated = true;
			cut_mid_word = !pending_space;
			break;
		}
		if (pending_space) {
			uint32_t space = ' ';
			da_push_back(cps, &space);
			pending_space = false;
		}
		da_push_back(cps, &c);
		cut_mid_word = truncated;
	}

	/* A cut word could be the visible head of a link ("evil.c"), so drop it. */
	if (cut_mid_word) {
		while (cps.num > 0 && cps.array[cps.num - 1] != ' ')
			cps.num--;
		if (cps.num > 0)
			cps.num--;
	}

	struct dstr out = {0};
	bool last_was_link = false;
	size_t start = 0;

	while (start < cps.num) {
		size_t end = start;
		while (end < cps.num && cps.array[end] != ' ')
			end++;

		if (is_link(cps.array + start, end - start)) {
			if (!last_was_link) {
				if (out.len)
					dstr_cat_ch(&out, ' ');
				dstr_cat(&out, link_placeholder);
			}
			last_was_link = true;
		} else {
			if (out.len)
				dstr_cat_ch(&out, ' ');
			for (size_t i = start; i < end; i++)
				cat_codepoint(&out, cps.array[i]);
			last_was_link = false;
		}

		start = end + 1;
	}

	da_free(cps);

	if (!out.len) {
		dstr_free(&out);
		return NULL;
	}

	if (truncated)
		dstr_cat(&out, "\xE2\x80\xA6");

	return out.array;
}
