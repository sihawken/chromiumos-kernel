/*
 * linux/drivers/video/shogun-dfb.c -- Dummy frame buffer driver for Shogun FPGA
 *
 *  Copyright (C) 2015 Marvell International Ltd.
 *  All rights reserved.
 *
 * Adapted from the PXA168FB driver and stripped off all HW accesses.
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of this archive for
 * more details.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/string.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <linux/fb.h>
#include <linux/delay.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/platform_device.h>
#include <linux/dma-mapping.h>
#include <linux/clk.h>
#include <linux/err.h>
#include <linux/uaccess.h>
#include <video/pxa168fb.h>

#include <video/of_display_timing.h>
#include <video/of_videomode.h>
#include <video/videomode.h>

#define DEFAULT_REFRESH		60	/* Hz */

typedef struct
{
	char * str;
	int val;
} string_value_pair_t;

/*
 * Shogun LCD controller private state.
 */
struct shogundfb_info {
    struct device       *dev;
    struct clk      *clk;
    struct fb_info      *info;

    void __iomem        *reg_base;
    dma_addr_t      fb_start_dma;
    u32         pseudo_palette[16];

    int         pix_fmt;
    unsigned        is_blanked:1;
    unsigned        panel_rbswap:1;
    unsigned        active:1;
    unsigned    divider_bypass:1;
};

/*
 * Shogun fb machine information
 */
struct shogundfb_mach_info {
    char    id[16];

    int     num_modes;
    struct fb_videomode *modes;

    /*
     * Pix_fmt
     */
    unsigned    pix_fmt;

    /*
     * I/O pin allocation.
     */
    unsigned    io_pin_allocation_mode:4;

    /*
     * Dumb panel -- assignment of R/G/B component info to the 24
     * available external data lanes.
     */
    unsigned    dumb_mode:4;
    unsigned    panel_rgb_reverse_lanes:1;

    /*
     * Dumb panel -- GPIO output data.
     */
    unsigned    gpio_output_mask:8;
    unsigned    gpio_output_data:8;

    /*
     * Dumb panel -- configurable output signal polarity.
     */
    unsigned    invert_composite_blank:1;
    unsigned    invert_pix_val_ena:1;
    unsigned    invert_pixclock:1;
    unsigned    panel_rbswap:1;
    unsigned    active:1;
    unsigned    enable_lcd:1;
    unsigned    divider_bypass:1;

};

static const string_value_pair_t pix_fmt_lookup_table[] =
{
	{ "rgb565", PIX_FMT_RGB565 },
	{ "bgr565", PIX_FMT_BGR565 },
	{ "rgb1555", PIX_FMT_RGB1555 },
	{ "bgr1555", PIX_FMT_BGR1555 },
	{ "rgb888pack", PIX_FMT_RGB888PACK },
	{ "bgr888pack", PIX_FMT_BGR888PACK },
	{ "rgb888unpack", PIX_FMT_RGB888UNPACK },
	{ "bgr888unpack", PIX_FMT_BGR888UNPACK },
	{ "rgba888", PIX_FMT_RGBA888 },
	{ "bgra888", PIX_FMT_BGRA888 },
	{ "yuv422pack", PIX_FMT_YUV422PACK },
	{ "yvu422pack", PIX_FMT_YVU422PACK },
	{ "yuv422planar", PIX_FMT_YUV422PLANAR },
	{ "yvu422planar", PIX_FMT_YVU422PLANAR },
	{ "yuv420planar", PIX_FMT_YUV420PLANAR },
	{ "yvu420planar", PIX_FMT_YVU420PLANAR },
	{ "pseudocolor", PIX_FMT_PSEUDOCOLOR },
	{ "uyvy422pack", PIX_FMT_UYVY422PACK },
};

static const string_value_pair_t io_pin_alloc_mode_lookup_table[] =
{
	{ "dumb24", PIN_MODE_DUMB_24 },
	{ "dumb18spi", PIN_MODE_DUMB_18_SPI },
	{ "dumb18gpio", PIN_MODE_DUMB_18_GPIO },
	{ "dumb16spi", PIN_MODE_DUMB_16_SPI },
	{ "dumb16gpio", PIN_MODE_DUMB_16_GPIO },
	{ "dumb12spigpio", PIN_MODE_DUMB_12_SPI_GPIO },
	{ "smart18spi", PIN_MODE_SMART_18_SPI },
	{ "smart16spi", PIN_MODE_SMART_16_SPI },
	{ "smart8spigpio", PIN_MODE_SMART_8_SPI_GPIO },
};

