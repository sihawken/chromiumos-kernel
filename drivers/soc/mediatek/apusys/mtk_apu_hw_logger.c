// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2023 MediaTek Inc.
 */

#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/syscalls.h>

#include <linux/mailbox/mtk-apu-mailbox.h>
#include <linux/soc/mediatek/mtk_apu_hw_logger.h>

MODULE_IMPORT_NS(MTK_APU_MAILBOX);

#define LOG_W_OFS    (0x40)
#define LOG_ST_ADDR  (0x44)
#define LOG_T_SIZE   (0x4c)

#define CLEAR_LOG_CMD		"clear"
#define DBG_WRITE_BUFSIZE	16

struct buf_tracking {
	unsigned int __loc_log_w_ofs;
	unsigned int __loc_log_ov_flg;
	unsigned int __loc_log_sz;
	unsigned int __hw_log_r_ofs;
};

struct hw_log_buffer {
	char *hw_log_buf;
	char *aov_hw_log_buf;
	dma_addr_t hw_log_buf_dma_addr;
	dma_addr_t aov_hw_log_buf_dma_addr;
};

struct hw_log_level_data {
	unsigned int level;
};

struct hw_log_wq {
	struct workqueue_struct *apusys_hwlog_wq;
	struct work_struct apusys_hwlog_task;
	wait_queue_head_t apusys_hwlog_wait;
	unsigned int w_ofs;
	unsigned int r_ofs;
	unsigned int t_size;
};

struct hw_logger_seq_data {
	unsigned int w_ptr;
	unsigned int r_ptr;
	unsigned int ov_flg;
	unsigned int not_rd_sz;
	bool nonblock;
};

struct global_log_data {
	struct hw_logger_seq_data norm_mode;	/* for debugfs normal dump */
	struct hw_logger_seq_data lock_mode;	/* for debugfs lock dump */
	struct hw_logger_seq_data mobile_lock_mode;	/* for debugfs mobile logger lock dump */
};

/* dev */
#define HW_LOGGER_DEV_NAME "apu_hw_logger"
static struct device *hw_logger_dev;

static uint32_t aov_log_buf_sz;
static void *apu_logtop;
static atomic_t apu_toplog_deep_idle;
static struct buf_tracking buf_track;
static struct global_log_data g_log;
static struct hw_log_wq wq_data;
static struct hw_log_buffer hw_log_buf;
static char *local_log_buf;
static struct mtk_apu *g_apu;
static struct dentry *log_root;

DEFINE_MUTEX(hw_logger_mutex);
DEFINE_SPINLOCK(hw_logger_spinlock);

static int (*apu_ipi_send_ptr)(struct mtk_apu*, u32, void*, u32, u32);

static struct hw_log_level_data hw_ipi_loglv_data = {IPI_DEBUG_LEVEL};

static void hw_logger_buf_invalidate(void)
{
	dma_sync_single_for_cpu(
		hw_logger_dev, hw_log_buf.hw_log_buf_dma_addr,
		HWLOGR_LOG_SIZE, DMA_FROM_DEVICE);
}

static int hw_logger_buf_alloc(struct device *dev)
{
	struct device_node *np = dev->of_node;
	int ret = 0;

	ret = dma_set_coherent_mask(dev, DMA_BIT_MASK(64));
	if (ret) {
		pr_err("dma_set_coherent_mask fail (%d)\n", ret);
		ret = -ENOMEM;
		goto out;
	}

	/* local buffer for dump */
	local_log_buf = kzalloc(LOCAL_LOG_SIZE, GFP_KERNEL);
	if (!local_log_buf) {
		ret = -ENOMEM;
		goto out;
	}

	/* memory used by hw logger */
	hw_log_buf.hw_log_buf = kzalloc(HWLOGR_LOG_SIZE, GFP_KERNEL);
	if (!hw_log_buf.hw_log_buf) {
		ret = -ENOMEM;
		goto out;
	}

	hw_log_buf.hw_log_buf_dma_addr = dma_map_single(dev, hw_log_buf.hw_log_buf,
		HWLOGR_LOG_SIZE, DMA_FROM_DEVICE);
	ret = dma_mapping_error(dev, hw_log_buf.hw_log_buf_dma_addr);
	if (ret) {
		pr_err("dma_map_single fail for hw_log_buf_dma_addr (%d)\n", ret);
		ret = -ENOMEM;
		goto out;
	}

	ret = of_property_read_u32(np, "aov-log-buf-sz", &aov_log_buf_sz);
	if (ret || (aov_log_buf_sz == 0)) {
		dev_info(dev, "not support aov_log_buf_sz(%d)(ret = %d)\n",
			 aov_log_buf_sz, ret);
		ret = 0;
	} else if (aov_log_buf_sz != 0) {
		dev_info(dev, "aov_log_buf_sz = %d\n", aov_log_buf_sz);

		/* memory used by hw logger for aov */
		hw_log_buf.aov_hw_log_buf = kzalloc(aov_log_buf_sz, GFP_KERNEL);
		if (!hw_log_buf.aov_hw_log_buf) {
			ret = -ENOMEM;
			goto out;
		}

		hw_log_buf.aov_hw_log_buf_dma_addr = dma_map_single(dev, hw_log_buf.aov_hw_log_buf,
			aov_log_buf_sz, DMA_FROM_DEVICE);
		ret = dma_mapping_error(dev, hw_log_buf.aov_hw_log_buf_dma_addr);
		if (ret) {
			pr_err("dma_map_single fail for aov_hw_log_buf_dma_addr (%d)\n",
				ret);
			ret = -ENOMEM;
			goto out;
		}
	}

	pr_info("local_log_buf = 0x%llx\n", (unsigned long long)local_log_buf);
	pr_info("hw_log_buf = 0x%llx, hw_log_buf_dma_addr = 0x%llx\n",
		(unsigned long long)hw_log_buf.hw_log_buf, hw_log_buf.hw_log_buf_dma_addr);
	pr_info("aov_hw_log_buf = 0x%llx, aov_hw_log_buf_dma_addr = 0x%llx\n",
		(unsigned long long)hw_log_buf.aov_hw_log_buf, hw_log_buf.aov_hw_log_buf_dma_addr);

out:
	return ret;
}

