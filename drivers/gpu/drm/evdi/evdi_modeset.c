/*
 * Copyright (C) 2012 Red Hat
 * Copyright (c) 2015 - 2016 DisplayLink (UK) Ltd.
 *
 * Based on parts on udlfb.c:
 * Copyright (C) 2009 its respective authors
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License v2. See the file COPYING in the main directory of this archive for
 * more details.
 */

#include <drm/drmP.h>
#include <drm/drm_atomic.h>
#include <drm/drm_crtc.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_plane_helper.h>
#include <drm/drm_atomic_helper.h>
#include <uapi/drm/evdi_drm.h>
#include "evdi_drv.h"
#include "evdi_cursor.h"

#define EVDI_CURSOR_W 64
#define EVDI_CURSOR_H 64
#define EVDI_CURSOR_BUF (EVDI_CURSOR_W * EVDI_CURSOR_H)

struct evdi_atomic_work {
	struct work_struct work;
	struct drm_atomic_state *state;
};

static void evdi_crtc_dpms(struct drm_crtc *crtc, int mode)
{
	struct evdi_device *evdi = crtc->dev->dev_private;

	evdi_painter_dpms_notify(evdi, mode);
}

static bool evdi_crtc_mode_fixup(
			__always_unused struct drm_crtc *crtc,
			__always_unused const struct drm_display_mode *mode,
			__always_unused struct drm_display_mode *adjusted_mode)
{
	return true;
}

static void evdi_crtc_disable(struct drm_crtc *crtc)
{
	EVDI_CHECKPT();
	evdi_crtc_dpms(crtc, DRM_MODE_DPMS_OFF);
}

static void evdi_crtc_destroy(struct drm_crtc *crtc)
{
	EVDI_CHECKPT();
	drm_crtc_cleanup(crtc);
	kfree(crtc);
}

static void evdi_crtc_prepare(struct drm_crtc *crtc)
{
}

static void evdi_crtc_commit(struct drm_crtc *crtc)
{
	EVDI_CHECKPT();
	evdi_crtc_dpms(crtc, DRM_MODE_DPMS_ON);
}

static void evdi_crtc_set_nofb(struct drm_crtc *crtc)
{
}

static void evdi_crtc_atomic_flush(struct drm_crtc *crtc,
				   struct drm_crtc_state *old_state)
{
	struct drm_crtc_state *state = crtc->state;
	struct evdi_device *evdi = crtc->dev->dev_private;
	unsigned long flags;

	if (!state->enable)
		return;

	if (state->mode_changed)
		evdi_painter_mode_changed_notify(evdi, &state->adjusted_mode);

	evdi_painter_send_update_ready_if_needed(evdi);

	spin_lock_irqsave(&crtc->dev->event_lock, flags);

	if (state->event != NULL) {
		drm_crtc_send_vblank_event(crtc, state->event);
		state->event = NULL;
	}
	if (old_state->event != NULL) {
		drm_crtc_send_vblank_event(crtc, old_state->event);
		old_state->event = NULL;
	}

	spin_unlock_irqrestore(&crtc->dev->event_lock, flags);
}

static struct drm_crtc_helper_funcs evdi_helper_funcs = {
	.mode_set_nofb  = evdi_crtc_set_nofb,
	.atomic_flush   = evdi_crtc_atomic_flush,

	.dpms           = evdi_crtc_dpms,
	.mode_fixup     = evdi_crtc_mode_fixup,
	.mode_set       = drm_helper_crtc_mode_set,
	.prepare        = evdi_crtc_prepare,
	.commit         = evdi_crtc_commit,
	.disable        = evdi_crtc_disable
};


static const struct drm_crtc_funcs evdi_crtc_funcs = {
	.reset                  = drm_atomic_helper_crtc_reset,
	.destroy                = evdi_crtc_destroy,
	.set_config             = drm_atomic_helper_set_config,
	.page_flip              = drm_atomic_helper_page_flip,
	.set_property           = drm_atomic_helper_crtc_set_property,
	.atomic_duplicate_state = drm_atomic_helper_crtc_duplicate_state,
	.atomic_destroy_state   = drm_atomic_helper_crtc_destroy_state,
};

static void evdi_plane_atomic_update(struct drm_plane *plane,
				     struct drm_plane_state *old_state) {
	if (plane && plane->state && plane->state->fb &&
	    plane->dev && plane->dev->dev_private) {
		struct drm_plane_state *state = plane->state;
		struct drm_framebuffer *fb = state->fb;
		struct evdi_framebuffer *efb = to_evdi_fb(fb);
		struct evdi_device *evdi = plane->dev->dev_private;

		const struct drm_clip_rect rect = {
			0, 0, fb->width, fb->height
		};

		evdi_painter_mark_dirty(evdi, &rect);

		if (state->fb != old_state->fb) {
			evdi_painter_set_new_scanout_buffer(evdi, efb);
			evdi_painter_commit_scanout_buffer(evdi);
		}
	}
}

