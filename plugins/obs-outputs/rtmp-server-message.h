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

#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Turns untrusted text sent by an RTMP server into a short single-line
 * string that is safe to show to the user: invalid UTF-8, control, bidi and
 * invisible characters are removed, whitespace is collapsed, the length is
 * capped and every link-like word is replaced with link_placeholder.
 * Pass truncated if text is only the beginning of a longer message.
 *
 * Returns a string to be freed with bfree(), or NULL if nothing is left.
 */
char *rtmp_server_message_sanitize(const char *text, size_t len, bool truncated, const char *link_placeholder);

#ifdef __cplusplus
}
#endif