#ifdef HW_LOG_ISR
static bool get_ov_flag(void)
{
	unsigned int intrs = GET_MASK_BITS(APU_LOGTOP_CON_FLAG);

	return !!(intrs & OVWRITE_FLAG);
}
#endif

static unsigned long long get_st_addr(void)
{
	unsigned long long st_addr;

	st_addr = (unsigned long long)
		GET_MASK_BITS(APU_LOGTOP_CON_ST_ADDR_HI) << 32;
	st_addr = st_addr | ioread32(APU_LOG_BUF_ST_ADDR);

	return st_addr;
}

static unsigned int get_t_size(void)
{
	return ioread32(APU_LOG_BUF_T_SIZE);
}

static unsigned long long get_w_ptr(void)
{
	unsigned long long st_addr, w_ptr;
	unsigned int t_size;
	static bool err_log;

	st_addr = get_st_addr();
	t_size = get_t_size();

	/* sanity check */
	if (st_addr == 0 || t_size == 0) {
		/*
		 * return 0 here, it will not pass
		 * sanity check in __apu_logtop_copy_buf()
		 */
		/* only print the first error */
		if (!err_log)
			pr_warn("st_addr = 0x%llx, t_size = 0x%x\n",
				st_addr, t_size);
		err_log = true;
		return 0;
	}

	w_ptr = ((2ULL << 34) +
		((unsigned long long)ioread32(APU_LOG_BUF_W_PTR)
		<< 2) - st_addr) % t_size + st_addr;

	/* print when back to normal */
	if (err_log) {
		pr_info("[ok] w_ptr = 0x%llx, st_addr = 0x%llx, t_size = 0x%x\n",
			w_ptr, st_addr, t_size);
		err_log = false;
	}

	return w_ptr;
}

static unsigned long long get_r_ptr(void)
{
#ifdef HW_LOG_ISR
	return (unsigned long long)ioread32(APU_LOG_BUF_R_PTR) << 2;
#else
	return (unsigned long long)buf_track.__hw_log_r_ofs << 2;
#endif
}

static void set_r_ptr(unsigned long long r_ptr)
{
#ifdef HW_LOG_ISR
	iowrite32(lower_32_bits(r_ptr >> 2),
		APU_LOG_BUF_R_PTR);
#else
	buf_track.__hw_log_r_ofs = lower_32_bits(r_ptr >> 2);
#endif
}

void mtk_apu_hw_log_level_ipi_handler(void *data, unsigned int len, void *priv)
{
	unsigned int log_level = *(unsigned int *)data;

	pr_info("log_level = 0x%x (%d)\n", log_level, len);
}
EXPORT_SYMBOL_NS(mtk_apu_hw_log_level_ipi_handler, MTK_APU_HW_LOGGER);

int mtk_apu_hw_logger_config_init(struct mtk_apu *apu)
{
	unsigned long flags;
	struct logger_init_info *st_logger_init_info;

	if (!apu || !apu->conf_buf) {
		pr_err("invalid argument: apu\n");
		return -EINVAL;
	}

	if (!apu_logtop)
		return 0;

	st_logger_init_info = (struct logger_init_info *)
		get_mtk_apu_config_user_ptr(apu->conf_buf, eLOGGER_INIT_INFO);

	spin_lock_irqsave(&hw_logger_spinlock, flags);
	g_log.norm_mode.w_ptr = 0;
	g_log.norm_mode.r_ptr = U32_MAX;
	g_log.norm_mode.ov_flg = 0;
	g_log.lock_mode.w_ptr = 0;
	g_log.lock_mode.r_ptr = U32_MAX;
	g_log.lock_mode.ov_flg = 0;
	g_log.mobile_lock_mode.w_ptr = 0;
	g_log.mobile_lock_mode.r_ptr = U32_MAX;
	g_log.mobile_lock_mode.ov_flg = 0;
	buf_track.__loc_log_sz = 0;

	atomic_set(&apu_toplog_deep_idle, 0);

	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	if (hw_log_buf.hw_log_buf_dma_addr) {
		st_logger_init_info->iova =
			lower_32_bits(hw_log_buf.hw_log_buf_dma_addr);
		st_logger_init_info->iova_h =
			upper_32_bits(hw_log_buf.hw_log_buf_dma_addr);
	}

	if (hw_log_buf.aov_hw_log_buf_dma_addr) {
		st_logger_init_info->aov_iova =
			lower_32_bits(hw_log_buf.aov_hw_log_buf_dma_addr);
		st_logger_init_info->aov_iova_h =
			upper_32_bits(hw_log_buf.aov_hw_log_buf_dma_addr);
		st_logger_init_info->aov_buf_sz =
			aov_log_buf_sz;
	}

	pr_debug("set st_logger_init_info iova = 0x%x, iova_h = 0x%x\n",
		st_logger_init_info->iova,
		st_logger_init_info->iova_h);

	if (hw_log_buf.aov_hw_log_buf_dma_addr)
		pr_debug("set st_logger_init_info aov_iova = 0x%x, aov_iova_h = 0x%x\n",
			st_logger_init_info->aov_iova,
			st_logger_init_info->aov_iova_h);

	return 0;
}
EXPORT_SYMBOL_NS(mtk_apu_hw_logger_config_init, MTK_APU_HW_LOGGER);

int mtk_apu_hw_logger_ipi_init(struct mtk_apu *apu)
{
	/* return 1 if not probed */
	if (!apu_logtop)
		return 1;

	g_apu = apu;
	return 0;
}
EXPORT_SYMBOL_NS(mtk_apu_hw_logger_ipi_init, MTK_APU_HW_LOGGER);

