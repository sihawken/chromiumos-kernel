#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/miscdevice.h>
#include <linux/of.h>
#include <linux/version.h>

#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>

#include <linux/videodev2.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-device.h>

#define MODULE_NAME	"chv3-fb"

/* buffer states */
#define STATE_NONE	0
#define STATE_QUEUED	1
#define STATE_DONE	2

/* format stuff */
#define BYTES_PER_PIXEL		4
#define FORMAT_DEFAULT		V4L2_PIX_FMT_BGR32

/* hw registers */
#define REG_HEIGHT	0x004
#define REG_WIDTH	0x008
#define REG_DEVSAMEAB	0x020
#define REG_EN		0x080
#define REG_BUFFERA	0x084
#define REG_BUFFERB	0x088
#define REG_BUFFERSIZE	0x08c
#define REG_RESET	0x118
#define REG_ERRORSTATUS	0x124
#define REG_IOCOLOR	0x300

#define REG_IRQ_MASK	0x1008
#define REG_IRQ_CLR	0x100c

#define IRQ_ALL_MASKBIT		0xf
#define IRQ_FRAME0_MASKBIT	(1 << 0)
#define IRQ_FRAME1_MASKBIT	(1 << 1)
#define IRQ_RESCH_MASKBIT	(1 << 2)
#define IRQ_ERROR_MASKBIT	(1 << 3)

struct buffer {
	struct device *dev;
	void __iomem *mem;
	dma_addr_t phys;
	size_t size;
	int index;
	int state;
	unsigned int sequence;
	unsigned long timestamp; /* completion time in jiffies */
	struct buffer *next;
	refcount_t refcnt;
};

struct video_dev {
	struct v4l2_device v4l2_device;
	struct video_device video_device;
	struct device *dev;
	void __iomem *iobase;

	u32 width, height, size;
	u32 format;

	/* array of buffers allocated by the driver - the owner is recorded
	 * as `struct file *` */
	int nbufs;
	struct buffer **bufs;
	struct file *owner;

	/* buffer queue: accessed by file operations and interrupt handler.
	 * all the following fields are synchronized using `lock` */
	int which; /* which of the two hw buffers is current */
	int sequence;
	struct buffer *head;
	struct buffer *tail;
	struct buffer *writing;
	wait_queue_head_t waitq;
	spinlock_t lock;

	/* used for synchronizing entire struct (except for buffer queue) */
	struct mutex mtx;
	/* used for VIDIOC_DQBUF - stores the number of buffers in the `done`
	 * state */
	struct semaphore sem;

	/* set to 1 by VIDIOC_STREAMON and to 0 by VIDIOC_STREAMOFF */
	int streaming;
};

struct format {
	u32 format;
	u32 hw;
};

static struct format fb_formats[] = {
	{ V4L2_PIX_FMT_BGR32, 0 },
};

static struct format *find_format(u32 format) {
	int i;

	for (i = 0; i < ARRAY_SIZE(fb_formats); i++) {
		if (fb_formats[i].format == format)
			return &fb_formats[i];
	}
	return NULL;
}

/* buffer operations */

static void get_buffer(struct buffer *buf)
{
	refcount_inc(&buf->refcnt);
}

static void put_buffer(struct buffer *buf)
{
	if (refcount_dec_and_test(&buf->refcnt))
		dma_free_coherent(buf->dev, buf->size, buf->mem, buf->phys);
}

static struct buffer *alloc_buffer(struct video_dev *vdev)
{
	struct buffer *buf;

	buf = kzalloc(sizeof(*buf), GFP_KERNEL);
	if (!buf)
		return NULL;

	buf->dev = vdev->dev;
	buf->size = vdev->size;
	buf->mem = dma_alloc_coherent(vdev->dev, buf->size, &buf->phys,
		GFP_KERNEL | __GFP_NOWARN);
	if (!buf->mem) {
		kfree(buf);
		return NULL;
	}
	refcount_set(&buf->refcnt, 1);