/* Dumb interface pin value lookup table*/
static const string_value_pair_t dumb_mode_interface_lookup_table[] =
{
	{ "rgb565", DUMB_MODE_RGB565 },
	{ "rgb565upper", DUMB_MODE_RGB565_UPPER },
	{ "rgb666", DUMB_MODE_RGB666 },
	{ "rgb666upper", DUMB_MODE_RGB666_UPPER },
	{ "rgb444", DUMB_MODE_RGB444 },
	{ "rgb444upper", DUMB_MODE_RGB444_UPPER },
	{ "rgb888", DUMB_MODE_RGB888 },
};

static int get_string_value_pair ( const char * str, const string_value_pair_t * table, int num_entries  )
{
	int i;
	for ( i = 0; i < num_entries; i++ )
	{
		if ( !strcmp( table[i].str, str ) ) {
			return table[i].val;
		}
	}

	return -1;
}

static int determine_best_pix_fmt(struct fb_var_screeninfo *var)
{
	/*
	 * Pseudocolor mode?
	 */
	if (var->bits_per_pixel == 8)
		return PIX_FMT_PSEUDOCOLOR;

	/*
	 * Check for 565/1555.
	 */
	if (var->bits_per_pixel == 16 && var->red.length <= 5 &&
	    var->green.length <= 6 && var->blue.length <= 5) {
		if (var->transp.length == 0) {
			if (var->red.offset >= var->blue.offset)
				return PIX_FMT_RGB565;
			else
				return PIX_FMT_BGR565;
		}

		if (var->transp.length == 1 && var->green.length <= 5) {
			if (var->red.offset >= var->blue.offset)
				return PIX_FMT_RGB1555;
			else
				return PIX_FMT_BGR1555;
		}

		/* fall through */
	}

	/*
	 * Check for 888/A888.
	 */
	if (var->bits_per_pixel <= 32 && var->red.length <= 8 &&
	    var->green.length <= 8 && var->blue.length <= 8) {
		if (var->bits_per_pixel == 24 && var->transp.length == 0) {
			if (var->red.offset >= var->blue.offset)
				return PIX_FMT_RGB888PACK;
			else
				return PIX_FMT_BGR888PACK;
		}

		if (var->bits_per_pixel == 32 && var->transp.length == 8) {
			if (var->red.offset >= var->blue.offset)
				return PIX_FMT_RGBA888;
			else
				return PIX_FMT_BGRA888;
		} else {
			if (var->red.offset >= var->blue.offset)
				return PIX_FMT_RGB888UNPACK;
			else
				return PIX_FMT_BGR888UNPACK;
		}

		/* fall through */
	}

	return -EINVAL;
}