static int __apu_logtop_copy_buf(unsigned int w_ofs,
	unsigned int r_ofs, unsigned int t_size, unsigned int st_addr)
{
	unsigned long flags;
	unsigned int r_size;
	unsigned int log_w_ofs, log_ov_flg;
	int ret = 0;
	static bool err_log;

	if (!apu_logtop || !hw_log_buf.hw_log_buf || !local_log_buf)
		return 0;

#ifdef HW_LOG_ISR
	SET_MASK_BITS(GET_MASK_BITS(APU_LOGTOP_CON_FLAG),
		APU_LOGTOP_CON_FLAG);
#endif

	pr_debug("w_ofs = 0x%x, r_ofs = 0x%x, t_size = 0x%x\n",
		w_ofs, r_ofs, t_size);

	if (w_ofs == r_ofs)
		goto out;

	/* check copy size */
	if (w_ofs > r_ofs)
		r_size = w_ofs - r_ofs;
	else
		r_size = t_size - r_ofs + w_ofs;

	/* sanity check */
	if (r_size >= t_size)
		r_size = t_size;

	ret = r_size;

	spin_lock_irqsave(&hw_logger_spinlock, flags);
	log_w_ofs = buf_track.__loc_log_w_ofs;
	log_ov_flg = buf_track.__loc_log_ov_flg;
	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	if (w_ofs + HWLOG_LINE_MAX_LENS > t_size ||
	    r_ofs + HWLOG_LINE_MAX_LENS > t_size ||
	    t_size == 0 || t_size > HWLOGR_LOG_SIZE) {
		/* only print the first error */
		if (!err_log)
			pr_warn("w_ofs = 0x%x, r_ofs = 0x%x, t_size = 0x%x\n",
				w_ofs, r_ofs, t_size);
		err_log = true;
		return 0;
	}

	if (log_w_ofs + HWLOG_LINE_MAX_LENS > LOCAL_LOG_SIZE) {
		/* only print the first error */
		if (!err_log)
			pr_warn("log_w_ofs = 0x%x\n", log_w_ofs);
		err_log = true;
		return 0;
	}

	/* print when back to normal */
	if (err_log) {
		pr_info("[ok] w_ofs = 0x%x, r_ofs = 0x%x, t_size = 0x%x\n",
			w_ofs, r_ofs, t_size);
		err_log = false;
	}

	/* invalidate hw logger buf */
	hw_logger_buf_invalidate();

	while (r_size > 0) {
#ifdef HW_LOG_DEBUG
		pr_debug("(%x)(%03x):(%d) %s",
			r_ofs, r_size, (int)strlen(hw_log_buf.hw_log_buf + r_ofs),
			hw_log_buf.hw_log_buf + r_ofs);
		print_hex_dump(KERN_ERR, " ", DUMP_PREFIX_OFFSET, 16, 1, hw_log_buf.hw_log_buf + r_ofs,
			       HWLOG_LINE_MAX_LENS, false);
#endif
		/* copy hw logger buffer to local buffer */
		memcpy(local_log_buf + log_w_ofs,
			hw_log_buf.hw_log_buf + r_ofs, HWLOG_LINE_MAX_LENS);

		/* move local write pointer */
		log_w_ofs = (log_w_ofs + HWLOG_LINE_MAX_LENS) % LOCAL_LOG_SIZE;

		/* move hw logger read pointer */
		r_ofs = (r_ofs + HWLOG_LINE_MAX_LENS) % t_size;
		r_size -= HWLOG_LINE_MAX_LENS;

		buf_track.__loc_log_sz += HWLOG_LINE_MAX_LENS;
		if (buf_track.__loc_log_sz >= LOCAL_LOG_SIZE)
			log_ov_flg = 1;
	};

	spin_lock_irqsave(&hw_logger_spinlock, flags);
	buf_track.__loc_log_w_ofs = log_w_ofs;
	buf_track.__loc_log_ov_flg = log_ov_flg;
	g_log.lock_mode.not_rd_sz += ret;
	g_log.mobile_lock_mode.not_rd_sz += ret;
	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	/* set read pointer */
	set_r_ptr(get_st_addr() + r_ofs);

	/*
	 * restore local read pointer if power down
	 */
	if (get_st_addr() == 0)
		set_r_ptr(((unsigned long long)st_addr << 2) + r_ofs);
out:
	return ret;
}

static void __get_r_w_sz(unsigned int *w_ofs, unsigned int *r_ofs, unsigned int *t_size,
			 unsigned int *st_addr)
{
	pr_debug("get_w_ptr() = 0x%llx, get_r_ptr() = 0x%llx\n",
		get_w_ptr(), get_r_ptr());
	pr_debug("get_st_addr() = 0x%llx, get_t_size() = 0x%x\n",
		get_st_addr(), get_t_size());

	/*
	 * r_ptr may clear in deep idle
	 * read again if it had been clear
	 */
	if (get_r_ptr() == 0)
		set_r_ptr(get_st_addr());

	/* offset,size is only 32bit width */
	*w_ofs = get_w_ptr() - get_st_addr();
	*r_ofs = get_r_ptr() - get_st_addr();
	*t_size = get_t_size();
	if (st_addr)
		*st_addr = (get_st_addr() >> 2);
}

static void __get_r_w_sz_mbox(unsigned int *w_ofs, unsigned int *r_ofs, unsigned int *t_size,
			      unsigned int *st_addr)
{
	unsigned long long l_st_addr;
	unsigned int l_st_ofs;

	l_st_ofs = mtk_apu_mbox_read(LOG_ST_ADDR);
	l_st_addr = (unsigned long long)l_st_ofs << 2;

	/* offset,size is only 32bit width */
	*w_ofs = mtk_apu_mbox_read(LOG_W_OFS);
	*r_ofs = get_r_ptr() - l_st_addr;
	*t_size = mtk_apu_mbox_read(LOG_T_SIZE);
	if (st_addr)
		*st_addr = (get_st_addr() >> 2);

	pr_debug("ST_ADDR() = 0x%x, W_OFS = 0x%x, T_SIZE = 0x%x\n",
		l_st_ofs, *w_ofs, *t_size);
}

