/* SPDX-License-Identifier: GPL-2.0 */

#ifndef __HX_CORE_H__
#define __HX_CORE_H__
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/regulator/consumer.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/acpi.h>
#include <linux/spi/spi.h>
#include <linux/hid.h>
#include <linux/sizes.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/gpio.h>
#include <linux/types.h>
#include <linux/spi/spi.h>
#include <linux/interrupt.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/proc_fs.h>
#include <linux/version.h>
#include <linux/firmware.h>
#include <linux/acpi.h>
#include "hx_hid.h"

#ifdef CONFIG_TOUCHSCREEN_HIMAX_IC_HX83102
#undef CONFIG_TOUCHSCREEN_HIMAX_IC_HX83102
#endif

#ifdef CONFIG_TOUCHSCREEN_HIMAX_INSPECT
#undef CONFIG_TOUCHSCREEN_HIMAX_INSPECT
#endif

#if defined(CONFIG_DRM_ROCKCHIP) && defined(CONFIG_FB)
#define HX_CONTAINER_SPEED_UP
#endif

// #if defined(CONFIG_ACPI)
// #undef CONFIG_OF
// #endif

#define HIMAX_DRIVER_VER "0.0.13"

#define HIMAX_SPI_FIFO_POLLING
#define HIMAX_BUS_RETRY_TIMES 3
#define BUS_RW_MAX_LEN 0x20006
#define BUS_R_HLEN 3
#define BUS_R_DLEN ((BUS_RW_MAX_LEN-BUS_R_HLEN)-((BUS_RW_MAX_LEN-BUS_R_HLEN)%4))
#define BUS_W_HLEN 2
#define BUS_W_DLEN ((BUS_RW_MAX_LEN-BUS_W_HLEN)-((BUS_RW_MAX_LEN-BUS_W_HLEN)%4))
#define HX_ZERO_FLASH
#define FIX_HX_INT_IS_EDGE	(false)

// #undef CONFIG_FB
// #define CONFIG_ACPI
// #undef CONFIG_OF

// #define WGP_SUPPORT
#define HX_SW_PWR_DETECT
#define HX_HID_INSPECT
#define HX_HID_DEBUG
#define HX_HEATMAP_ENC_12BITS
#define HX_DELAYED_RESUME_RECOVERY

#define HX_RB_FRAME_SIZE				(30)
#define SUPPORT_FINGER_DATA_CHECKSUM	(0x0F)
#define TS_WAKE_LOCK_TIMEOUT			(5000)
#define FRAME_COUNT						(5)
#define HX_DELAY_BOOT_UPDATE			(2000)

#define HID_REG_SZ_MAX					(1 + 4 + 1 + 4 + 256)

/*===========Himax Option function=============*/
#define HX_RST_PIN_FUNC
#define HX_EXCP_RECOVERY

enum fix_touch_info {
	FIX_HX_RX_NUM = 48,
	FIX_HX_TX_NUM = 32,
	FIX_HX_BT_NUM = 0,
	FIX_HX_MAX_PT = 10,
	FIX_HX_STYLUS_FUNC = 1,
	FIX_HX_STYLUS_ID_V2 = 0,
	FIX_HX_STYLUS_RATIO = 1,
	HX_STACK_ORG_LEN = 128
};

#define himax_dev_name "hx_spi_hid_tp"

#if defined(CONFIG_FB)
#include <linux/notifier.h>
#include <linux/fb.h>
#endif

/* log macro */
extern bool debug_flag;
#define I(fmt, arg...) pr_info("[HXTP][%s]: "fmt"\n", __func__, ##arg)
#define W(fmt, arg...) pr_warn("[HXTP][WARNING][%s]: "fmt"\n", __func__, ##arg)
#define E(fmt, arg...) pr_err("[HXTP][ERROR][%s]: "fmt"\n", __func__, ##arg)
#define D(fmt, arg...) {\
			if (debug_flag) \
				pr_debug("[HXTP][DEBUG][%s]: "fmt"\n", __func__, ##arg); \
		}

struct hx_hid_desc_t {
	uint16_t desc_length;
	uint16_t bcd_version;
	uint16_t report_desc_length;
	uint16_t max_input_length;
	uint16_t max_output_length;
	uint16_t max_fragment_length;
	uint16_t vendor_id;
	uint16_t product_id;
	uint16_t version_id;
	uint16_t flags;
	uint32_t reserved;
} __packed;

struct hx_hid_rd_data_t {
	uint8_t *rd_data;
	uint32_t rd_length;
};