	return buf;
}

static int alloc_buffers(struct video_dev *vdev, int nbufs, size_t size)
{
	struct buffer *buf;
	int i;

	vdev->bufs = kzalloc(sizeof(struct buffer *) * nbufs, GFP_KERNEL);
	if (!vdev->bufs)
		return -ENOMEM;
	for (i = 0; i < nbufs; i++) {
		if (!(buf = alloc_buffer(vdev)))
			break;
		buf->index = i;
		vdev->bufs[i] = buf;
	}
	if (i == 0)
		kfree(vdev->bufs);
	vdev->nbufs = i;
	return 0;
}

static void free_buffers(struct video_dev *vdev)
{
	int i;

	if (vdev->nbufs == 0)
		return;
	for (i = 0; i < vdev->nbufs; i++)
		put_buffer(vdev->bufs[i]);
	kfree(vdev->bufs);
	vdev->nbufs = 0;
}

static void clear_queue(struct video_dev *vdev)
{
	struct buffer *buf;

	for (buf = vdev->head; buf; buf = buf->next)
		buf->state = STATE_NONE;
	vdev->head = vdev->writing = vdev->tail = NULL;
}

/* v4l2 ioctls */

static int vidioc_querycap(struct file *file, void *data,
			    struct v4l2_capability *cap)
{
	strscpy(cap->driver, MODULE_NAME, sizeof(cap->driver));
	strscpy(cap->card, "Chameleonv3 framebuffer", sizeof(cap->card));
	strscpy(cap->bus_info, "platform:0", sizeof(cap->bus_info));

	return 0;
}

static void fill_pix_fmt(struct video_dev *vdev, struct v4l2_pix_format *pix)
{
	pix->width = vdev->width;
	pix->height = vdev->height;
	pix->pixelformat = vdev->format;
	pix->field = V4L2_FIELD_NONE;
	pix->bytesperline = pix->width * BYTES_PER_PIXEL;
	pix->sizeimage = pix->bytesperline * pix->height;
	pix->colorspace = V4L2_COLORSPACE_SRGB;
}

static void update_size(struct video_dev *vdev)
{
	vdev->width  = readl(vdev->iobase + REG_WIDTH);
	vdev->height = readl(vdev->iobase + REG_HEIGHT);
	vdev->size = vdev->width * vdev->height * BYTES_PER_PIXEL;
}

/*
 * We can't control the resolution, we can only read what it currently
 * is from the framebuffer. In order not to confuse the application, the
 * resolution is saved in vdev->width and vdev->height, and is only updated
 * when there are no buffers allocated and the application performs a S_FMT
 * or a G_FMT.
 *
 * Since not even the framebuffer can tell us the current pixel format, the
 * driver starts out with a default one. When the application calls S_FMT,
 * the pixel format is saved in vdev->format, and the driver passes it to
 * the framebuffer.
 */

static int vidioc_g_fmt_vid_cap(struct file *file, void *data,
				struct v4l2_format *fmt)
{
	struct video_dev *vdev = video_drvdata(file);

	mutex_lock(&vdev->mtx);
	if (vdev->nbufs == 0)
		update_size(vdev);
	fill_pix_fmt(vdev, &fmt->fmt.pix);
	mutex_unlock(&vdev->mtx);

	return 0;
}

static int vidioc_s_fmt_vid_cap(struct file *file, void *data,
				struct v4l2_format *fmt)
{
	struct video_dev *vdev = video_drvdata(file);
	struct format *format;
	int res = 0;

	if (!(format = find_format(fmt->fmt.pix.pixelformat)))
		format = find_format(FORMAT_DEFAULT);

	mutex_lock(&vdev->mtx);
	if (vdev->nbufs > 0) {
		res = -EBUSY;
	} else {
		update_size(vdev);
		writel(format->hw, vdev->iobase + REG_IOCOLOR);
		vdev->format = format->format;
		fill_pix_fmt(vdev, &fmt->fmt.pix);
	}
	mutex_unlock(&vdev->mtx);