static int apu_logtop_copy_buf(void)
{
	unsigned int w_ofs, r_ofs, t_size, st_addr;
	int ret = 0;
	static bool lock_fail;

	if (!mutex_trylock(&hw_logger_mutex)) {
		if (!lock_fail) {
			pr_debug("lock fail\n");
			lock_fail = true;
		}
		return ret;
	} else if (lock_fail) {
		pr_debug("lock success\n");
		lock_fail = false;
	}

	__get_r_w_sz(&w_ofs, &r_ofs, &t_size, &st_addr);

	/*
	 * Check again here. If deep idle is
	 * entered, the w_ofs, r_ofs, t_size
	 * can not be trusted.
	 */
	if (atomic_read(&apu_toplog_deep_idle)) {
		pr_info("in deep idle skip copy");
		goto out;
	}

	ret = __apu_logtop_copy_buf(w_ofs,
			r_ofs, t_size, st_addr);
out:
	mutex_unlock(&hw_logger_mutex);

	return ret;
}

static void apu_logtop_copy_buf_wq(struct work_struct *work)
{
	pr_debug("in\n");

	mutex_lock(&hw_logger_mutex);

	__get_r_w_sz_mbox(&wq_data.w_ofs, &wq_data.r_ofs, &wq_data.t_size, NULL);

	__apu_logtop_copy_buf(wq_data.w_ofs, wq_data.r_ofs, wq_data.t_size, 0);

	/* force set 0 here to prevent racing between power up */
	set_r_ptr(0);

	mutex_unlock(&hw_logger_mutex);

	pr_debug("out\n");
}

static int hw_logger_copy_buf(void)
{
	int ret = 0;

	pr_debug("in\n");

	if (!apu_logtop)
		return 0;

	if (atomic_read(&apu_toplog_deep_idle))
		goto out;

	ret = apu_logtop_copy_buf();

out:
	/* return copied size */
	return ret;
}

int mtk_apu_hw_logger_deep_idle_enter_pre(void)
{
	pr_debug("in\n");

	if (!apu_logtop)
		return 0;

	atomic_set(&apu_toplog_deep_idle, 1);

	__get_r_w_sz(&wq_data.w_ofs, &wq_data.r_ofs, &wq_data.t_size, NULL);

	return 0;
}
EXPORT_SYMBOL_NS(mtk_apu_hw_logger_deep_idle_enter_pre, MTK_APU_HW_LOGGER);

int mtk_apu_hw_logger_deep_idle_enter_post(void)
{
	pr_debug("in\n");

	if (!apu_logtop)
		return 0;

	queue_work(wq_data.apusys_hwlog_wq, &wq_data.apusys_hwlog_task);

	return 0;
}
EXPORT_SYMBOL_NS(mtk_apu_hw_logger_deep_idle_enter_post, MTK_APU_HW_LOGGER);

int mtk_apu_hw_logger_deep_idle_leave(void)
{
	pr_debug("in\n");

	if (!apu_logtop)
		return 0;

	/* clear read pointer */
	set_r_ptr(get_st_addr());

	atomic_set(&apu_toplog_deep_idle, 0);

	return 0;
}
EXPORT_SYMBOL_NS(mtk_apu_hw_logger_deep_idle_leave, MTK_APU_HW_LOGGER);

#ifdef HW_LOG_ISR
/* copy data from ping-pong buffer to local log buffer */
static irqreturn_t apu_logtop_irq_handler(int irq, void *priv)
{
	unsigned int intrs;
	bool lbc_full_flg, ovwrite_flg;

	intrs = GET_MASK_BITS(APU_LOGTOP_CON_FLAG);
	pr_debug("intrs = 0x%x\n", intrs);

	lbc_full_flg = !!(intrs & LBC_FULL_FLAG);
	ovwrite_flg = get_ov_flag();

	if (!lbc_full_flg && !ovwrite_flg)
		pr_warn("intr status = 0x%x should not occur\n", intrs);

	apu_logtop_copy_buf();

	SET_MASK_BITS(intrs, APU_LOGTOP_CON_FLAG);

	return IRQ_HANDLED;
}
#endif

static int apusys_debug_dump(struct seq_file *s, void *unused)
{
	return 0;
}

static int hw_logger_open(struct inode *inode, struct file *file)
{
	return single_open(file, apusys_debug_dump, inode->i_private);
}

static ssize_t show_debuglv(struct file *filp, char __user *buffer,
					size_t count, loff_t *ppos)
{
	char buf[512];
	unsigned int len = 0;
	unsigned long flags;

	len += scnprintf(buf + len, sizeof(buf) - len,
			"uP_hw_logger_log_lv = 0x%x\n",
			hw_ipi_loglv_data.level);

	spin_lock_irqsave(&hw_logger_spinlock, flags);
	len += scnprintf(buf + len, sizeof(buf) - len,
		"__loc_log_w_ofs = %d,__loc_log_ov_flg = %d __loc_log_sz = %d\n",
		buf_track.__loc_log_w_ofs, buf_track.__loc_log_ov_flg, buf_track.__loc_log_sz);
	len += scnprintf(buf + len, sizeof(buf) - len,
		"norm_log: w_ptr = %d, r_ptr = %d, ov_flg = %d\n",
		g_log.norm_mode.w_ptr, g_log.norm_mode.r_ptr, g_log.norm_mode.ov_flg);
	len += scnprintf(buf + len, sizeof(buf) - len,
		"lock_log: w_ptr = %d, r_ptr = %d, ov_flg = %d, not_rd_sz = %d\n",
		g_log.lock_mode.w_ptr, g_log.lock_mode.r_ptr,
		g_log.lock_mode.ov_flg, g_log.lock_mode.not_rd_sz);
	len += scnprintf(buf + len, sizeof(buf) - len,
		"mobile_lock_log: w_ptr = %d, r_ptr = %d, ov_flg = %d, not_rd_sz = %d\n",
		g_log.mobile_lock_mode.w_ptr, g_log.mobile_lock_mode.r_ptr,
		g_log.mobile_lock_mode.ov_flg, g_log.mobile_lock_mode.not_rd_sz);
	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	return simple_read_from_buffer(buffer, count, ppos, buf, len);
}