static void set_pix_fmt(struct fb_var_screeninfo *var, int pix_fmt)
{
	switch (pix_fmt) {
	case PIX_FMT_RGB565:
		var->bits_per_pixel = 16;
		var->red.offset = 11;    var->red.length = 5;
		var->green.offset = 5;   var->green.length = 6;
		var->blue.offset = 0;    var->blue.length = 5;
		var->transp.offset = 0;  var->transp.length = 0;
		break;
	case PIX_FMT_BGR565:
		var->bits_per_pixel = 16;
		var->red.offset = 0;     var->red.length = 5;
		var->green.offset = 5;   var->green.length = 6;
		var->blue.offset = 11;   var->blue.length = 5;
		var->transp.offset = 0;  var->transp.length = 0;
		break;
	case PIX_FMT_RGB1555:
		var->bits_per_pixel = 16;
		var->red.offset = 10;    var->red.length = 5;
		var->green.offset = 5;   var->green.length = 5;
		var->blue.offset = 0;    var->blue.length = 5;
		var->transp.offset = 15; var->transp.length = 1;
		break;
	case PIX_FMT_BGR1555:
		var->bits_per_pixel = 16;
		var->red.offset = 0;     var->red.length = 5;
		var->green.offset = 5;   var->green.length = 5;
		var->blue.offset = 10;   var->blue.length = 5;
		var->transp.offset = 15; var->transp.length = 1;
		break;
	case PIX_FMT_RGB888PACK:
		var->bits_per_pixel = 24;
		var->red.offset = 16;    var->red.length = 8;
		var->green.offset = 8;   var->green.length = 8;
		var->blue.offset = 0;    var->blue.length = 8;
		var->transp.offset = 0;  var->transp.length = 0;
		break;
	case PIX_FMT_BGR888PACK:
		var->bits_per_pixel = 24;
		var->red.offset = 0;     var->red.length = 8;
		var->green.offset = 8;   var->green.length = 8;
		var->blue.offset = 16;   var->blue.length = 8;
		var->transp.offset = 0;  var->transp.length = 0;
		break;
	case PIX_FMT_RGBA888:
		var->bits_per_pixel = 32;
		var->red.offset = 16;    var->red.length = 8;
		var->green.offset = 8;   var->green.length = 8;
		var->blue.offset = 0;    var->blue.length = 8;
		var->transp.offset = 24; var->transp.length = 8;
		break;
	case PIX_FMT_BGRA888:
		var->bits_per_pixel = 32;
		var->red.offset = 0;     var->red.length = 8;
		var->green.offset = 8;   var->green.length = 8;
		var->blue.offset = 16;   var->blue.length = 8;
		var->transp.offset = 24; var->transp.length = 8;
		break;
	case PIX_FMT_PSEUDOCOLOR:
		var->bits_per_pixel = 8;
		var->red.offset = 0;     var->red.length = 8;
		var->green.offset = 0;   var->green.length = 8;
		var->blue.offset = 0;    var->blue.length = 8;
		var->transp.offset = 0;  var->transp.length = 0;
		break;
	}
}

static void set_mode(struct shogundfb_info *fbi, struct fb_var_screeninfo *var,
		     struct fb_videomode *mode, int pix_fmt, int ystretch)
{
	struct fb_info *info = fbi->info;

	set_pix_fmt(var, pix_fmt);

	var->xres = mode->xres;
	var->yres = mode->yres;
	var->xres_virtual = max(var->xres, var->xres_virtual);
	if (ystretch)
		var->yres_virtual = info->fix.smem_len /
			(var->xres_virtual * (var->bits_per_pixel >> 3));
	else
		var->yres_virtual = max(var->yres, var->yres_virtual);
	var->grayscale = 0;
	var->accel_flags = FB_ACCEL_NONE;
	var->pixclock = mode->pixclock;
	var->left_margin = mode->left_margin;
	var->right_margin = mode->right_margin;
	var->upper_margin = mode->upper_margin;
	var->lower_margin = mode->lower_margin;
	var->hsync_len = mode->hsync_len;
	var->vsync_len = mode->vsync_len;
	var->sync = mode->sync;
	var->vmode = FB_VMODE_NONINTERLACED;
	var->rotate = FB_ROTATE_UR;
}

static int shogundfb_check_var(struct fb_var_screeninfo *var,
			      struct fb_info *info)
{
	struct shogundfb_info *fbi = info->par;
	int pix_fmt;

	/*
	 * Determine which pixel format we're going to use.
	 */
	pix_fmt = determine_best_pix_fmt(var);
	if (pix_fmt < 0)
		return pix_fmt;
	set_pix_fmt(var, pix_fmt);
	fbi->pix_fmt = pix_fmt;

	/*
	 * Basic geometry sanity checks.
	 */
	if (var->xoffset + var->xres > var->xres_virtual)
		return -EINVAL;
	if (var->yoffset + var->yres > var->yres_virtual)
		return -EINVAL;
	if (var->xres + var->right_margin +
	    var->hsync_len + var->left_margin > 2048)
		return -EINVAL;
	if (var->yres + var->lower_margin +
	    var->vsync_len + var->upper_margin > 2048)
		return -EINVAL;

	/*
	 * Check size of framebuffer.
	 */
	if (var->xres_virtual * var->yres_virtual *
	    (var->bits_per_pixel >> 3) > info->fix.smem_len)
		return -EINVAL;

	return 0;
}

static int shogundfb_set_par(struct fb_info *info)
{
    /* No LCD, do nothing */

	return 0;
}