#if (KERNEL_VERSION(4, 19, 0) <= LINUX_VERSION_CODE)
#define KERNEL_VER_ABOVE_4_19
#endif

#if (KERNEL_VERSION(5, 10, 0) <= LINUX_VERSION_CODE)
#define KERNEL_VER_5_10
#endif

#if (KERNEL_VERSION(5, 15, 0) <= LINUX_VERSION_CODE)
#define KERNEL_VER_ABOVE_5_15
#endif

#if defined(KERNEL_VER_5_10)
#define proc_op(name) proc_##name
#define proc_opl(name) proc_##name
#define proc_ops_name proc_ops
#define time_var timespec64
#define time_var_fine tv_nsec
#define time_var_fine_unit (1000 * 1000)
#define time_func ktime_get_real_ts64
#define owner_line
#else
#define proc_op(name) name
#define proc_opl(name) l##name
#define proc_ops_name file_operations
#define time_var timespec
#define time_var_fine tv_usec
#define time_var_fine_unit (1000)
#define time_func getnstimeofday
#define owner_line .owner\
		=\
		THIS_MODULE,
#endif

#define HX_TP_BIN_CHECKSUM_SW		1
#define HX_TP_BIN_CHECKSUM_HW		2
#define HX_TP_BIN_CHECKSUM_CRC		3

#define SHIFTBITS 5
#define RAW_DATA_HEADER_LENGTH 6

#define FW_SIZE_32k		32768
#define FW_SIZE_60k		61440
#define FW_SIZE_64k		65536
#define FW_SIZE_124k	126976
#define FW_SIZE_128k	131072
#define FW_SIZE_255k    261120

#define HX_83102D_SERIES_PWON		"HX83102D"
#define HX_83102E_SERIES_PWON		"HX83102E"
#define HX_83102P_SERIES_PWON		"HX83102P"
#define HX_83102J_SERIES_PWON		"HX83102J"
#define HX_83108A_SERIES_PWON		"HX83108A"
#define HX_83112A_SERIES_PWON		"HX83112A"
#define HX_83112F_SERIES_PWON		"HX83112F"
#define HX_83121A_SERIES_PWON		"HX83121A"

#if defined(HX_CONTAINER_SPEED_UP)
/*Resume queue delay work time after LCM RST (unit:ms)
 */
#define DELAY_TIME 150
#endif

#if defined(HX_RST_PIN_FUNC)
/* origin is 20/50 */
#define RST_LOW_PERIOD_S 5000
#define RST_LOW_PERIOD_E 5100
#if defined(HX_ZERO_FLASH)
#define RST_HIGH_PERIOD_S 5000
#define RST_HIGH_PERIOD_E 5100
#else
#define RST_HIGH_PERIOD_S 50000
#define RST_HIGH_PERIOD_E 50100
#endif
#endif

enum input_protocol_type {
	PROTOCOL_TYPE_A	= 0x00,
	PROTOCOL_TYPE_B	= 0x01,
};

enum cell_type {
	CHIP_IS_ON_CELL,
	CHIP_IS_IN_CELL
};

#define HX_FULL_STACK_RAWDATA_SIZE \
	(HX_STACK_ORG_LEN +\
	(2 + FIX_HX_RX_NUM * FIX_HX_TX_NUM + FIX_HX_TX_NUM + FIX_HX_RX_NUM)\
	* 2)

#if defined(HX_ZERO_FLASH)
	#define HX_SPI_OPERATION
	#define HX_0F_DEBUG
#endif
struct himax_ic_data {
	int vendor_fw_ver;
	int vendor_config_ver;
	int vendor_touch_cfg_ver;
	int vendor_display_cfg_ver;
	int vendor_cid_maj_ver;
	int vendor_cid_min_ver;
	int vendor_panel_ver;
	int vendor_sensor_id;
	int ic_adc_num;
	uint8_t vendor_cus_info[12];
	uint8_t vendor_proj_info[12];
	uint32_t flash_size;
	uint32_t HX_RX_NUM;
	uint32_t HX_TX_NUM;
	uint32_t HX_BT_NUM;
	uint32_t HX_X_RES;
	uint32_t HX_Y_RES;
	uint32_t HX_MAX_PT;
	uint8_t HX_INT_IS_EDGE;
	uint8_t HX_STYLUS_FUNC;
	uint8_t HX_STYLUS_ID_V2;
	uint8_t HX_STYLUS_RATIO;

	uint32_t icid;
};

enum HX_TS_PATH {
	HX_REPORT_COORD = 1,
	HX_REPORT_SMWP_EVENT,
	HX_REPORT_COORD_RAWDATA,
};

