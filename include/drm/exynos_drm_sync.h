#ifndef _EXYNOS_DRM_SYNC_H_
#define _EXYNOS_DRM_SYNC_H_

#include <linux/fence.h>
#include <linux/reservation.h>
#include <linux/atomic.h>
#include <linux/workqueue.h>
#include <linux/completion.h>

int exynos_fence_new(unsigned int context,
			unsigned seqno,
			struct fence **pfence);

static inline void fence_signal_and_put(struct fence **fence)
{
	if (*fence) {
		fence_signal(*fence);
		fence_put(*fence);
		*fence = NULL;
	}
}

struct reservation_cb;

struct reservation_fence_cb {
	struct fence_cb base;
	struct reservation_cb *parent;
	struct fence *fence;
};

typedef void (*reservation_cb_func_t)(struct reservation_cb *rcb,
					void *context);

struct reservation_cb {
	struct work_struct work;
	struct completion compl;
	struct reservation_fence_cb **fence_cbs;
	unsigned num_fence_cbs;
	atomic_t count;
	void *context;
	reservation_cb_func_t func;
};

/**
 * Initialize reservation callback
 * @rcb: reservation callback structure to initialize
 * @func: function to call when complete, could be NULL if intended to use with wait
 * @context: parameter to call func with
 */
void
reservation_cb_init(struct reservation_cb *rcb,
			reservation_cb_func_t func,
			void *context);

/**
 * Add fences from reservation object to callback
 * @rcb: reservation callback structure
 * @resv: reservation object
 * @exclusive: (for exclusive wait) when true add all fences, otherwise only exclusive fence
 */
int
reservation_cb_add(struct reservation_cb *rcb,
			struct reservation_object *resv,
			bool exclusive);

/**
 * Finish adding fences
 * @rcb: reservation callback structure
 */
void
reservation_cb_done(struct reservation_cb *rcb);

/**
 * Wait for all fences in callback. Use for synchronous wait.
 * @rcb: reservation callback structure
 */
int
reservation_cb_wait(struct reservation_cb *rcb, bool interruptible);

/**
 * Cleanup reservation callback structure
 * @rcb: reservation callback structure
 */
void
reservation_cb_fini(struct reservation_cb *rcb);

void add_reservation(struct reservation_object *resv,
			struct reservation_object **resvs,
			unsigned long *excl_resvs_bitmap,
			unsigned int *num_resvs, bool exclusive);

int lock_reservations(struct reservation_object **resvs,
			unsigned int num_resvs, struct ww_acquire_ctx *ctx);

void unlock_reservations(struct reservation_object **resvs,
				unsigned int num_resvs,
				struct ww_acquire_ctx *ctx);

#endif