static int
shogundfb_setcolreg(unsigned int regno, unsigned int red, unsigned int green,
		 unsigned int blue, unsigned int trans, struct fb_info *info)
{
    /* No LCD, do nothing */

	return 0;
}

static int shogundfb_blank(int blank, struct fb_info *info)
{
	struct shogundfb_info *fbi = info->par;

	fbi->is_blanked = (blank == FB_BLANK_UNBLANK) ? 0 : 1;

	return 0;
}

static int shogundfb_pan_display(struct fb_var_screeninfo *var,
				struct fb_info *info)
{
	/* Do nothing, no LCD */

	return 0;
}

static struct fb_ops shogundfb_ops = {
	.owner		= THIS_MODULE,
	.fb_check_var	= shogundfb_check_var,
	.fb_set_par	= shogundfb_set_par,
	.fb_setcolreg	= shogundfb_setcolreg,
	.fb_blank	= shogundfb_blank,
	.fb_pan_display	= shogundfb_pan_display,
	.fb_fillrect	= cfb_fillrect,
	.fb_copyarea	= cfb_copyarea,
	.fb_imageblit	= cfb_imageblit,
};

static int shogundfb_init_mode(struct fb_info *info,
			      struct shogundfb_mach_info *mi)
{
	struct shogundfb_info *fbi = info->par;
	struct fb_var_screeninfo *var = &info->var;
	int ret = 0;
	u32 total_w, total_h, refresh;
	u64 div_result;
	const struct fb_videomode *m;

	/*
	 * Set default value
	 */
	refresh = DEFAULT_REFRESH;

	/* try to find best video mode. */
	m = fb_find_best_mode(&info->var, &info->modelist);
	if (m)
		fb_videomode_to_var(&info->var, m);

	/* Init settings. */
	var->xres_virtual = var->xres;
	var->yres_virtual = info->fix.smem_len /
		(var->xres_virtual * (var->bits_per_pixel >> 3));
	dev_dbg(fbi->dev, "shogunfb: find best mode: res = %dx%d\n",
				var->xres, var->yres);

	/* correct pixclock. */
	total_w = var->xres + var->left_margin + var->right_margin +
		  var->hsync_len;
	total_h = var->yres + var->upper_margin + var->lower_margin +
		  var->vsync_len;

	div_result = 1000000000000ll;
	do_div(div_result, total_w * total_h * refresh);
	var->pixclock = (u32)div_result;

	return ret;
}