void evdi_cursor_atomic_get_rect(struct drm_clip_rect *rect,
				 struct drm_plane_state *state)
{
	rect->x1 = (state->crtc_x < (EVDI_CURSOR_W/2)
		 ? 0 : (state->crtc_x - (EVDI_CURSOR_W/2)));
	rect->y1 = (state->crtc_y < (EVDI_CURSOR_H/2)
		 ? 0 : (state->crtc_y - (EVDI_CURSOR_H/2)));
	rect->x2 = state->crtc_x + (EVDI_CURSOR_W/2);
	rect->y2 = state->crtc_y + (EVDI_CURSOR_H/2);
}

static void evdi_cursor_atomic_update(struct drm_plane *plane,
				      struct drm_plane_state *old_state)
{
	if (plane && plane->state && plane->dev && plane->dev->dev_private) {
		struct drm_plane_state *state = plane->state;
		struct evdi_device *evdi = plane->dev->dev_private;
		struct evdi_framebuffer *cursor_efb = to_evdi_fb(state->fb);

		struct drm_clip_rect old_rect;
		struct drm_clip_rect rect;

		mutex_lock(&plane->dev->struct_mutex);

		evdi_cursor_move(state->crtc_x, state->crtc_y, evdi->cursor);

		if (state->fb != old_state->fb) {
			if (cursor_efb != NULL)
				evdi_cursor_download(evdi->cursor, cursor_efb);

			evdi_cursor_enable(evdi->cursor, cursor_efb != NULL);
		}

		mutex_unlock(&plane->dev->struct_mutex);

		evdi_cursor_atomic_get_rect(&old_rect, old_state);
		evdi_cursor_atomic_get_rect(&rect, state);

		evdi_painter_mark_dirty(evdi, &old_rect);
		evdi_painter_mark_dirty(evdi, &rect);
	}
}

static const struct drm_plane_helper_funcs evdi_plane_helper_funcs = {
	.atomic_update = evdi_plane_atomic_update
};

static const struct drm_plane_helper_funcs evdi_cursor_helper_funcs = {
	.atomic_update = evdi_cursor_atomic_update
};

static const struct drm_plane_funcs evdi_plane_funcs = {
	.update_plane = drm_atomic_helper_update_plane,
	.disable_plane = drm_atomic_helper_disable_plane,
	.destroy = drm_plane_cleanup,
	.reset = drm_atomic_helper_plane_reset,
	.atomic_duplicate_state = drm_atomic_helper_plane_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_plane_destroy_state,
};

static const uint32_t formats[] = {
	DRM_FORMAT_XRGB8888,
	DRM_FORMAT_ARGB8888,
};

static struct drm_plane *evdi_create_plane(
		struct drm_device *dev,
		enum drm_plane_type type,
		const struct drm_plane_helper_funcs *helper_funcs)
{
	struct drm_plane *plane;
	int ret;

	plane = kzalloc(sizeof(*plane), GFP_KERNEL);
	if (plane == NULL) {
		EVDI_ERROR("Failed to allocate primary plane\n");
		return NULL;
	}
	plane->format_default = true;

	ret = drm_universal_plane_init(dev,
				       plane,
				       0xFF,
				       &evdi_plane_funcs,
				       formats,
				       ARRAY_SIZE(formats),
				       NULL, 0,
				       type, NULL);
	if (ret) {
		EVDI_ERROR("Failed to initialize primary plane\n");
		kfree(plane);
		return NULL;
	}

	drm_plane_helper_add(plane, helper_funcs);

	return plane;
}

static int evdi_crtc_init(struct drm_device *dev)
{
	struct drm_crtc *crtc = NULL;
	struct drm_plane *primary = NULL, *cursor = NULL;
	int status = 0;

	EVDI_CHECKPT();
	crtc = kzalloc(sizeof(struct drm_crtc), GFP_KERNEL);
	if (crtc == NULL)
		return -ENOMEM;

	primary = evdi_create_plane(dev, DRM_PLANE_TYPE_PRIMARY,
				    &evdi_plane_helper_funcs);
	cursor = evdi_create_plane(dev, DRM_PLANE_TYPE_CURSOR,
				   &evdi_cursor_helper_funcs);
	status = drm_crtc_init_with_planes(dev, crtc, primary, cursor,
					   &evdi_crtc_funcs, NULL);

	EVDI_INFO("drm_crtc_init: %d p%p c%p\n", status, primary, cursor);
	drm_crtc_helper_add(crtc, &evdi_helper_funcs);

	return 0;
}

static void evdi_atomic_queue_cleanup(struct drm_device *dev)
{
	struct evdi_device *evdi = dev->dev_private;

	if (evdi->atomic_queue) {
		flush_workqueue(evdi->atomic_queue);
		destroy_workqueue(evdi->atomic_queue);
	}
}