enum HX_TS_STATUS {
	HX_TS_GET_DATA_FAIL = -4,
	HX_EXCP_EVENT,
	HX_CHKSUM_FAIL,
	HX_PATH_FAIL,
	HX_TS_NORMAL_END = 0,
	HX_EXCP_REC_OK,
	HX_READY_SERVE,
	HX_REPORT_DATA,
	HX_EXCP_WARNING,
	HX_IC_RUNNING,
	HX_ZERO_EVENT_COUNT,
	HX_RST_OK,
};

enum HX_ERROR_CODE {
	NO_ERR = 0,
	READY_TO_SERVE = 1,
	WORK_OUT = 2,
	HX_EMBEDDED_FW = 3,
	BUS_FAIL = -1,
	HX_INIT_FAIL = -1,
	MEM_ALLOC_FAIL = -2,
	CHECKSUM_FAIL = -3,
	GESTURE_DETECT_FAIL = -4,
	INPUT_REGISTER_FAIL = -5,
	FW_NOT_READY = -6,
	LENGTH_FAIL = -7,
	OPEN_FILE_FAIL = -8,
	PROBE_FAIL = -9,
	ERR_WORK_OUT = -10,
	ERR_STS_WRONG = -11,
	ERR_TEST_FAIL = -12,
	HW_CRC_FAIL = 1
};

struct himax_platform_data {
	uint32_t dt_fw_size;
	uint16_t pid;
	uint8_t powerOff3V3;
	uint8_t cable_config[2];
	int gpio_irq;
	int gpio_reset;
	int gpio_3v3_en;
	int lcm_rst;
	int ic_det_delay;
	int ic_resume_delay;
	int panel_id;
	int (*power)(int on);
	void (*reset)(void);
};

struct himax_target_report_data {
#if defined(HX_SMART_WAKEUP)
	int SMWP_event_chk;
#endif
};

struct himax_report_data {
	int touch_all_size;
	int touch_all_size_normal;
	int touch_all_size_full_stack;
	int touch_info_size;
	uint8_t *hx_coord_buf;
	uint8_t hx_state_info[2];
#if defined(HX_SMART_WAKEUP)
	int event_size;
	uint8_t *hx_event_buf;
#endif

	int rawdata_size;
	int rawdata_size_full_stack;
	int rawdata_size_normal;
	// uint8_t diag_cmd;
	uint8_t *hx_rawdata_buf;
	uint8_t rawdata_frame_size;
#if defined(HX_HEATMAP_EN)
	uint8_t *hx_heatmap_buf;
	uint32_t heatmap_data_size;
#endif
};

struct hx_hid_fw_unit_t {
	uint8_t cmd;
	uint16_t bin_start_offset;
	uint16_t unit_sz;
} __packed;

struct hx_bin_desc_t {
	uint16_t passwd;
	uint16_t cid;
	uint8_t panel_ver;
	uint16_t fw_ver;
	uint8_t ic_sign;
	char customer[12];
	char project[12];
	char fw_major[12];
	char fw_minor[12];
	char date[12];
	char ic_sign_2[12];
} __packed;

struct hx_hid_info_t {
	struct hx_hid_fw_unit_t main_mapping[9];
	struct hx_hid_fw_unit_t bl_mapping;
	struct hx_bin_desc_t fw_bin_desc;
	uint16_t vid;
	uint16_t pid;
	uint8_t cfg_info[32];
	uint8_t cfg_version;
	uint8_t disp_version;
	uint8_t rx;
	uint8_t tx;
	uint16_t yres;
	uint16_t xres;
	uint8_t pt_num;
	uint8_t mkey_num;
	uint8_t debug_info[78];
} __packed;

union hx_dword_data_t {
	uint32_t dword;
	uint8_t byte[4];
};

enum hid_reg_action {
	REG_READ = 0,
	REG_WRITE = 1
};

enum hid_reg_types {
	REG_TYPE_EXT_AHB,
	REG_TYPE_EXT_SRAM,
	REG_TYPE_EXT_TYPE = 0xFFFFFFFF
};