void mtk_apu_hw_register_apu_ipi_send(int (*func)(struct mtk_apu*, u32, void*, u32, u32))
{
	apu_ipi_send_ptr = func;
}
EXPORT_SYMBOL_NS(mtk_apu_hw_register_apu_ipi_send, MTK_APU_HW_LOGGER);

static ssize_t set_debuglv(struct file *flip,
			   const char __user *buffer,
			   size_t count, loff_t *f_pos)
{
	char tmp[16] = {0};
	int ret;
	unsigned int input = 0;

	if (apu_ipi_send_ptr == 0) {
		pr_err("apu_ipi_send is not registered\n");
		goto out;
	}

	if (count + 1 >= 16)
		return -ENOMEM;

	ret = copy_from_user(tmp, buffer, count);
	if (ret) {
		pr_err("copy_from_user failed (%d)\n", ret);
		goto out;
	}

	tmp[count] = '\0';
	ret = kstrtouint(tmp, 16, &input);
	if (ret) {
		pr_err("kstrtouint failed (%d)\n", ret);
		goto out;
	}

	pr_info("set uP debug lv = 0x%x\n", input);

	hw_ipi_loglv_data.level = input;

	ret = apu_ipi_send_ptr(g_apu, MTK_APU_IPI_LOG_LEVEL,
			&hw_ipi_loglv_data, sizeof(hw_ipi_loglv_data), 1000);
	if (ret)
		pr_err("Failed for hw_logger log level send.\n");
out:

	return count;
}

static const struct file_operations apusys_debug_fops = {
	.open = hw_logger_open,
	.read = show_debuglv,
	.write = set_debuglv,
	.llseek = seq_lseek,
	.release = single_release,
};

static ssize_t show_debugAttr(struct file *filp, char __user *buffer,
		size_t count, loff_t *ppos)
{
	char buf[512];
	unsigned int len = 0;
	unsigned long flags;

	len += scnprintf(buf + len,
		sizeof(buf) - len,
		"hw_log_buf = 0x%llx\n",
		(unsigned long long)hw_log_buf.hw_log_buf);

	spin_lock_irqsave(&hw_logger_spinlock, flags);
	len += scnprintf(buf + len, sizeof(buf) - len, "__loc_log_w_ofs = %d\n",
			 buf_track.__loc_log_w_ofs);
	len += scnprintf(buf + len, sizeof(buf) - len, "__loc_log_ov_flg = %d\n",
			 buf_track.__loc_log_ov_flg);
	len += scnprintf(buf + len, sizeof(buf) - len, "__loc_log_sz = %d\n",
			 buf_track.__loc_log_sz);

	len += scnprintf(buf + len, sizeof(buf) - len, "norm_log.w_ptr = %d\n",
			 g_log.norm_mode.w_ptr);
	len += scnprintf(buf + len, sizeof(buf) - len, "norm_log.r_ptr = %d\n",
			 g_log.norm_mode.r_ptr);
	len += scnprintf(buf + len, sizeof(buf) - len, "norm_log.ov_flg = %d\n",
			 g_log.norm_mode.ov_flg);

	len += scnprintf(buf + len, sizeof(buf) - len, "lock_log.w_ptr = %d\n",
			 g_log.lock_mode.w_ptr);
	len += scnprintf(buf + len, sizeof(buf) - len, "lock_log.r_ptr = %d\n",
			 g_log.lock_mode.r_ptr);
	len += scnprintf(buf + len, sizeof(buf) - len, "lock_log.ov_flg = %d\n",
			 g_log.lock_mode.ov_flg);
	len += scnprintf(buf + len, sizeof(buf) - len, "lock_log.not_rd_sz = %d\n",
			 g_log.lock_mode.not_rd_sz);

	len += scnprintf(buf + len, sizeof(buf) - len, "mobile_lock_log.w_ptr = %d\n",
			 g_log.mobile_lock_mode.w_ptr);
	len += scnprintf(buf + len, sizeof(buf) - len, "mobile_lock_log.r_ptr = %d\n",
			 g_log.mobile_lock_mode.r_ptr);
	len += scnprintf(buf + len, sizeof(buf) - len, "mobile_lock_log.ov_flg = %d\n",
			 g_log.mobile_lock_mode.ov_flg);
	len += scnprintf(buf + len, sizeof(buf) - len, "mobile_lock_log.not_rd_sz = %d\n",
			 g_log.mobile_lock_mode.not_rd_sz);

	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	return simple_read_from_buffer(buffer, count, ppos, buf, len);
}

static ssize_t set_debugAttr(struct file *flip, const char __user *buffer,
			     size_t count, loff_t *f_pos)
{
	return count;
}

static const struct file_operations hw_logger_attr_fops = {
	.open = hw_logger_open,
	.read = show_debugAttr,
	.write = set_debugAttr,
	.llseek = seq_lseek,
	.release = single_release,
};

static void *seq_start(struct seq_file *s, loff_t *pos)
{
	struct hw_logger_seq_data *pSData;
	unsigned int w_ptr, r_ptr, ov_flg = 0;
	unsigned long flags;

	hw_logger_copy_buf();

	spin_lock_irqsave(&hw_logger_spinlock, flags);
	if (g_log.norm_mode.r_ptr == U32_MAX) {
		w_ptr = buf_track.__loc_log_w_ofs;
		ov_flg = buf_track.__loc_log_ov_flg;
		g_log.norm_mode.w_ptr = w_ptr;
		g_log.norm_mode.ov_flg = ov_flg;
		if (ov_flg)
			/* avoid stuck at while loop move one forward */
			r_ptr = (w_ptr + HWLOG_LINE_MAX_LENS) % HWLOGR_LOG_SIZE;
		else
			r_ptr = 0;
		g_log.norm_mode.r_ptr = r_ptr;
	} else {
		w_ptr = g_log.norm_mode.w_ptr;
		r_ptr = g_log.norm_mode.r_ptr;
	}
	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	pr_debug("w_ptr = %d, r_ptr = %d, ov_flg = %d, *pos = %d\n",
		w_ptr, r_ptr, ov_flg, (unsigned int)*pos);

	if (w_ptr == r_ptr) {
		spin_lock_irqsave(&hw_logger_spinlock, flags);
		g_log.norm_mode.r_ptr = U32_MAX;
		spin_unlock_irqrestore(&hw_logger_spinlock, flags);
		return NULL;
	}

	pSData = kzalloc(sizeof(struct hw_logger_seq_data),
		GFP_KERNEL);
	if (!pSData)
		return NULL;

	pSData->w_ptr = w_ptr;
	pSData->ov_flg = ov_flg;
	if (ov_flg == 0)
		pSData->r_ptr = r_ptr;
	else
		pSData->r_ptr = w_ptr;

	return pSData;
}

