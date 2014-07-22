#include <linux/mutex.h>
#include <linux/mm.h>
#include <linux/slab.h>

#define LOG_TAG "vpu_mem_pool"

/*#include "list.h"*/
/*#include "atomic.h"*/
/*#include "classmagic.h"*/
#include "vpu_mem_pool.h"
#include "tsemaphore.h"
#include "../include/vpu_mem.h"
#include "vpu_dma_buf.h"

struct vpu_memory_block {
	struct list_head lnk_status;	/* link to used or free list*/
	int mem_hdl;
	atomic_t ref;
	struct vpumem_linear *dmabuf;
};

static struct vpu_dmabuf_dev *dmabuf_dev;

/*#define VPU_MBLK_DEBUG*/
#define VPU_MBLK_WARNING
#define VPU_MBLK_INFO
#define VPU_MBLK_ERROR

#ifdef VPU_MBLK_DEBUG
#define MBLK_DBG(fmt, args...)	\
	pr_info("%s:%d: " fmt, \
		__func__, __LINE__, ## args)
#else
#define MBLK_DBG(fmt, args...)
#endif

#ifdef VPU_MBLK_ERROR
#define MBLK_ERR(fmt, args...)	\
	pr_info("ERROR, pid %d, %s:%d: " fmt, \
		current->pid, __func__, __LINE__, ## args)
#else
#define MBLK_ERR(fmt, args...)
#endif

#ifdef VPU_MBLK_WARNING
#define MBLK_WRN(fmt, args...)	\
	pr_info("WARNING, pid %d, %s:%d: " fmt, \
		current->pid, __func__, __LINE__, ## args);
#else
#define MBLK_WRN(fmt, args...)
#endif

#ifdef VPU_MBLK_INFO
#define MBLK_INF(fmt, args...)	\
	pr_info("pid %d, %s:%d: " fmt, \
		current->pid, __func__, __LINE__, ## args);
#else
#define MBLK_INF(fmt, args...)
#endif

#define VPU_MEM_POOL_INIT_MAGIC  0x4C4A46

#define assert(expr)          do {} while (0)

struct vpu_display_mem_pool_impl {
	vpu_display_mem_pool_fileds struct list_head used_list;
	struct list_head free_list;
	/* pool list access mutex */
	struct mutex list_mutex;
	atomic_t used_cnt;
	atomic_t init;
	struct tsem_t acq_sem;
	int version;
};

static int inc_used_memory_handle_ref(struct vpu_display_mem_pool *p,
	int mem_hdl)
{
	struct vpu_memory_block *mblk, *n;
	struct vpu_display_mem_pool_impl *p_mempool =
		(struct vpu_display_mem_pool_impl *)p;

	assert(p_mempool);

	mutex_lock(&p_mempool->list_mutex);

	list_for_each_entry_safe(mblk, n, &p_mempool->used_list, lnk_status) {
		if (mblk->mem_hdl == mem_hdl) {
			MBLK_DBG("used memblk (fd = %d, ref = %d) find out\n",
				 mblk->mem_hdl, atomic_read(&mblk->ref));

			atomic_inc(&mblk->ref);

			mutex_unlock(&p_mempool->list_mutex);

			return 0;
		}
	}

	mutex_unlock(&p_mempool->list_mutex);

	MBLK_ERR("used memory block (fd = %d) absent in list\n", mem_hdl);

	return -1;
}

static int put_used_memory_handle(struct vpu_display_mem_pool *p, int mem_hdl)
{
	struct vpu_memory_block *mblk, *n;
	struct vpu_display_mem_pool_impl *p_mempool =
		(struct vpu_display_mem_pool_impl *)p;

	assert(p_mempool);

	mutex_lock(&p_mempool->list_mutex);

	list_for_each_entry_safe(mblk, n, &p_mempool->used_list, lnk_status) {
		if (mblk->mem_hdl == mem_hdl) {
			MBLK_DBG("used memblk (fd = %d, ref = %d) find out\n",
				 mblk->mem_hdl, atomic_read(&mblk->ref));

			atomic_dec(&mblk->ref);
			if (0 == atomic_read(&mblk->ref)) {
				MBLK_DBG("memory block (fd = %d) exhause\n",
					 mblk->mem_hdl);

				list_del_init(&mblk->lnk_status);
				list_add_tail(&mblk->lnk_status,
					      &p_mempool->free_list);

				atomic_dec(&p_mempool->used_cnt);
				tsem_up(&p_mempool->acq_sem);
			}

			mutex_unlock(&p_mempool->list_mutex);

			return 0;
		}
	}

	mutex_unlock(&p_mempool->list_mutex);

	MBLK_ERR("used memory block (fd = %d) absent in list\n", mem_hdl);

	return -1;
}

static int get_free_memory_num(struct vpu_display_mem_pool *p)
{
	struct vpu_display_mem_pool_impl *p_mempool =
		(struct vpu_display_mem_pool_impl *)p;
	int num = 0;
	assert(p_mempool);
	mutex_lock(&p_mempool->list_mutex);
	if (p_mempool->version == 1)
		num = tsem_read(&p_mempool->acq_sem);
	else
		num = 1;
	mutex_unlock(&p_mempool->list_mutex);
	return num;
}

static struct vpu_memory_block *create_memblk_from_vpumem(
	struct vpumem_linear *dmabuf);
static int commit_memory_handle(struct vpu_display_mem_pool *p,
	int fd, int size)
{
	struct vpu_memory_block *mblk;
	struct vpu_display_mem_pool_impl *p_mempool =
		(struct vpu_display_mem_pool_impl *)p;
	struct vpumem_linear *dmabuf = NULL;
	int ret = 0;

	MBLK_DBG("In\n");

	assert(p_mempool);

	ret = dmabuf_dev->map(dmabuf_dev, fd, size, &dmabuf);
	if (ret) {
		MBLK_ERR("dma-buf map failed\n");
		return -1;
	}
	mblk = create_memblk_from_vpumem(dmabuf);

	if (mblk != NULL) {
		mutex_lock(&p_mempool->list_mutex);
		list_add_tail(&mblk->lnk_status, &p_mempool->free_list);
		mutex_unlock(&p_mempool->list_mutex);
		tsem_up(&p_mempool->acq_sem);
	} else {
		return -1;
	}

	MBLK_DBG("Success\n");

	return 0;
}

static struct vpu_memory_block *create_memblk_from_vpumem(
	struct vpumem_linear *dmabuf)
{
	struct vpu_memory_block *memblk =
	    kzalloc(sizeof(struct vpu_memory_block), GFP_KERNEL);

	if (memblk == NULL) {
		MBLK_ERR("malloc memory block failed\n");
		return NULL;
	}

	atomic_set(&memblk->ref, 0);
	memblk->mem_hdl = dmabuf_dev->get_fd(dmabuf);
	memblk->dmabuf = dmabuf;

	INIT_LIST_HEAD(&memblk->lnk_status);

	return memblk;
}

static void *get_free_memory_vpumem(struct vpu_display_mem_pool *p)
{
	struct vpu_memory_block *mblk, *n;
	struct vpu_display_mem_pool_impl *p_mempool =
		(struct vpu_display_mem_pool_impl *)p;

	assert(p_mempool);

	MBLK_DBG("In\n");

	if (atomic_read(&p_mempool->init) != VPU_MEM_POOL_INIT_MAGIC) {
		MBLK_ERR("memory pool pre-init\n");
		return NULL;
	}

	if (-ETIMEDOUT == tsem_timed_down(&p_mempool->acq_sem, 1000)) {
		MBLK_ERR("timeout when acquire memory handle\n");
		return NULL;
	}

	mutex_lock(&p_mempool->list_mutex);
	list_for_each_entry_safe(mblk, n, &p_mempool->free_list, lnk_status) {
		if (mblk) {
			MBLK_DBG("memory block (fd = %d) available\n",
				 mblk->mem_hdl);

			list_del_init(&mblk->lnk_status);
			list_add_tail(&mblk->lnk_status, &p_mempool->used_list);

			atomic_inc(&p_mempool->used_cnt);

			atomic_inc(&mblk->ref);
			mutex_unlock(&p_mempool->list_mutex);
			return (void *)mblk->dmabuf;
		}
	}

	mutex_unlock(&p_mempool->list_mutex);

	MBLK_WRN("close vpu memory pool when acquire memory handle\n");

	return NULL;
}

static int reset_vpu_mem_pool(struct vpu_display_mem_pool *p)
{
	struct vpu_memory_block *mblk, *n;
	struct vpu_display_mem_pool_impl *p_mempool =
		(struct vpu_display_mem_pool_impl *)p;

	MBLK_DBG("In\n");

	assert(p_mempool);

	if (atomic_read(&p_mempool->used_cnt) > 0)
		MBLK_WRN("reset vpu memory pool when %d handle still\n",
			 atomic_read(&p_mempool->used_cnt));

	atomic_set(&p_mempool->used_cnt, 0);
	tsem_up(&p_mempool->acq_sem);
	tsem_reset(&p_mempool->acq_sem);

	list_for_each_entry_safe(mblk, n, &p_mempool->free_list, lnk_status) {
		if (mblk) {
			dmabuf_dev->unmap(dmabuf_dev, mblk->dmabuf);
			list_del_init(&mblk->lnk_status);
			kfree(mblk);
		}
	}

	INIT_LIST_HEAD(&p_mempool->free_list);
	INIT_LIST_HEAD(&p_mempool->used_list);

	MBLK_DBG("reset vpu memory pool success\n");

	return 0;
}

struct vpu_display_mem_pool *open_vpu_memory_pool()
{
	struct vpu_display_mem_pool_impl *p_mempool =
	    kzalloc(sizeof(struct vpu_display_mem_pool_impl), GFP_KERNEL);

	if (p_mempool == NULL)
		return NULL;

	if (dmabuf_dev == NULL) {
		if (0 > vpu_dmabuf_open(4096, &dmabuf_dev, "inneralloc")) {
			MBLK_ERR("Open dmabuf device failed\n");
			return NULL;
		}
	}

	atomic_set(&p_mempool->used_cnt, 0);
	tsem_init(&p_mempool->acq_sem, 0);

	mutex_init(&p_mempool->list_mutex);

	INIT_LIST_HEAD(&p_mempool->free_list);
	INIT_LIST_HEAD(&p_mempool->used_list);

	p_mempool->commit_hdl = commit_memory_handle;
	p_mempool->get_free = get_free_memory_vpumem;
	p_mempool->put_used = put_used_memory_handle;
	p_mempool->inc_used = inc_used_memory_handle_ref;
	p_mempool->reset = reset_vpu_mem_pool;
	p_mempool->get_unused_num = get_free_memory_num;

	p_mempool->version = 1;

	atomic_set(&p_mempool->init, VPU_MEM_POOL_INIT_MAGIC);

	MBLK_DBG("success\n");

	return (struct vpu_display_mem_pool *)p_mempool;
}

void close_vpu_memory_pool(struct vpu_display_mem_pool *p)
{
	struct vpu_memory_block *mblk, *n;
	struct vpu_display_mem_pool_impl *p_mempool =
		(struct vpu_display_mem_pool_impl *)p;
	int trycnt = 50;

	MBLK_DBG("vpu memory pool destructure\n");

	assert(p_mempool);

	mutex_lock(&p_mempool->list_mutex);
	/* memory from external allocator;*/
	list_for_each_entry_safe(mblk, n, &p_mempool->free_list, lnk_status) {
		if (mblk) {
			list_del_init(&mblk->lnk_status);
			dmabuf_dev->unmap(dmabuf_dev, mblk->dmabuf);
			kfree(mblk);
		}
	}

	if (atomic_read(&p_mempool->used_cnt) > 0 && trycnt-- > 0) {
		MBLK_WRN("close vpu memory pool\n");
		MBLK_WRN("when %d memory handle still in used\n",
			 atomic_read(&p_mempool->used_cnt));
	}

	mutex_unlock(&p_mempool->list_mutex);

	tsem_up(&p_mempool->acq_sem);
	tsem_deinit(&p_mempool->acq_sem);

	atomic_set(&p_mempool->init, 0);
	/*mutex_destroy(&p_mempool->list_mutex);*/

	kfree(p_mempool);

	MBLK_INF("\n");
}

#ifdef VPU_MEMORY_BLOCK_TEST

#include <pthread.h>
#include <stdlib.h>
#include <sys/time.h>

static int64_t _get_time()
{
	struct timeval now;
	gettimeofday(&now, NULL);
	return ((int64_t) now.tv_sec) * 1000000 + ((int64_t) now.tv_usec);
}

void *mem_consumer_thread(void *param)
{
	int i = 0;
	struct vpu_display_mem_pool *pool =
		(struct vpu_display_mem_pool *)param;

	unsigned int randomnum;
	int us;

	srand((unsigned int)(time(NULL)));
	randomnum = rand();

	us = randomnum * 10 / RAND_MAX + 1;

	while (i++ < 10) {
		struct vpumem_linear *dmabuf;
		int hdl;

		dmabuf = (struct vpumem_linear *)pool->get_free(pool);
		hdl = dmabuf_dev->get_fd(dmabuf);

		MBLK_DBG("thread [%d] get handle %d\n", us, hdl);

		usleep(us * 10);

		pool->inc_used(pool, hdl);

		usleep(us * 10);

		MBLK_DBG("thread [%d] put handle %d\n", us, hdl);

		pool->put_used(pool, hdl);
		pool->put_used(pool, hdl);
	}

	return NULL;
}

int main(int argc, char **argv)
{
	int i;
	int hdl[20];
	pthread_t tr[5];
	struct vpu_display_mem_pool *pool;
	int64_t intime, outtime;

	pool = open_vpu_memory_pool();
	if (pool == NULL)
		return -1;

	for (i = 0; i < 20; i++) {
		hdl[i] = i;
		commit_memory_handle(pool, hdl[i]);
	}

	for (i = 0; i < 5; i++)
		pthread_create(&tr[i], NULL, mem_consumer_thread, pool);

	for (i = 0; i < 5; i++)
		pthread_join(tr[i], NULL);

#if !ENABLE_VPU_MEMORY_POOL_ALLOCATOR
	close_vpu_memory_pool(pool);
#else
	release_vpu_memory_pool_allocator(pool);
#endif

	return 0;
}
#endif
