#include <stdarg.h>
#include <stddef.h>
#include <setjmp.h>
#include <string.h>
#include <cmocka.h>

#include <util/bitstream.h>

static void bitstream_test(void **state)
{
	UNUSED_PARAMETER(state);

	struct bitstream_reader reader;
	uint8_t data[6] = {0x34, 0xff, 0xe1, 0x23, 0x91, 0x45};

	// set len to one less than the array to show that we stop reading at that len
	bitstream_reader_init(&reader, data, 5);

	assert_int_equal(bitstream_reader_read_bits(&reader, 8), 0x34);
	assert_int_equal(bitstream_reader_read_bits(&reader, 1), 1);
	assert_int_equal(bitstream_reader_read_bits(&reader, 3), 7);
	assert_int_equal(bitstream_reader_read_bits(&reader, 4), 0xF);
	assert_int_equal(bitstream_reader_r8(&reader), 0xe1);
	assert_int_equal(bitstream_reader_r16(&reader), 0x2391);

	// test reached end
	assert_int_equal(bitstream_reader_r8(&reader), 0);
}

static void bitstream_large_buffer_test(void **state)
{
	UNUSED_PARAMETER(state);

	/* Buffers larger than 255 bytes must still be read sequentially and
	 * must still report the end of the buffer. */
	struct bitstream_reader reader;
	uint8_t data[300];

	memset(data, 0xAA, 256);
	memset(data + 256, 0xFF, sizeof(data) - 256);

	bitstream_reader_init(&reader, data, sizeof(data));

	for (size_t i = 0; i < 256; i++)
		assert_int_equal(bitstream_reader_r8(&reader), 0xAA);

	/* reading must continue past byte 255 instead of wrapping around */
	assert_int_equal(bitstream_reader_r8(&reader), 0xFF);

	for (size_t i = 257; i < sizeof(data); i++)
		assert_int_equal(bitstream_reader_r8(&reader), 0xFF);

	/* test reached end */
	assert_int_equal(bitstream_reader_r8(&reader), 0);
}

int main()
{
	const struct CMUnitTest tests[] = {
		cmocka_unit_test(bitstream_test),
		cmocka_unit_test(bitstream_large_buffer_test),
	};

	return cmocka_run_group_tests(tests, NULL, NULL);
}