struct hx_hid_req_cfg_t {
	uint32_t processing_id;
	uint32_t data_type;
	uint32_t self_test_type;
	uint32_t handshake_set;
	uint32_t handshake_get;
	struct firmware *fw;
	// struct hx_hid_fw_unit_t *current_fw_unit;
	uint32_t current_size;
	// HID REG READ/WRITE format:
	// STANDARD TYPE
	// [ID:1][READ/WRITE:1][REG_ADDR:4][REG_DATA:4] : 10 bytes
	//  0     1             2~5         6~9
	// EXT TYPE
	// [ID:1][READ/WRITE:1][0xFFFFFFFF][REG_TYPE:1][REG_ADDR:1|4][REG_DATA:1~256]
	//  0	  1             2~5         6           7|7~10        8~263|11~266
	union hx_dword_data_t reg_addr;
	uint32_t reg_addr_sz;
	uint8_t reg_data[HID_REG_SZ_MAX - 1 - 4];
	uint32_t reg_data_sz;
	uint32_t input_RD_de;
};

struct himax_ts_data {
	bool initialized;
	bool probe_finish;
	bool suspended;
	int32_t notouch_frame;
	int32_t ic_notouch_frame;
	atomic_t suspend_mode;
	uint8_t x_channel;
	uint8_t y_channel;
	uint8_t useScreenRes;
	uint8_t diag_cmd;
	uint8_t diag_storage_type;
	bool diag_dirly;
	char chip_name[30];
	uint8_t chip_cell_type;
	uint32_t chip_max_dsram_size;

	uint8_t protocol_type;
	uint8_t first_pressed;
	uint8_t coord_data_size;
	uint8_t area_data_size;
	uint8_t coordInfoSize;
	uint8_t raw_data_frame_size;
	uint8_t raw_data_nframes;
	uint8_t nFinger_support;
	uint8_t irq_enabled;
	uint8_t diag_self[50];

	uint16_t finger_pressed;
	uint16_t last_slot;
	uint16_t pre_finger_mask;
	uint16_t old_finger;
	int32_t hx_point_num;
	uint8_t hx_stylus_num;

	uint32_t debug_log_level;
	uint32_t widthFactor;
	uint32_t heightFactor;
	uint32_t tw_x_min;
	uint32_t tw_x_max;
	uint32_t tw_y_min;
	uint32_t tw_y_max;
	uint32_t pl_x_min;
	uint32_t pl_x_max;
	uint32_t pl_y_min;
	uint32_t pl_y_max;

	int32_t rst_gpio;
	int32_t use_irq;
	int32_t (*power)(int32_t on);
	int32_t pre_finger_data[10][2];

	struct device *dev;
	struct workqueue_struct *himax_wq;
	struct work_struct work;

	struct hrtimer timer;
	struct i2c_client *client;
	struct himax_platform_data *pdata;
	struct mutex reg_lock;
	struct mutex rw_lock;
	struct mutex hid_ioctl_lock;
	atomic_t irq_state;
	spinlock_t irq_lock;

/******* SPI-start *******/
	struct spi_device	*spi;
	int32_t hx_irq;
	uint8_t *xfer_buff;
/******* SPI-end *******/

	struct hid_device *hid;
	struct hx_hid_desc_t hid_desc;
	struct hx_hid_rd_data_t hid_rd_data;
	struct hx_hid_info_t hid_info;
	struct hx_hid_req_cfg_t hid_req_cfg;
	bool hid_probe;
	bool resume_success;

	int32_t in_self_test;
	int32_t suspend_resume_done;
	int32_t bus_speed;

#if defined(CONFIG_FB)
	struct notifier_block fb_notif;
	struct workqueue_struct *himax_att_wq;
	struct delayed_work work_att;
#endif

#if defined(HX_SW_PWR_DETECT)
	struct notifier_block power_notif;
	struct workqueue_struct *himax_pwr_wq;
	struct delayed_work work_pwr;
#endif

	// struct workqueue_struct *dump_wq;
	// struct work_struct dump_work;

	struct workqueue_struct *himax_boot_upgrade_wq;
	struct delayed_work work_boot_upgrade;

#if defined(HX_CONTAINER_SPEED_UP)
	struct workqueue_struct *ts_int_workqueue;
	struct delayed_work ts_int_work;
#endif

#if defined(HX_HID_DEBUG)
	struct workqueue_struct *himax_hid_debug_wq;
	struct delayed_work work_self_test;
	struct delayed_work work_hid_update;
	// struct delayed_work work_get_data;
#endif

	uint8_t SMWP_enable;
	uint8_t gesture_cust_en[26];
	struct wakeup_source *ts_SMWP_wake_lock;

#if defined(HX_SW_PWR_DETECT)
	uint8_t usb_connected;
	uint8_t *cable_config;
	uint8_t latest_power_status;
#endif

	uint8_t slave_write_reg;
	uint8_t slave_read_reg;
	bool acc_slave_reg;
	bool select_slave_reg;
};