#ifdef CONFIG_OF
static void * shogundfb_get_dt_platform_data( struct device *dev )
{
	int ret, i;
	u32 u32_value;
	struct videomode vm;
	struct shogundfb_mach_info * platdata;
	struct display_timings * disp_timing;
	struct device_node *timings_np;
	const char *str_value;

	platdata = devm_kzalloc( dev,
			sizeof( struct shogundfb_mach_info ), GFP_KERNEL);
	if ( !platdata )
	{
		dev_err( dev, "Failed to allocate platdata \n" );
		goto error;
	}

	/* Fill out the fb platform info */
	ret = of_property_read_string( dev->of_node, "id", &str_value );
	if ( ret )
		goto error;

	strncpy( platdata->id, str_value, sizeof( platdata->id ) );

	disp_timing = of_get_display_timings( dev->of_node );
	if ( !disp_timing )	{
		dev_err(dev, "Failed to get display timings\n");
		goto error;
	}

	timings_np = of_find_node_by_name( dev->of_node, "display-timings" );
	if (!timings_np) {
		dev_err(dev, "Failed to find display-timings node\n");
		goto error;
	}

	/* Get the number of modes */
	platdata->num_modes = of_get_child_count(timings_np);
	if ( platdata->num_modes > 0 )
	{
		/* Allocate modes array */
		platdata->modes = devm_kzalloc( dev,
				sizeof( struct fb_videomode ) * platdata->num_modes,
				GFP_KERNEL);
		if ( !platdata->modes )
		{
			dev_err( dev, "Failed to allocate for modes \n" );
			goto error;
		}

		memset( platdata->modes, 0, sizeof( struct fb_videomode ) * platdata->num_modes );
	}
	else
	{
		platdata->modes = NULL;
	}

	for (i = 0; i < platdata->num_modes; i++) {
		ret = videomode_from_timings(disp_timing, &vm, i);
		if (ret < 0)
			goto error;
		ret = fb_videomode_from_videomode(&vm, &platdata->modes[i] );
		if (ret < 0)
			goto error;

		/* Fixup, swap margins to match the 'working version'*/
		u32_value = platdata->modes[i].left_margin;
		platdata->modes[i].left_margin = platdata->modes[i].right_margin;
		platdata->modes[i].right_margin = u32_value;

		u32_value = platdata->modes[i].upper_margin;
		platdata->modes[i].upper_margin = platdata->modes[i].lower_margin;
		platdata->modes[i].lower_margin = u32_value;
	}

	/* get pix-fmt */
	ret = of_property_read_string(dev->of_node, "interface-pix-fmt", &str_value);
	if ( ret ) {
		goto error;
	}
	else {
		platdata->pix_fmt = get_string_value_pair( str_value, pix_fmt_lookup_table,
					sizeof( pix_fmt_lookup_table )/sizeof( string_value_pair_t ) );
		if ( platdata->pix_fmt == -1 ) {
			dev_err( dev, "Unsupported pix fmt '%s' \n", str_value );
			goto error;
		}
	}

	/* get io_pin_allocation_mode */
	ret = of_property_read_string(dev->of_node, "io-pin-allocation-mode", &str_value);
	if ( ret ) {
		goto error;
	}
	else {
		platdata->io_pin_allocation_mode = get_string_value_pair( str_value, io_pin_alloc_mode_lookup_table,
					sizeof( io_pin_alloc_mode_lookup_table )/sizeof( string_value_pair_t ) );
		if ( platdata->io_pin_allocation_mode == -1 ) {
			dev_err( dev, "Unsupported pin allocation mode '%s' \n", str_value );
			goto error;
		}
	}

	/* get dumb interface pin mode */
	ret = of_property_read_string(dev->of_node, "dumb-mode", &str_value);
	if ( ret ) {
		goto error;
	}
	else {
		platdata->dumb_mode = get_string_value_pair( str_value, dumb_mode_interface_lookup_table,
					sizeof( dumb_mode_interface_lookup_table )/sizeof( string_value_pair_t ) );
		if ( platdata->dumb_mode == -1 ) {
			dev_err( dev, "Unsupported dumb interface pin mode '%s' \n", str_value );
			goto error;
		}
	}

	ret = of_property_read_u32(dev->of_node, "divider-bypass", &u32_value);
	if ( ret ) {
		goto error;
	}
	else {
		platdata->divider_bypass = u32_value;
	}

	platdata->active = 1;

	ret = of_property_read_u32(dev->of_node, "panel-rbswap", &u32_value);
	if (ret)
		goto error;
	platdata->panel_rbswap = u32_value;

	ret = of_property_read_u32(dev->of_node, "invert-pixclock", &u32_value);
	if (ret)
		goto error;
	platdata->invert_pixclock = u32_value;

	return platdata;

error:
	if ( platdata )
	{
		if ( platdata->modes ){
				devm_kfree( dev, platdata->modes );
		}
		devm_kfree( dev, platdata );
	}
	return NULL;
}
#endif