static void *seq_startl(struct seq_file *s, loff_t *pos)
{
	uint32_t w_ptr, r_ptr, ov_flg;
	struct hw_logger_seq_data *pSData, *gpSData;
	unsigned long flags;

	pSData = kzalloc(sizeof(struct hw_logger_seq_data),
		GFP_KERNEL);
	if (!pSData)
		return NULL;

	if (s->file &&
		s->file->f_flags & O_NONBLOCK) {
		pSData->nonblock = true;
		gpSData = &g_log.mobile_lock_mode;
	} else {
		pSData->nonblock = false;
		gpSData = &g_log.lock_mode;
	}

	spin_lock_irqsave(&hw_logger_spinlock, flags);
	w_ptr = buf_track.__loc_log_w_ofs;
	gpSData->w_ptr = w_ptr;
	if (gpSData->r_ptr == U32_MAX) {
		ov_flg = buf_track.__loc_log_ov_flg;
		gpSData->ov_flg = ov_flg;
		if (ov_flg)
			/* avoid stuck at while loop move one forward */
			r_ptr = (w_ptr + HWLOG_LINE_MAX_LENS) % HWLOGR_LOG_SIZE;
		else
			r_ptr = 0;
		gpSData->r_ptr = r_ptr;
	} else {
		r_ptr = gpSData->r_ptr;
		/* check if overflow occurs */
		if (gpSData->not_rd_sz >= LOCAL_LOG_SIZE - HWLOG_LINE_MAX_LENS) {
			r_ptr = (w_ptr + HWLOG_LINE_MAX_LENS) % HWLOGR_LOG_SIZE;
			gpSData->not_rd_sz = LOCAL_LOG_SIZE - HWLOG_LINE_MAX_LENS;
		}
	}
	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	/* for ctrl-c to force exit the loop */
	do {
		/* force flush last hw buffer */
		hw_logger_copy_buf();

		spin_lock_irqsave(&hw_logger_spinlock, flags);
		w_ptr = buf_track.__loc_log_w_ofs;
		ov_flg = buf_track.__loc_log_ov_flg;
		spin_unlock_irqrestore(&hw_logger_spinlock, flags);

		if (w_ptr != r_ptr)
			break;
		 /* return if file is open as non blocking mode */
		else if (pSData->nonblock) {
			/* free here and return NULL, seq will stop */
			kfree(pSData);
			pr_debug("END\n");
			return NULL;
		}
		usleep_range(10000, 15000);
	} while (!signal_pending(current) && w_ptr == r_ptr);

	pr_debug("w_ptr = %d, r_ptr = %d, ov_flg = %d, *pos = %d\n",
		w_ptr, r_ptr, ov_flg, (unsigned int)*pos);

	pSData->w_ptr = w_ptr;
	pSData->r_ptr = r_ptr;
	pSData->ov_flg = ov_flg;

	if (signal_pending(current)) {
		pr_debug("BREAK w_ptr = %d, r_ptr = %d, ov_flg = %d\n",
			w_ptr, r_ptr, ov_flg);
		spin_lock_irqsave(&hw_logger_spinlock, flags);
		gpSData->r_ptr = U32_MAX;
		spin_unlock_irqrestore(&hw_logger_spinlock, flags);
		/* free here and return NULL, seq will stop */
		kfree(pSData);
		return NULL;
	}

	return pSData;
}

/**
 * move the iterator forward to the next position in the sequence
 */
static void *seq_next(struct seq_file *s, void *v, loff_t *pos)
{
	struct hw_logger_seq_data *pSData = v;
	unsigned long flags;

	pr_debug(
		"w_ptr = %d, r_ptr = %d, ov_flg = %d, *pos = %d\n",
		pSData->w_ptr, pSData->r_ptr,
		pSData->ov_flg, (unsigned int)*pos);

	pSData->r_ptr = (pSData->r_ptr + HWLOG_LINE_MAX_LENS) % LOCAL_LOG_SIZE;
	spin_lock_irqsave(&hw_logger_spinlock, flags);
	g_log.norm_mode.r_ptr = pSData->r_ptr;
	/* just prevent warning */
	*pos = pSData->r_ptr + 1;
	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	if (pSData->r_ptr != pSData->w_ptr)
		return pSData;

	pr_debug(
		"END norm_log.w_ptr = %d, norm_log.r_ptr = %d, lock_log.ov_flg = %d\n",
		g_log.norm_mode.w_ptr, g_log.norm_mode.r_ptr,
		g_log.lock_mode.ov_flg);

	kfree(pSData);
	return NULL;
}

static void *seq_nextl(struct seq_file *s, void *v, loff_t *pos)
{
	struct hw_logger_seq_data *pSData = v, *gpSData;
	unsigned long flags;

	if (pSData->nonblock)
		gpSData = &g_log.mobile_lock_mode;
	else
		gpSData = &g_log.lock_mode;

	pr_debug(
		"w_ptr = %d, r_ptr = %d, ov_flg = %d, nonblock = %d, *pos = %d\n",
		pSData->w_ptr, pSData->r_ptr,
		pSData->ov_flg, pSData->nonblock, (unsigned int)*pos);

	pSData->r_ptr = (pSData->r_ptr + HWLOG_LINE_MAX_LENS) % LOCAL_LOG_SIZE;
	spin_lock_irqsave(&hw_logger_spinlock, flags);
	gpSData->r_ptr = pSData->r_ptr;
	gpSData->not_rd_sz -= HWLOG_LINE_MAX_LENS;
	/* just prevent warning */
	*pos = pSData->r_ptr + 1;
	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	if (pSData->r_ptr != pSData->w_ptr)
		return pSData;

	pr_debug(
		"END gpSData w_ptr = %d, r_ptr = %d, nonblock = %d, ov_flg = %d\n",
		gpSData->w_ptr, gpSData->r_ptr, gpSData->nonblock,
		gpSData->ov_flg);

	kfree(pSData);
	return NULL;
}