	return res;
}

static int vidioc_try_fmt_vid_cap(struct file *file, void *data,
				  struct v4l2_format *fmt)
{
	struct video_dev *vdev = video_drvdata(file);
	struct format *format;

	mutex_lock(&vdev->mtx);
	format = find_format(fmt->fmt.pix.pixelformat);
	fill_pix_fmt(vdev, &fmt->fmt.pix);
	if (format)
		fmt->fmt.pix.pixelformat = format->format;
	mutex_unlock(&vdev->mtx);

	return 0;
}

static int vidioc_enum_fmt_vid_cap(struct file *file, void *data,
				   struct v4l2_fmtdesc *fmt)
{
	if (fmt->index >= ARRAY_SIZE(fb_formats))
		return -EINVAL;

	fmt->flags = 0;
	fmt->pixelformat = fb_formats[fmt->index].format;
	return 0;
}

/*
 * Because we can't actually set the resolution, it doesn't make sense
 * to report multiple frame sizes for a given format. Just return
 * the current saved width and height.
 */

static int vidioc_enum_framesizes(struct file *file, void *data,
				  struct v4l2_frmsizeenum *frm)
{
	struct video_dev *vdev = video_drvdata(file);

	if (frm->index != 0)
		return -EINVAL;
	if (!find_format(frm->pixel_format))
		return -EINVAL;

	mutex_lock(&vdev->mtx);
	frm->type = V4L2_FRMSIZE_TYPE_DISCRETE;
	frm->discrete.width  = vdev->width;
	frm->discrete.height = vdev->height;
	mutex_unlock(&vdev->mtx);
	return 0;
}

static int vidioc_g_input(struct file *file, void *data, unsigned int *index)
{
	*index = 0;
	return 0;
}

static int vidioc_s_input(struct file *file, void *data, unsigned int index)
{
	if (index != 0)
		return -EINVAL;
	return 0;
}

static int vidioc_enum_input(struct file *file, void *data,
			     struct v4l2_input *input)
{
	if (input->index != 0)
		return -EINVAL;
	strcpy(input->name, "Vin-0");
	input->type = V4L2_INPUT_TYPE_CAMERA;
	input->audioset = 0;
	input->std = 0;
	input->status = 0;
	input->capabilities = 0;

	return 0;
}

/*
 * There are two address registers: BUFFERA and BUFFERB. The framebuffer
 * alternates writing between them (i.e. even frames go to BUFFERA, odd
 * ones to BUFFERB). Besides that, the driver stores a queue of contiguous
 * buffers (as many as the application has requested):
 *
 *   DONE ---> DONE ---> QUEUED ---> QUEUED ---> QUEUED ---> ...
 *                       BUFFERA     BUFFERB
 *  (hw writing to this) ^
 *                (and then to this) ^
 *
 * The buffer swapping happens at irq time. When an irq comes, the next
 * frame is already assigned an address in the buffer queue. This gives
 * the irq handler a whole frame's worth of time to update the buffer
 * address register.
 */

static int vidioc_reqbufs(struct file *file, void *data,
			  struct v4l2_requestbuffers *req)
{
	struct video_dev *vdev = video_drvdata(file);
	unsigned long flags;
	int res = 0;

	if (req->type != V4L2_BUF_TYPE_VIDEO_CAPTURE)
		return -EINVAL;
	if (req->memory != V4L2_MEMORY_MMAP)
		return -EINVAL;

	mutex_lock(&vdev->mtx);
	if (vdev->streaming) {
		res = -EBUSY;
		goto end;
	}
	if (vdev->nbufs > 0 && vdev->owner != file) {
		res = -EBUSY;
		goto end;
	}

	spin_lock_irqsave(&vdev->lock, flags);
	clear_queue(vdev);
	spin_unlock_irqrestore(&vdev->lock, flags);