struct rd_feature_unit_t {
	uint8_t id_tag;
	uint8_t id;
	uint8_t usage_tag;
	uint8_t usage;
	uint8_t report_cnt_tag;
	uint16_t report_cnt;
	uint8_t feature_tag[2];
} __packed;

union host_ext_rd_t {
	struct __packed rd_struct_t {
		uint8_t header[14];
		struct rd_feature_unit_t cfg;// ID_CFG
#if defined(HX_HID_DEBUG)
		struct rd_feature_unit_t reg_rw;// ID_REG_RW
		struct rd_feature_unit_t monitor_sel;// ID_TOUCH_MONITOR_SEL
#endif
#if defined(HX_HID_INSPECT) || defined(HX_HID_DEBUG)
		struct rd_feature_unit_t monitor;// ID_TOUCH_MONITOR
#endif
#if defined(HX_HID_DEBUG)
		// rd_feature_unit_t monitor_partial;// ID_TOUCH_MONITOR_PARTIAL
		struct rd_feature_unit_t fw_update;// ID_FW_UPDATE
		struct rd_feature_unit_t fw_update_handshaking;// ID_FW_UPDATE_HANDSHAKING
#endif
#if defined(HX_HID_INSPECT)
		struct rd_feature_unit_t self_test;// ID_SELF_TEST
#endif
#if defined(HX_HID_DEBUG)
		struct rd_feature_unit_t input_rd_en;// ID_INPUT_RD_DE
#endif
		struct rd_feature_unit_t windows_blob;// ID_WINDOWS_BLOB_VALID
		uint8_t end_collection;
	} rd_struct;
	uint8_t host_report_descriptor[sizeof(struct rd_struct_t)];
};

union heatmap_rd_t {
	struct __packed heatmap_struct_t {
		uint8_t header[17];
		uint8_t heatmap_info_desc[41];
		uint8_t heatmap_data_hdr[9];
		uint8_t heatmap_data_cnt_tag;
		uint16_t heatmap_data_cnt;
		uint8_t heatmap_input_desc[2];
		uint8_t end_collection;
	} heatmap_struct;
	uint8_t host_report_descriptor[sizeof(struct heatmap_struct_t)];
};

#if defined(HX_EXCP_RECOVERY) && defined(HX_ZERO_FLASH)
/* used for 102e/p zero flash */
/*#define HW_ED_EXCP_EVENT*/
#endif

#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
/* FW Auto upgrade case, you need to setup the fix_touch_info of module
 */
extern char *g_fw_boot_upgrade_name;
#define BOOT_UPGRADE_FWNAME "himax_i2chid"
#if defined(HX_ZERO_FLASH)
extern uint8_t *g_update_cfg_buf;
extern char *g_fw_mp_upgrade_name;
#define MPAP_FWNAME "Himax_mpfw.bin"
#endif
#endif

extern struct spi_device *g_spi;
extern uint8_t *g_xfer_data;
extern struct himax_ts_data *g_himax_ts;
extern struct himax_ic_data *g_hx_ic_data;
extern struct himax_report_data *g_hx_touch_data;
extern struct himax_core_fp g_core_fp;
// extern int HX_TOUCH_INFO_POINT_CNT;
extern bool ic_boot_done;
extern bool g_has_alg_overlay;
extern struct hx_bin_desc_t g_fw_bin_desc;

#if defined(HX_BOOT_UPGRADE) || defined(HX_ZERO_FLASH)
extern bool g_boot_upgrade_flag;
extern const struct firmware *hxfw;
#endif

#define HID_REPORT_HDR_SZ (2)
#if defined(HX_HEATMAP_EN)
#define HEAT_MAP_HEADER_SZ (3)
#define HEAT_MAP_INFO_SZ (12)
#define HEAT_MAP_DATA_HDR_SZ (8)
#endif

#if defined(CONFIG_OF)
int himax_parse_dt(struct device_node *dt, struct himax_platform_data *pdata);
#endif
#if defined(CONFIG_ACPI)
int himax_parse_acpi(struct device *dev, struct himax_platform_data *pdata);
#endif
void himax_ts_work(struct himax_ts_data *ts);
enum hrtimer_restart himax_ts_timer_func(struct hrtimer *timer);
int himax_resume(struct device *dev);
int himax_suspend(struct device *dev);

int himax_spi_drv_init(void);
void himax_spi_drv_exit(void);
int himax_ic_init(void);
void himax_ic_exit(void);
int himax_chip_init(void);
int himax_report_data_init(void);

#if defined(HX_SW_PWR_DETECT)
void himax_cable_detect_func(bool force_renew);
#endif

#endif
