import os
from v4l2 import *  # https://pypi.python.org/pypi/v4l2
from fcntl import ioctl
import mmap
import ctypes
import time
import struct


# c = open('/dev/video1', 'rw')
fd = os.open('/dev/video1', os.O_RDWR)
c = fd
caps = v4l2_capability()
ioctl(c, VIDIOC_QUERYCAP, caps)

print hex(caps.capabilities)

format = v4l2_format()
format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE
ioctl(c, VIDIOC_G_FMT, format)

print "width:", format.fmt.pix.width
print "height:", format.fmt.pix.height
print format.fmt.pix.pixelformat == V4L2_PIX_FMT_Y16

req = v4l2_requestbuffers()
req.count = 2
req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE
req.memory = V4L2_MEMORY_MMAP

ioctl(c, VIDIOC_REQBUFS, req)

print req.count

buffers = []

for i in xrange(req.count):
	buf = v4l2_buffer()
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE
	buf.memory = V4L2_MEMORY_MMAP
	buf.index = i

	ioctl(c, VIDIOC_QUERYBUF, buf)

	print "offset", buf.m.offset
	print "length", buf.length
	print "fileno", c
	print "flags", hex(buf.flags)

	mmap_flags = mmap.MAP_SHARED
	mmap_prot = mmap.PROT_READ | mmap.PROT_WRITE
	buffer = mmap.mmap(c, buf.length, flags=mmap_flags, prot=mmap_prot, offset=buf.m.offset)
	buffers.append(buffer)

ioctl(c, VIDIOC_STREAMON, ctypes.c_int(V4L2_BUF_TYPE_VIDEO_CAPTURE))

for i in xrange(req.count):
	buf = v4l2_buffer()
	buf.index = i
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE
	buf.memory = V4L2_MEMORY_MMAP

	ioctl(c, VIDIOC_QBUF, buf)
	print "buf queued", i


GRAY_MAX = 255
GRAY_MIN = 234
last_update = time.time()
buf_idx = 0
min_v = 1e10
max_v = -1e10

MAX_V = 2048.0


while True:
	time.sleep(1.0/60)

	buf = v4l2_buffer()
	buf.index = buf_idx
	buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE
	buf.memory = V4L2_MEMORY_MMAP

	ioctl(c, VIDIOC_DQBUF, buf)

	image = struct.unpack("<%dH" % (len(buffers[buf_idx]) / 2), buffers[buf_idx])

	s = ""
	for y in reversed(xrange(format.fmt.pix.height)):
		for x in xrange(format.fmt.pix.width):
			i = x * format.fmt.pix.height + y
			v = image[i]
			min_v = min(min_v, v)
			max_v = max(max_v, v)
			v = (v / (MAX_V))
			color = GRAY_MIN + int(v * (GRAY_MAX - GRAY_MIN))
			s += "\x1B[48;5;%dm  \x1B[0m" % color
		s += "\n"
	print "\x1B[H\x1B[2J"
	print s

	now = time.time()
	print "delta_t: %.5f" % (now - last_update)
	print "min_v:", min_v, "max_v", max_v
	last_update = now

	ioctl(c, VIDIOC_QBUF, buf)
	buf_idx = (buf_idx + 1) % req.count