	free_buffers(vdev);
	if (req->count == 0) {
		vdev->owner = NULL;
	} else {
		res = alloc_buffers(vdev, req->count, vdev->size);
		if (!res)
			vdev->owner = file;
		else
			vdev->owner = NULL;
	}
	req->count = vdev->nbufs;
	req->capabilities = V4L2_BUF_CAP_SUPPORTS_MMAP
			  | V4L2_BUF_CAP_SUPPORTS_ORPHANED_BUFS;
end:
	mutex_unlock(&vdev->mtx);

	return res;
}

static void jiffies_to_timeval(unsigned long jiffies,
			       struct __kernel_v4l2_timeval *value)
{
	u32 rem;
	value->tv_sec = div_u64_rem((u64)jiffies * TICK_USEC,
				    USEC_PER_SEC, &rem);
	value->tv_usec = rem;
}

static void fill_buffer(struct v4l2_buffer *buf, struct buffer *b)
{
	buf->index = b->index;
	buf->type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
	buf->bytesused = b->size;
	if (b->state == STATE_NONE)
		buf->flags = 0;
	else if (b->state == STATE_QUEUED)
		buf->flags = V4L2_BUF_FLAG_QUEUED;
	else
		buf->flags = V4L2_BUF_FLAG_DONE;
	buf->flags |= V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
	buf->field = V4L2_FIELD_NONE;
	jiffies_to_timeval(b->timestamp, &buf->timestamp);
	buf->sequence = b->sequence;
	buf->memory = V4L2_MEMORY_MMAP;
	buf->length = b->size;
}

static int vidioc_querybuf(struct file *file, void *data,
			   struct v4l2_buffer *buf)
{
	struct video_dev *vdev = video_drvdata(file);
	unsigned long flags;
	int res = 0;

	mutex_lock(&vdev->mtx);
	if (buf->index >= vdev->nbufs) {
		res = -EINVAL;
	} else {
		spin_lock_irqsave(&vdev->lock, flags);
		fill_buffer(buf, vdev->bufs[buf->index]);
		spin_unlock_irqrestore(&vdev->lock, flags);
		/* the user will pass m.offset to mmap, so we have to shift it
		 * by PAGE_SHIFT, so that our mmap handler receives it shifted
		 * back as vma->pgoff */
		buf->m.offset = buf->index << PAGE_SHIFT;
	}
	mutex_unlock(&vdev->mtx);

	return res;
}

static void start_writing(struct video_dev *vdev, struct buffer *buf)
{
	vdev->writing = buf;
	vdev->which = 0;
	writel(buf->phys, vdev->iobase + REG_BUFFERA);
	if (buf->next)
		writel(buf->next->phys, vdev->iobase + REG_BUFFERB);
	writel(buf->size, vdev->iobase + REG_BUFFERSIZE);
	writel(1, vdev->iobase + REG_EN);
}

static int vidioc_qbuf(struct file *file, void *data, struct v4l2_buffer *buf)
{
	struct video_dev *vdev = video_drvdata(file);
	struct buffer *b;
	unsigned long flags;
	int res = 0;

	mutex_lock(&vdev->mtx);

	if (vdev->owner != file) {
		res = -EINVAL;
		goto end_mtx;
	}
	if (buf->index >= vdev->nbufs) {
		res = -EINVAL;
		goto end_mtx;
	}
	b = vdev->bufs[buf->index];

	spin_lock_irqsave(&vdev->lock, flags);
	if (b->state != STATE_NONE) {
		res = -EINVAL;
		goto end_spin;
	}
	b->state = STATE_QUEUED;
	b->next = NULL;
	fill_buffer(buf, b);
	if (vdev->tail)
		vdev->tail->next = b;
	else
		vdev->head = b;
	vdev->tail = b;

	if (vdev->writing && vdev->writing->next == b)
		writel(b->phys, vdev->iobase + (vdev->which ?
						REG_BUFFERA :
						REG_BUFFERB));
	if (!vdev->writing && vdev->streaming)
		start_writing(vdev, b);
end_spin:
	spin_unlock_irqrestore(&vdev->lock, flags);

end_mtx:
	mutex_unlock(&vdev->mtx);

	return res;
}