/**
 * stop() is called when iteration is complete (clean up)
 */
static void seq_stop(struct seq_file *s, void *v)
{
	kfree(v);
}

/**
 * success return 0, otherwise return error code
 */
static int seq_show(struct seq_file *s, void *v)
{
	struct hw_logger_seq_data *pSData = v;
	static unsigned int prevIsBinary;

#ifdef HW_LOG_DEBUG
	pr_debug("(%04d)(%d) %s", pSData->r_ptr,
		(int)strlen(local_log_buf + pSData->r_ptr), local_log_buf + pSData->r_ptr);
#endif

	if ((local_log_buf[pSData->r_ptr] == 0xA5) &&
		(local_log_buf[pSData->r_ptr+1] == 0xA5)) {
		prevIsBinary = 1;
		seq_write(s, local_log_buf + pSData->r_ptr, HWLOG_LINE_MAX_LENS);
	} else {
		if (prevIsBinary)
			seq_puts(s, "\n");
		prevIsBinary = 0;
		/*
		 * force null-terminated
		 * prevent overflow from printing non-string content
		 */
		*(local_log_buf + pSData->r_ptr + HWLOG_LINE_MAX_LENS - 1) = '\0';
		seq_printf(s, "%s",
			local_log_buf + pSData->r_ptr);
	}

	return 0;
}

static unsigned int seq_poll(struct file *file, poll_table *wait)
{
	unsigned int ret = 0;

	if (!(file->f_mode & FMODE_READ))
		return ret;

	/* force flush last hw buffer */
	hw_logger_copy_buf();

	poll_wait(file, &wq_data.apusys_hwlog_wait, wait);

	if (g_log.mobile_lock_mode.r_ptr != buf_track.__loc_log_w_ofs)
		ret = POLLIN | POLLRDNORM;

	return ret;
}

static const struct seq_operations seq_ops = {
	.start = seq_start,
	.next  = seq_next,
	.stop  = seq_stop,
	.show  = seq_show
};

static const struct seq_operations seq_ops_lock = {
	.start = seq_startl,
	.next  = seq_nextl,
	.stop  = seq_stop,
	.show  = seq_show
};

static int debug_sqopen_lock(struct inode *inode, struct file *file)
{
	return seq_open(file, &seq_ops_lock);
}

static int debug_sqopen(struct inode *inode, struct file *file)
{
	return seq_open(file, &seq_ops);
}

static void clear_local_log_buf(void)
{
	unsigned long flags;

	mutex_lock(&hw_logger_mutex);

	memset(local_log_buf, 0, LOCAL_LOG_SIZE);

	spin_lock_irqsave(&hw_logger_spinlock, flags);
	buf_track.__loc_log_w_ofs = 0;
	buf_track.__loc_log_ov_flg = 0;

	g_log.norm_mode.w_ptr = 0;
	g_log.norm_mode.r_ptr = U32_MAX;
	g_log.norm_mode.ov_flg = 0;
	g_log.norm_mode.not_rd_sz = 0;
	g_log.lock_mode.w_ptr = 0;
	g_log.lock_mode.r_ptr = U32_MAX;
	g_log.lock_mode.ov_flg = 0;
	g_log.lock_mode.not_rd_sz = 0;

	g_log.mobile_lock_mode.not_rd_sz = 0;
	spin_unlock_irqrestore(&hw_logger_spinlock, flags);

	mutex_unlock(&hw_logger_mutex);
}

static ssize_t debug_write(struct file *file,
		const char __user *buffer, size_t count, loff_t *pos)
{
	char buf[DBG_WRITE_BUFSIZE];

	if (*pos > 0 || count > DBG_WRITE_BUFSIZE)
		return -EFAULT;

	if (copy_from_user(buf, buffer, count))
		return -EFAULT;

	buf[DBG_WRITE_BUFSIZE - 1] = '\0';

	pr_info("cmd = %s\n", buf);

	if (!strncmp(buf, CLEAR_LOG_CMD, strlen(CLEAR_LOG_CMD)))
		clear_local_log_buf();

	return count;
}

static const struct file_operations hw_loggerSeqLog_ops = {
	.open    = debug_sqopen,
	.read    = seq_read,
	.write   = debug_write,
	.llseek  = seq_lseek,
	.release = seq_release
};

static const struct file_operations hw_loggerSeqLogL_ops = {
	.open    = debug_sqopen_lock,
	.poll    = seq_poll,
	.read    = seq_read,
	.write   = debug_write,
	.llseek  = seq_lseek,
	.release = seq_release
};

static int aov_seq_show(struct seq_file *s, void *v)
{
	if (hw_log_buf.aov_hw_log_buf) {
		dma_sync_single_for_cpu(
			hw_logger_dev, hw_log_buf.aov_hw_log_buf_dma_addr,
			aov_log_buf_sz, DMA_FROM_DEVICE);
		seq_write(s, hw_log_buf.aov_hw_log_buf, HWLOGR_LOG_SIZE);
	}

	return 0;
}

static int aov_log_sqopen(struct inode *inode, struct file *file)
{
	return single_open(file, aov_seq_show, NULL);
}

static const struct file_operations aov_log_ops = {
	.open		= aov_log_sqopen,
	.read		= seq_read,
	.llseek		= seq_lseek,
	.release	= single_release
};

static void hw_logger_remove_debugfs(struct device *dev)
{
	if (log_root)
		debugfs_remove_recursive(log_root);
}