static int shogundfb_probe(struct platform_device *pdev)
{
	struct shogundfb_mach_info *mi;
	struct fb_info *info = 0;
	struct shogundfb_info *fbi = 0;
	struct clk *clk;
	int ret;

	/* Fill out platform specific data */

#ifdef CONFIG_OF
	mi = shogundfb_get_dt_platform_data(&pdev->dev);
#else
	mi = dev_get_platdata(&pdev->dev);
#endif
	if (mi == NULL) {
		dev_err(&pdev->dev, "no platform data defined\n");
		return -EINVAL;
	}
#ifdef CONFIG_OF
	pdev->dev.platform_data = ( void * ) mi;
#endif

	info = framebuffer_alloc(sizeof(struct shogundfb_info), &pdev->dev);
	if (info == NULL) {
		ret = -ENOMEM;
		goto failed_put_clk;
	}
	/* Initialize private data */
	fbi = info->par;
	fbi->info = info;
	fbi->clk = clk;
	fbi->panel_rbswap = mi->panel_rbswap;
	fbi->divider_bypass = mi->divider_bypass;
	fbi->dev = info->dev = &pdev->dev;
	fbi->is_blanked = 0;
	fbi->active = mi->active;

	/*
	 * Initialise static fb parameters.
	 */
	info->flags = FBINFO_DEFAULT | FBINFO_PARTIAL_PAN_OK |
		      FBINFO_HWACCEL_XPAN | FBINFO_HWACCEL_YPAN;
	info->node = -1;
	strlcpy(info->fix.id, mi->id, 16);
	info->fix.type = FB_TYPE_PACKED_PIXELS;
	info->fix.type_aux = 0;
	info->fix.xpanstep = 0;
	info->fix.ypanstep = 0;
	info->fix.ywrapstep = 0;
	info->fix.mmio_start = 0; //res->start;
	info->fix.mmio_len = 0; //resource_size(res);
	info->fix.accel = FB_ACCEL_NONE;
	info->fbops = &shogundfb_ops;
	info->pseudo_palette = fbi->pseudo_palette;

	/*
	 * Allocate framebuffer memory.
	 */
	info->fix.smem_len = PAGE_ALIGN(DEFAULT_FB_SIZE);

	info->screen_base = dma_alloc_writecombine(fbi->dev, info->fix.smem_len,
						&fbi->fb_start_dma, GFP_KERNEL);
	if (info->screen_base == NULL) {
		ret = -ENOMEM;
		goto failed_free_info;
	}
	info->fix.smem_start = (unsigned long)fbi->fb_start_dma;
	/*
	 * Set video mode according to platform data.
	 */
	set_mode(fbi, &info->var, mi->modes, mi->pix_fmt, 1);
	fb_videomode_to_modelist(mi->modes, mi->num_modes, &info->modelist);
	/*
	 * init video mode data.
	 */
	shogundfb_init_mode(info, mi);
	/*
	 * Fill in sane defaults.
	 */
	ret = shogundfb_check_var(&info->var, info);
	if (ret)
		goto failed_free_fbmem;

	shogundfb_set_par(info);

	/*
	 * Allocate color map.
	 */
	if (fb_alloc_cmap(&info->cmap, 256, 0) < 0) {
		ret = -ENOMEM;
		goto failed_free_clk;
	}

	/*
	 * Register framebuffer.
	 */
	ret = register_framebuffer(info);
	if (ret < 0) {
		dev_err(&pdev->dev, "Failed to register shogun-fb: %d\n", ret);
		ret = -ENXIO;
		goto failed_free_cmap;
	}
	platform_set_drvdata(pdev, fbi);
	return 0;

failed_free_cmap:
	fb_dealloc_cmap(&info->cmap);
failed_free_clk:
	clk_disable(fbi->clk);
failed_free_fbmem:
	dma_free_coherent(fbi->dev, info->fix.smem_len,
			info->screen_base, fbi->fb_start_dma);
failed_free_info:
	kfree(info);
failed_put_clk:
	clk_put(clk);

	dev_err(&pdev->dev, "frame buffer device init failed with %d\n", ret);
	return ret;
}

static int shogundfb_remove(struct platform_device *pdev)
{
	struct shogundfb_info *fbi = platform_get_drvdata(pdev);
	struct fb_info *info;
	int irq;

	if (!fbi)
		return 0;

	info = fbi->info;

	unregister_framebuffer(info);

	if (info->cmap.len)
		fb_dealloc_cmap(&info->cmap);

	irq = platform_get_irq(pdev, 0);

	dma_free_writecombine(fbi->dev, PAGE_ALIGN(info->fix.smem_len),
				info->screen_base, info->fix.smem_start);

	framebuffer_release(info);

	return 0;
}

#ifdef CONFIG_OF
static const struct of_device_id shogun_dt_ids[] = {
     { .compatible = "marvell,shogun-dfb", },
};
#endif

static struct platform_driver shogundfb_driver = {
	.driver		= {
		.name	= "shogun-dfb",
		.owner	= THIS_MODULE,
#ifdef CONFIG_OF
		.of_match_table = of_match_ptr(shogun_dt_ids),
#endif
	},
	.probe		= shogundfb_probe,
	.remove		= shogundfb_remove,
};

module_platform_driver(shogundfb_driver);

MODULE_AUTHOR("Ed Gallofin <eduardog@marvell.com>");
MODULE_DESCRIPTION("Virtual Framebuffer driver for Shogun FPGA");
MODULE_LICENSE("GPL");