static int vidioc_dqbuf(struct file *file, void *data, struct v4l2_buffer *buf)
{
	struct video_dev *vdev = video_drvdata(file);
	unsigned long flags;
	int res = 0;

	mutex_lock(&vdev->mtx);
	if (!vdev->streaming || vdev->owner != file) {
		res = -EINVAL;
	}
	mutex_unlock(&vdev->mtx);

	if (res)
		return res;
	if ((res = down_interruptible(&vdev->sem)))
		return res;

	mutex_lock(&vdev->mtx);
	/* The lock was dropped, so we need to check this again */
	if (!vdev->streaming || vdev->owner != file) {
		res = -EINVAL;
		goto end_mtx;
	}

	spin_lock_irqsave(&vdev->lock, flags);
	/* It's unlikely, but the application can quickly stop
	 * and resume streaming while we were out of the lock,
	 * making a "stale" process pass the above check */
	if (!vdev->head || vdev->head->state != STATE_DONE)
		goto end_spin;
	vdev->head->state = STATE_NONE;
	fill_buffer(buf, vdev->head);
	vdev->head = vdev->head->next;
	if (!vdev->head)
		vdev->tail = NULL;
end_spin:
	spin_unlock_irqrestore(&vdev->lock, flags);

end_mtx:
	mutex_unlock(&vdev->mtx);

	return res;
}

static int vidioc_streamon(struct file *file, void *data,
			   enum v4l2_buf_type type)
{
	struct video_dev *vdev = video_drvdata(file);
	unsigned long flags;
	int res = 0;

	mutex_lock(&vdev->mtx);
	if (vdev->nbufs == 0) {
		res = -EINVAL;
	} else if (vdev->owner != file) {
		res = -EBUSY;
	} else if (!vdev->streaming) {
		vdev->streaming = 1;
		vdev->sequence = 0;
		sema_init(&vdev->sem, 0);
		spin_lock_irqsave(&vdev->lock, flags);
		if (vdev->head)
			start_writing(vdev, vdev->head);
		spin_unlock_irqrestore(&vdev->lock, flags);
	}
	mutex_unlock(&vdev->mtx);

	return res;
}

static int vidioc_streamoff(struct file *file, void *data,
			    enum v4l2_buf_type type)
{
	struct video_dev *vdev = video_drvdata(file);
	unsigned long flags;
	int res = 0;

	mutex_lock(&vdev->mtx);
	if (vdev->streaming && vdev->owner != file) {
		res = -EBUSY;
	} else {
		vdev->streaming = 0;
		writel(0, vdev->iobase + REG_EN);
		spin_lock_irqsave(&vdev->lock, flags);
		/* If there are processes waiting in VIDIOC_DQBUF for the
		 * semaphore to open, we need to wake them. We set sem
		 * to the highest value (we won't overflow, because the
		 * irq handler first checks if the queue is there) */
		sema_init(&vdev->sem, -1);
		clear_queue(vdev);
		spin_unlock_irqrestore(&vdev->lock, flags);
	}
	mutex_unlock(&vdev->mtx);

	return res;
}

