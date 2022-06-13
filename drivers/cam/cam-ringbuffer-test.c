// SPDX-License-Identifier: GPL-2.0
/*
 * KUnit test for cam ringbuffer
 */

#include <kunit/test.h>

static void ringbuffer_alloc(struct kunit *test)
{
	struct cam_ringbuffer *rb = NULL;
	int ret;

	/* Buffer size is not power of 2 */
	ret = cam_ringbuffer_init(rb, 128, PAGE_SIZE - 1);
	KUNIT_EXPECT_EQ(test, ret, -EINVAL);

	/* Buffer size too small */
	ret = cam_ringbuffer_init(rb, 128, 128);
	KUNIT_EXPECT_EQ(test, ret, -EINVAL);

	ret = cam_ringbuffer_init(rb, 128, PAGE_SIZE);
	KUNIT_EXPECT_EQ(test, ret, 0);

	cam_ringbuffer_release(rb);
}

static void ringbuffer_write(struct kunit *test)
{
	struct cam_ringbuffer *rb = NULL;
	struct cam_completion objs[4];
	int i, ret;

	ret = cam_ringbuffer_init(rb, 128, 512);

	for (i = 0; i < 4; i++) {
		objs[i].id = i;
		ret = cam_ringbuffer_write(rb, &objs[i]);
		KUNIT_EXPECT_EQ(test, ret, 0);
	}

	/* Now the buffer is full */
	ret = cam_ringbuffer_write(rb, &objs[0]);
	KUNIT_EXPECT_EQ(test, ret, -ENOSPC);

	cam_ringbuffer_release(rb);
}

static void ringbuffer_read(struct kunit *test)
{
	struct cam_ringbuffer *rb = NULL;
	struct cam_completion objs[8];
	struct cam_completion *ptr = NULL;
	int i, ret;

	ret = cam_ringbuffer_init(rb, 128, 512);

	/* No entry in the buffer */
	ret = cam_ringbuffer_read(rb, ptr, 0);
	KUNIT_EXPECT_EQ(test, ret, -EAGAIN);

	/* Doubled object count to test circular read/write */
	for (i = 0; i < 8; i++) {
		objs[i].id = i;
		ret = cam_ringbuffer_write(rb, &objs[i]);
		KUNIT_EXPECT_EQ(test, ret, 0);

		ret = cam_ringbuffer_read(rb, ptr, 0);
		KUNIT_EXPECT_EQ(test, ret, 0);
		KUNIT_EXPECT_PTR_EQ(test, ptr, &objs[i]);
	}

	/* No entry in the buffer */
	ret = cam_ringbuffer_read(rb, ptr, 0);
	KUNIT_EXPECT_EQ(test, ret, -EAGAIN);

	cam_ringbuffer_release(rb);
}

static struct kunit_case cam_ringbuffer_test_cases[] = {
	KUNIT_CASE(ringbuffer_alloc),
	KUNIT_CASE(ringbuffer_write),
	KUNIT_CASE(ringbuffer_read),
	{}
};

static struct kunit_suite cam_ringbuffer_test_suite = {
	.name = "cam_ringbuffer_test",
	.test_cases = cam_ringbuffer_test_cases,
};

kunit_test_suites(&cam_ringbuffer_test_suite);

MODULE_LICENSE("GPL v2");
