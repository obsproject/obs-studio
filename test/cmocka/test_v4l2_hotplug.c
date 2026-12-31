#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <setjmp.h>
#include <cmocka.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <linux/videodev2.h>
#include <libv4l2.h>

#include <callback/signal.h>
#include <obs-module.h>

#define PATH_SIZE PATH_MAX

extern struct obs_source_info v4l2_input;

static signal_handler_t *udev_signals;
static int open_count;
static int close_count;
static int pipe_write_fd;

/* Replace the plugin's module and udev glue. Tests emit the udev signals. */

const char *obs_module_text(const char *lookup)
{
	return lookup;
}

void v4l2_init_udev(void) {}

void v4l2_unref_udev(void) {}

signal_handler_t *v4l2_get_udev_signalhandler(void)
{
	return udev_signals;
}

/* Fake libv4l2: each device accepts every request but never sends a frame. */

int v4l2_open(const char *file, int oflag, ...)
{
	UNUSED_PARAMETER(oflag);

	int fds[2] = {-1, -1};
	if (access(file, F_OK) != 0 || pipe(fds) != 0)
		return -1;

	pipe_write_fd = fds[1];
	open_count++;
	return fds[0];
}

int v4l2_close(int fd)
{
	close_count++;
	close(pipe_write_fd);
	return close(fd);
}

int v4l2_ioctl(int fd, unsigned long int request, ...)
{
	UNUSED_PARAMETER(fd);
	UNUSED_PARAMETER(request);
	return 0;
}

void *v4l2_mmap(void *start, size_t length, int prot, int flags, int fd, int64_t offset)
{
	static uint8_t buffer[16];

	UNUSED_PARAMETER(start);
	UNUSED_PARAMETER(length);
	UNUSED_PARAMETER(prot);
	UNUSED_PARAMETER(flags);
	UNUSED_PARAMETER(fd);
	UNUSED_PARAMETER(offset);
	return buffer;
}

int v4l2_munmap(void *start, size_t length)
{
	UNUSED_PARAMETER(start);
	UNUSED_PARAMETER(length);
	return 0;
}

struct fixture {
	char dir[PATH_SIZE];
	char node_a[PATH_SIZE + 16];
	char node_b[PATH_SIZE + 16];
	char link[PATH_SIZE + 16];
	void *source;
};

static void create_node(const char *path)
{
	FILE *file = fopen(path, "w");
	assert_non_null(file);
	fclose(file);
}

static void emit(const char *signal, const char *node)
{
	struct calldata data = {0};

	calldata_init(&data);
	calldata_set_string(&data, "device", node);
	signal_handler_signal(udev_signals, signal, &data);
	calldata_free(&data);
}

/* udev updates the symlink before it reports the event */

static void plug_in(struct fixture *f, const char *node)
{
	create_node(node);
	assert_int_equal(symlink(node, f->link), 0);
	emit("device_added", node);
}

static void unplug(struct fixture *f, const char *node)
{
	unlink(f->link);
	unlink(node);
	emit("device_removed", node);
}

static void create_source(struct fixture *f, const char *device_id)
{
	obs_data_t *settings = obs_data_create();

	obs_data_set_string(settings, "device_id", device_id);
	obs_data_set_int(settings, "pixelformat", V4L2_PIX_FMT_YUYV);
	obs_data_set_int(settings, "resolution", ((int64_t)640 << 32) | 480);
	obs_data_set_int(settings, "framerate", ((int64_t)1 << 32) | 30);
	obs_data_set_int(settings, "timeout_frames", 1);

	f->source = v4l2_input.create(settings, NULL);
	assert_non_null(f->source);
	obs_data_release(settings);
}

static int setup(void **state)
{
	static const char *signals[] = {"void device_added(string device)", "void device_removed(string device)", NULL};
	struct fixture *f = calloc(1, sizeof(*f));
	char template[] = "/tmp/obs-v4l2-XXXXXX";

	if (!f || !mkdtemp(template) || !realpath(template, f->dir))
		return -1;

	snprintf(f->node_a, sizeof(f->node_a), "%s/video0", f->dir);
	snprintf(f->node_b, sizeof(f->node_b), "%s/video1", f->dir);
	snprintf(f->link, sizeof(f->link), "%s/by-id", f->dir);

	udev_signals = signal_handler_create();
	signal_handler_add_array(udev_signals, signals);
	open_count = 0;
	close_count = 0;

	*state = f;
	return 0;
}

static int teardown(void **state)
{
	struct fixture *f = *state;

	if (f->source)
		v4l2_input.destroy(f->source);
	signal_handler_destroy(udev_signals);

	unlink(f->link);
	unlink(f->node_a);
	unlink(f->node_b);
	rmdir(f->dir);
	free(f);
	return 0;
}

static void symlink_is_closed_on_removal(void **state)
{
	struct fixture *f = *state;

	plug_in(f, f->node_a);
	create_source(f, f->link);
	assert_int_equal(open_count, 1);

	unplug(f, f->node_a);
	assert_int_equal(close_count, 1);
}

static void symlink_is_opened_when_added(void **state)
{
	struct fixture *f = *state;

	create_source(f, f->link);
	assert_int_equal(open_count, 0);

	plug_in(f, f->node_a);
	assert_int_equal(open_count, 1);
}

static void symlink_follows_changed_node(void **state)
{
	struct fixture *f = *state;

	plug_in(f, f->node_a);
	create_source(f, f->link);

	unplug(f, f->node_a);
	plug_in(f, f->node_b);
	assert_int_equal(open_count, 2);

	unplug(f, f->node_b);
	assert_int_equal(close_count, 2);
}

static void device_node_reconnects(void **state)
{
	struct fixture *f = *state;

	plug_in(f, f->node_a);
	create_source(f, f->node_a);

	unplug(f, f->node_a);
	assert_int_equal(close_count, 1);

	plug_in(f, f->node_a);
	assert_int_equal(open_count, 2);
}

static void other_devices_are_ignored(void **state)
{
	struct fixture *f = *state;

	plug_in(f, f->node_a);
	create_source(f, f->link);

	create_node(f->node_b);
	emit("device_added", f->node_b);
	emit("device_removed", f->node_b);
	assert_int_equal(open_count, 1);
	assert_int_equal(close_count, 0);
}

int main(void)
{
	const struct CMUnitTest tests[] = {
		cmocka_unit_test_setup_teardown(symlink_is_closed_on_removal, setup, teardown),
		cmocka_unit_test_setup_teardown(symlink_is_opened_when_added, setup, teardown),
		cmocka_unit_test_setup_teardown(symlink_follows_changed_node, setup, teardown),
		cmocka_unit_test_setup_teardown(device_node_reconnects, setup, teardown),
		cmocka_unit_test_setup_teardown(other_devices_are_ignored, setup, teardown),
	};

	return cmocka_run_group_tests(tests, NULL, NULL);
}