static void evdi_wait_for_fences(struct drm_device *dev,
			    struct drm_atomic_state *state)
{
	struct drm_plane *plane;
	struct drm_plane_state *plane_state;
	int i;

	for_each_plane_in_state(state, plane, plane_state, i) {
		if (!plane->state->fence)
			continue;

		WARN_ON(!plane->state->fb);

		fence_wait(plane->state->fence, false);
		fence_put(plane->state->fence);
		plane->state->fence = NULL;
	}
}

static void evdi_commit_tail(struct drm_atomic_state *state)
{
	evdi_wait_for_fences(state->dev, state);

	drm_atomic_helper_commit_modeset_disables(state->dev, state);

	drm_atomic_helper_commit_planes(state->dev, state, false);

	drm_atomic_helper_commit_modeset_enables(state->dev, state);

	drm_atomic_helper_wait_for_vblanks(state->dev, state);

	drm_atomic_helper_cleanup_planes(state->dev, state);

	drm_atomic_state_free(state);
}

static void evdi_atomic_commit_work(struct work_struct *work)
{
	struct evdi_atomic_work *evdi_work =
		container_of(work, struct evdi_atomic_work, work);

	if (WARN_ON(!evdi_work->state))
		goto out;

	evdi_commit_tail(evdi_work->state);

out:
	kfree(evdi_work);
}

static int evdi_atomic_queue_init(struct drm_device *dev)
{
	struct evdi_device *evdi = dev->dev_private;

	evdi->atomic_queue = create_workqueue("atomic");

	if (WARN_ON(!evdi->atomic_queue))
		return -ENOMEM;

	return 0;
}

static int evdi_atomic_commit(struct drm_device *dev,
			      struct drm_atomic_state *state,
			      bool async)
{
	/*
	 * use instead of drm_atomic_helper_commit which on chromium 4.4
	 * doesn't support async
	 */
	struct evdi_device *evdi = dev->dev_private;

	int ret;

	ret = drm_atomic_helper_prepare_planes(dev, state);
	if (ret)
		return ret;

	/*
	* This is the point of no return - everything below never fails except
	* when the hw goes bonghits. Which means we can commit the new state on
	* the software side now.
	*/

	drm_atomic_helper_swap_state(state, true);

	/*
	* Everything below can be run asynchronously without the need to grab
	* any modeset locks at all under one condition: It must be guaranteed
	* that the asynchronous work has either been cancelled (if the driver
	* supports it, which at least requires that the framebuffers get
	* cleaned up with drm_atomic_helper_cleanup_planes()) or completed
	* before the new state gets committed on the software side with
	* drm_atomic_helper_swap_state().
	*
	* This scheme allows new atomic state updates to be prepared and
	* checked in parallel to the asynchronous completion of the previous
	* update. Which is important since compositors need to figure out the
	* composition of the next frame right after having submitted the
	* current layout.
	*/
	if (async) {
		struct evdi_atomic_work *evdi_work =
			kzalloc(sizeof(struct evdi_atomic_work), GFP_KERNEL);

		if (WARN_ON(!evdi_work))
			return -ENOMEM;

		INIT_WORK(&evdi_work->work, evdi_atomic_commit_work);
		evdi_work->state = state;

		queue_work(evdi->atomic_queue, &evdi_work->work);
	} else {
		evdi_commit_tail(state);
	}

	return 0;
}

static const struct drm_mode_config_funcs evdi_mode_funcs = {
	.fb_create = evdi_fb_user_fb_create,
	.output_poll_changed = NULL,
	.atomic_commit = evdi_atomic_commit,
	.atomic_check = drm_atomic_helper_check
};

int evdi_modeset_init(struct drm_device *dev)
{
	struct drm_encoder *encoder;

	EVDI_CHECKPT();
	drm_mode_config_init(dev);

	dev->mode_config.min_width = EVDI_CURSOR_W;
	dev->mode_config.min_height = EVDI_CURSOR_H;

	dev->mode_config.max_width = 3840;
	dev->mode_config.max_height = 2160;

	dev->mode_config.prefer_shadow = 0;
	dev->mode_config.preferred_depth = 24;

	dev->mode_config.funcs = &evdi_mode_funcs;

	drm_mode_create_dirty_info_property(dev);

	drm_dev_set_unique(dev, dev_name(dev->dev));
	evdi_crtc_init(dev);

	encoder = evdi_encoder_init(dev);

	evdi_connector_init(dev, encoder);

	drm_mode_config_reset(dev);

	return evdi_atomic_queue_init(dev);
}

void evdi_modeset_cleanup(struct drm_device *dev)
{
	EVDI_CHECKPT();
	evdi_atomic_queue_cleanup(dev);
	drm_mode_config_cleanup(dev);
}
