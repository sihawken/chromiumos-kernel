#ifndef __SPI_ST_TOUCH
#define __SPI_ST_TOUCH

#include <linux/types.h>

#define ST_TOUCH_ROWS		24
#define ST_TOUCH_COLS		14

#define ST_TOUCH_HEADER_SIZE	32
#define ST_TOUCH_FRAME_SIZE	(ST_TOUCH_ROWS * ST_TOUCH_COLS * 2)
#define ST_TOUCH_FORCE_SIZE	(ST_TOUCH_ROWS * 2)
#define ST_TOUCH_SENSE_SIZE	(ST_TOUCH_COLS * 2)

#define ST_TOUCH_MAX_MS_PER_FRAME	30

#define ST_TOUCH_N_FRAME_TYPES	3

enum tsc_error_list {
	TSC_OK = 0,
	TSC_ERR = 1
};

struct __attribute__((packed)) st_touch_frame {
	uint8_t dummy;
	uint8_t frame[ST_TOUCH_FRAME_SIZE];
	uint8_t force[ST_TOUCH_FORCE_SIZE];
	uint8_t sense[ST_TOUCH_SENSE_SIZE];
};

struct __attribute__((packed)) st_touch_raw_frame {
	uint8_t frame_raw[ST_TOUCH_FRAME_SIZE];
	uint8_t force_raw[ST_TOUCH_FORCE_SIZE];
	uint8_t sense_raw[ST_TOUCH_SENSE_SIZE];
};

static inline u64 get_timestamp(void)
{
	struct timeval tv;

	do_gettimeofday(&tv);
	return tv.tv_sec*1000LL + tv.tv_usec/1000;
}

#endif  /* __SPI_ST_TOUCH */