static int hw_logger_create_debugfs(struct device *dev)
{
	struct dentry *log_devinfo;
	struct dentry *log_devattr;
	struct dentry *log_seqlog;
	struct dentry *log_seqlogL;
	struct dentry *log_aov_log;
	int ret = 0;

	log_root = debugfs_create_dir(APUSYS_HWLOGR_DIR, NULL);
	ret = IS_ERR_OR_NULL(log_root);
	if (ret) {
		pr_err("create dir fail (%d)\n", ret);
		goto out;
	}

	/* create device table info */
	log_devinfo = debugfs_create_file("log", 0440,
		log_root, NULL, &apusys_debug_fops);
	ret = IS_ERR_OR_NULL(log_devinfo);
	if (ret) {
		pr_err("create devinfo fail (%d)\n", ret);
		goto out;
	}

	log_seqlog = debugfs_create_file("seq_log", 0440,
		log_root, NULL, &hw_loggerSeqLog_ops);
	ret = IS_ERR_OR_NULL(log_seqlog);
	if (ret) {
		pr_err("create seqlog fail (%d)\n", ret);
		goto out;
	}

	log_seqlogL = debugfs_create_file("seq_logl", 0440,
		log_root, NULL, &hw_loggerSeqLogL_ops);
	ret = IS_ERR_OR_NULL(log_seqlogL);
	if (ret) {
		pr_err("create seqlogL fail (%d)\n", ret);
		goto out;
	}

	log_aov_log = debugfs_create_file("aov_log", 0440,
		log_root, NULL, &aov_log_ops);
	ret = IS_ERR_OR_NULL(log_aov_log);
	if (ret) {
		pr_err("create aov_log fail (%d)\n", ret);
		goto out;
	}

	log_devattr = debugfs_create_file("attr", 0440,
		log_root, NULL, &hw_logger_attr_fops);

	ret = IS_ERR_OR_NULL(log_devattr);
	if (ret) {
		pr_err("create attr fail (%d)\n", ret);
		goto out;
	}

	return 0;

out:
	hw_logger_remove_debugfs(dev);
	return ret;
}

static int hw_logger_memmap(struct platform_device *pdev)
{
	int ret = 0;

	apu_logtop = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR((void const *)apu_logtop)) {
		pr_err("apu_logtop remap base fail\n");
		ret = -ENOMEM;
	}

	return ret;
}

static int hw_logger_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	int ret = 0;

	pr_info("%s ++\n", __func__);

	hw_logger_dev = dev;

	init_waitqueue_head(&wq_data.apusys_hwlog_wait);

	ret = hw_logger_create_debugfs(dev);
	if (ret) {
		pr_err("hw_logger_create_debugfs fail\n");
		goto remove_debugfs;
	}

	ret = hw_logger_memmap(pdev);
	if (ret) {
		pr_err("hw_logger_ioremap fail\n");
		goto remove_ioremap;
	}

	ret = hw_logger_buf_alloc(dev);
	if (ret) {
		pr_err("hw_logger_buf_alloc fail\n");
		goto remove_hw_log_buf;
	}
#ifdef HW_LOG_ISR
	ret = devm_request_threaded_irq(dev, platform_get_irq_byname(pdev, "apu_logtop"),
			NULL, apu_logtop_irq_handler, IRQF_ONESHOT, pdev->name, NULL);
	if (ret) {
		pr_err("failed to request IRQ (%d)\n", ret);
		goto remove_hw_log_buf;
	}
#endif

	/* Used for deep idle enter */
	wq_data.apusys_hwlog_wq = create_workqueue("apusys_hwlog_wq");
	INIT_WORK(&wq_data.apusys_hwlog_task, apu_logtop_copy_buf_wq);

	pr_info("%s --\n", __func__);

	return 0;

remove_hw_log_buf:
	kfree(hw_log_buf.hw_log_buf);
	hw_log_buf.hw_log_buf = NULL;
	kfree(local_log_buf);
	local_log_buf = NULL;

remove_ioremap:
	if (apu_logtop) {
		iounmap(apu_logtop);
		apu_logtop = NULL;
	}

remove_debugfs:
	hw_logger_remove_debugfs(dev);

	pr_err("hw_logger probe error!!\n");

	return ret;
}

static int hw_logger_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	flush_workqueue(wq_data.apusys_hwlog_wq);
	destroy_workqueue(wq_data.apusys_hwlog_wq);
	hw_logger_remove_debugfs(dev);
	dma_unmap_single(dev, hw_log_buf.hw_log_buf_dma_addr, HWLOGR_LOG_SIZE, DMA_FROM_DEVICE);

	kfree(hw_log_buf.hw_log_buf);
	hw_log_buf.hw_log_buf = NULL;
	kfree(local_log_buf);
	local_log_buf = NULL;

	if (hw_log_buf.aov_hw_log_buf) {
		dma_unmap_single(dev, hw_log_buf.aov_hw_log_buf_dma_addr, aov_log_buf_sz, DMA_FROM_DEVICE);
		kfree(hw_log_buf.aov_hw_log_buf);
		hw_log_buf.aov_hw_log_buf = NULL;
	}

	iounmap(apu_logtop);
	apu_logtop = NULL;

	return 0;
}

static const struct of_device_id apusys_hw_logger_of_match[] = {
	{ .compatible = "mediatek,apusys-hw-logger"},
	{},
};

static struct platform_driver hw_logger_driver = {
	.probe = hw_logger_probe,
	.remove = hw_logger_remove,
	.driver = {
		.name = HW_LOGGER_DEV_NAME,
		.of_match_table = of_match_ptr(apusys_hw_logger_of_match),
	}
};

static int __init hw_logger_init(void)
{
	int ret = 0;

	ret = platform_driver_register(&hw_logger_driver);
	if (ret != 0) {
		pr_err("failed to register hw_logger driver");
		return -ENODEV;
	}

	return ret;
}

static void __exit hw_logger_exit(void)
{
	platform_driver_unregister(&hw_logger_driver);
}

module_init(hw_logger_init);
module_exit(hw_logger_exit);
MODULE_DESCRIPTION("APU Hardware Logger Driver");
MODULE_LICENSE("GPL v2");