static struct v4l2_ioctl_ops ioctl_ops = {
	.vidioc_querycap = vidioc_querycap,
	.vidioc_g_fmt_vid_cap = vidioc_g_fmt_vid_cap,
	.vidioc_s_fmt_vid_cap = vidioc_s_fmt_vid_cap,
	.vidioc_try_fmt_vid_cap = vidioc_try_fmt_vid_cap,
	.vidioc_enum_fmt_vid_cap = vidioc_enum_fmt_vid_cap,
	.vidioc_enum_framesizes = vidioc_enum_framesizes,
	.vidioc_g_input = vidioc_g_input,
	.vidioc_s_input = vidioc_s_input,
	.vidioc_enum_input = vidioc_enum_input,
	.vidioc_reqbufs = vidioc_reqbufs,
	.vidioc_querybuf = vidioc_querybuf,
	.vidioc_qbuf = vidioc_qbuf,
	.vidioc_dqbuf = vidioc_dqbuf,
	.vidioc_streamon = vidioc_streamon,
	.vidioc_streamoff = vidioc_streamoff,
};

/* file operations */

static int fb_release(struct file *file)
{
	struct video_dev *vdev = video_drvdata(file);
	unsigned long flags;

	mutex_lock(&vdev->mtx);
	if (vdev->nbufs > 0 && vdev->owner == file) {
		vdev->streaming = 0;
		writel(0, vdev->iobase + REG_EN);
		spin_lock_irqsave(&vdev->lock, flags);
		vdev->head = vdev->tail = vdev->writing = NULL;
		spin_unlock_irqrestore(&vdev->lock, flags);
		free_buffers(vdev);
		vdev->owner = NULL;
	}
	mutex_unlock(&vdev->mtx);

	return v4l2_fh_release(file);
}

static void vm_open(struct vm_area_struct *vma)
{
	struct buffer *buf = vma->vm_private_data;
	get_buffer(buf);
}

static void vm_close(struct vm_area_struct *vma)
{
	struct buffer *buf = vma->vm_private_data;
	put_buffer(buf);
}

struct vm_operations_struct vm_ops = {
	.open  = vm_open,
	.close = vm_close,
};

static int fb_mmap(struct file *file, struct vm_area_struct *vma)
{
	struct video_dev *vdev = video_drvdata(file);
	struct buffer *buf;
	int res = 0;
	int idx = vma->vm_pgoff;

	mutex_lock(&vdev->mtx);
	if (idx >= vdev->nbufs) {
		res = -EINVAL;
	} else {
		buf = vdev->bufs[idx];
		vma->vm_ops = &vm_ops;
		vma->vm_private_data = buf;
		/* the buffer index was passed in pgoff, but now we need to
		 * set it to the actual page offset, which in our case is 0 */
		vma->vm_pgoff = 0;
		res = vm_iomap_memory(vma, buf->phys, buf->size);
		if (!res)
			get_buffer(buf);
	}
	mutex_unlock(&vdev->mtx);

	return res;
}

static __poll_t fb_poll(struct file *file, struct poll_table_struct *pt)
{
	struct video_dev *vdev = video_drvdata(file);

	poll_wait(file, &vdev->waitq, pt);
	if (vdev->sem.count) /* todo: don't use .count */
		return POLLIN | POLLRDNORM;
	return 0;
}

static struct v4l2_file_operations fops = {
	.owner = THIS_MODULE,
	.open = v4l2_fh_open,
	.release = fb_release,
	.unlocked_ioctl = video_ioctl2,
	.mmap = fb_mmap,
	.poll = fb_poll,
};

/* irq handling */

static void handle_frame_irq(struct video_dev *vdev)
{
	struct buffer *buf;
	unsigned reg_addr;

	spin_lock(&vdev->lock);
	buf = vdev->writing;
	if (!buf)
		goto end;
	buf->timestamp = jiffies;
	buf->sequence = vdev->sequence++;
	buf->state = STATE_DONE;
	buf = buf->next;
	if (buf) {
		reg_addr = vdev->which ? REG_BUFFERB : REG_BUFFERA;
		if (buf->next)
			writel(buf->next->phys, vdev->iobase + reg_addr);
	} else {
		writel(0, vdev->iobase + REG_EN);
	}
	vdev->writing = buf;
	vdev->which = !vdev->which;
	up(&vdev->sem);
	wake_up(&vdev->waitq);
end:
	spin_unlock(&vdev->lock);
}

