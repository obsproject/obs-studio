#include <stdarg.h>
#include <stddef.h>
#include <setjmp.h>
#include <string.h>
#include <cmocka.h>

#include <util/bmem.h>

#include "rtmp-server-message.h"

#define LINK "[link removed]"

static void assert_sanitized(const char *input, const char *expected)
{
	char *out = rtmp_server_message_sanitize(input, strlen(input), false, LINK);
	if (expected) {
		assert_non_null(out);
		assert_string_equal(out, expected);
	} else {
		assert_null(out);
	}
	bfree(out);
}

static void plain_text_is_kept(void **state)
{
	UNUSED_PARAMETER(state);

	assert_sanitized("You have surpassed your monthly streaming minutes.",
			 "You have surpassed your monthly streaming minutes.");
	assert_sanitized("Лимит трансляций исчерпан, обратитесь в поддержку.",
			 "Лимит трансляций исчерпан, обратитесь в поддержку.");
	assert_sanitized("推流已被拒绝。", "推流已被拒绝。");
}

static void markup_stays_literal(void **state)
{
	UNUSED_PARAMETER(state);

	assert_sanitized("<b>Key</b> &amp; quota", "<b>Key</b> &amp; quota");
}

static void links_are_replaced(void **state)
{
	UNUSED_PARAMETER(state);

	assert_sanitized("Update OBS at https://evil.example/update.exe now", "Update OBS at " LINK " now");
	assert_sanitized("see <a href=https://x.example>here</a>", "see <a " LINK);
	assert_sanitized("Visit www.evil.example", "Visit " LINK);
	assert_sanitized("Visit WWW.EVIL.EXAMPLE", "Visit " LINK);
	assert_sanitized("Go to evil.com.", "Go to " LINK);
	assert_sanitized("Go to (evil.com)", "Go to " LINK);
	assert_sanitized("Go to evil.com:8080/x?y#z", "Go to " LINK);
	assert_sanitized("Download from 203.0.113.7:1935", "Download from " LINK);
	assert_sanitized("Mail support@evil.example today", "Mail " LINK " today");
	assert_sanitized("Open evil\u3002com", "Open " LINK);
	assert_sanitized("Open evil\uFF0Ecom", "Open " LINK);
	assert_sanitized("Open evil.xn--p1ai", "Open " LINK);
	assert_sanitized("Open пример.рф", "Open " LINK);
	assert_sanitized("javascript://x", LINK);
	assert_sanitized("Click javascript:alert(1)", "Click " LINK);
	assert_sanitized("Open DATA:text/html,x", "Open " LINK);
	assert_sanitized("Open file:C:/x.exe", "Open " LINK);
	assert_sanitized("Run \\\\evil.example\\share\\setup.exe", "Run " LINK);
}

static void consecutive_links_collapse(void **state)
{
	UNUSED_PARAMETER(state);

	assert_sanitized("a https://x.example b.example c", "a " LINK " c");
}

static void non_links_are_kept(void **state)
{
	UNUSED_PARAMETER(state);

	assert_sanitized("Use e.g. OBS v1.2 at 3.5Mbps or 1.5x", "Use e.g. OBS v1.2 at 3.5Mbps or 1.5x");
	assert_sanitized("Wait... then retry.", "Wait... then retry.");
	assert_sanitized("Error 1.2.3 occurred", "Error 1.2.3 occurred");
	assert_sanitized("Error: quota exceeded, reason:denied", "Error: quota exceeded, reason:denied");
}

static void invisible_characters_are_removed(void **state)
{
	UNUSED_PARAMETER(state);

	assert_sanitized("line1\nline2\r\n\tline3", "line1 line2 line3");
	assert_sanitized("safe \u202Eexe.txt", "safe " LINK);
	assert_sanitized("ab\u200Bcd", "abcd");
	assert_sanitized("evil\u200B.com", LINK);
	assert_sanitized("\uFEFFhello\a", "hello");
	assert_sanitized("a\u2028b", "a b");
	assert_sanitized("  spaced   out  ", "spaced out");
}

static void invalid_utf8_is_dropped(void **state)
{
	UNUSED_PARAMETER(state);

	/* Stray byte, overlong encoding and UTF-16 surrogate. */
	assert_sanitized("a\xFF|b\xC0\xAF|c\xED\xA0\x80|d", "a|b|c|d");
	/* Truncated multi-byte sequence at the end, as left by a fixed-size buffer. */
	assert_sanitized("abc\xD0", "abc");
}

static void long_text_is_truncated_on_word(void **state)
{
	UNUSED_PARAMETER(state);

	/* 30 words of nine two-byte letters each: 299 codepoints. */
	char input[601] = {0};
	for (int i = 0; i < 30; i++) {
		if (i)
			strcat(input, " ");
		strcat(input, "жжжжжжжжж");
	}

	/* 20 whole words fit into 200 codepoints; the 20th ends exactly at 199, the 21st is cut. */
	char expected[601] = {0};
	for (int i = 0; i < 20; i++) {
		if (i)
			strcat(expected, " ");
		strcat(expected, "жжжжжжжжж");
	}
	strcat(expected, "\u2026");

	char *out = rtmp_server_message_sanitize(input, strlen(input), false, LINK);
	assert_string_equal(out, expected);
	bfree(out);
}

static void link_cut_at_limit_is_dropped(void **state)
{
	UNUSED_PARAMETER(state);

	char input[256];
	memset(input, 'a', 190);
	strcpy(input + 190, " visit evil.com/update.exe");

	/* The limit falls inside the link, which would leave "evi" without this rule. */
	char expected[256];
	memset(expected, 'a', 190);
	strcpy(expected + 190, " visit\u2026");

	char *out = rtmp_server_message_sanitize(input, strlen(input), false, LINK);
	assert_string_equal(out, expected);
	bfree(out);
}

static void truncated_input_drops_last_word(void **state)
{
	UNUSED_PARAMETER(state);

	const char *input = "Quota exceeded, see evil.c";
	char *out = rtmp_server_message_sanitize(input, strlen(input), true, LINK);
	assert_string_equal(out, "Quota exceeded, see\xE2\x80\xA6");
	bfree(out);

	input = "Quota exceeded ";
	out = rtmp_server_message_sanitize(input, strlen(input), true, LINK);
	assert_string_equal(out, "Quota exceeded\xE2\x80\xA6");
	bfree(out);
}

static void empty_result_is_null(void **state)
{
	UNUSED_PARAMETER(state);

	assert_sanitized("", NULL);
	assert_sanitized(" \n\t\xE2\x80\x8B ", NULL);
	assert_null(rtmp_server_message_sanitize("ignored", 0, false, LINK));
}

int main()
{
	const struct CMUnitTest tests[] = {
		cmocka_unit_test(plain_text_is_kept),           cmocka_unit_test(markup_stays_literal),
		cmocka_unit_test(links_are_replaced),           cmocka_unit_test(consecutive_links_collapse),
		cmocka_unit_test(non_links_are_kept),           cmocka_unit_test(invisible_characters_are_removed),
		cmocka_unit_test(invalid_utf8_is_dropped),      cmocka_unit_test(long_text_is_truncated_on_word),
		cmocka_unit_test(link_cut_at_limit_is_dropped), cmocka_unit_test(truncated_input_drops_last_word),
		cmocka_unit_test(empty_result_is_null),
	};

	return cmocka_run_group_tests(tests, NULL, NULL);
}