static irqreturn_t fb_isr(int irq, void *data)
{
	struct video_dev *vdev = data;
	unsigned int reg;

	reg = readl(vdev->iobase + REG_IRQ_CLR);
	if (!reg)
		return IRQ_NONE;

	if (reg & (IRQ_FRAME0_MASKBIT | IRQ_FRAME1_MASKBIT))
		handle_frame_irq(vdev);
	if (reg & IRQ_RESCH_MASKBIT)
		dev_info(vdev->dev, "resolution changed\n");
	if (reg & IRQ_ERROR_MASKBIT) {
		dev_warn(vdev->dev, "framebuffer error: 0x%x\n",
		       readl(vdev->iobase + REG_ERRORSTATUS));
	}

	writel(reg, vdev->iobase + REG_IRQ_CLR);

	return IRQ_HANDLED;
}

/* driver probe & remove */

static int fb_probe(struct platform_device *pdev)
{
	struct video_dev *vdev;
	struct device *dev = &pdev->dev;
	int res;
	int irq;

	vdev = devm_kzalloc(dev, sizeof(*vdev), GFP_KERNEL);
	if (!vdev)
		return -ENOMEM;
	platform_set_drvdata(pdev, vdev);

	/* map register space */
	vdev->iobase = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(vdev->iobase))
		return -ENOMEM;

	/* setup interrupts */
	if ((irq = platform_get_irq(pdev, 0)) < 0)
		return -ENXIO;
	res = devm_request_irq(dev, irq, fb_isr, 0, MODULE_NAME, vdev);
	if (res)
		return res;
	writel(IRQ_ALL_MASKBIT, vdev->iobase + REG_IRQ_MASK);

	/* setup dma */
	dma_set_coherent_mask(dev, DMA_BIT_MASK(32));

	/* register v4l2_device */
	strcpy(vdev->v4l2_device.name, MODULE_NAME);
	if ((res = v4l2_device_register(NULL, &vdev->v4l2_device)))
		return res;

	/* register video_device */
	strcpy(vdev->video_device.name, MODULE_NAME);
	vdev->video_device.fops = &fops;
	vdev->video_device.ioctl_ops = &ioctl_ops;
	vdev->video_device.release = video_device_release_empty;
	vdev->video_device.device_caps =
		V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
	vdev->video_device.v4l2_dev = &vdev->v4l2_device;
	video_set_drvdata(&vdev->video_device, vdev);
	if ((res = video_register_device(&vdev->video_device,
					 VFL_TYPE_VIDEO, -1))) {
		v4l2_device_unregister(&vdev->v4l2_device);
		return res;
	}

	/* initialize hw */
	writel(1, vdev->iobase + REG_RESET);
	writel(0, vdev->iobase + REG_DEVSAMEAB);

	/* initialize rest of driver struct */
	vdev->dev = dev;
	update_size(vdev);
	vdev->format = FORMAT_DEFAULT;
	init_waitqueue_head(&vdev->waitq);
	spin_lock_init(&vdev->lock);
	mutex_init(&vdev->mtx);

	dev_info(dev, "probed\n");
	return 0;
}

static int fb_remove(struct platform_device *pdev)
{
	struct video_dev *vdev = platform_get_drvdata(pdev);

	video_unregister_device(&vdev->video_device);
	v4l2_device_unregister(&vdev->v4l2_device);
	kfree(vdev);

	dev_info(vdev->dev, "removed\n");
	return 0;
}

static struct of_device_id fb_match_table[] = {
	{ .compatible = "google,fb-chameleonv3" },
};

static struct platform_driver fb_platform_driver = {
	.probe = fb_probe,
	.remove = fb_remove,
	.driver = {
		.name = MODULE_NAME,
		.of_match_table = fb_match_table,
	},
};

module_platform_driver(fb_platform_driver);

MODULE_LICENSE("GPL");
