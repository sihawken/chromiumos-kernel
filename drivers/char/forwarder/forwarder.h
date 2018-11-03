enum forward_call {
  IOCTL,
  MMAP,
  HOSTFD,
  MUNMAP,
  WAYLAND,
};

struct mmap {
  union {
  unsigned long off;
  unsigned long pfn;
  unsigned long addr;
  };
  unsigned long size;
};

struct ioctl {
  unsigned int cmd;
  unsigned int len;
  char arg[1024];
};

struct syscall_data {
  int call;
  int ret;
  union {
    struct ioctl ioctl;
    struct mmap mmap;
    struct mmap munmap;
  };
};

struct wl_fd {
	int fd;
};

#define WL_IOCTL_BASE 'w'
#define WL_IO(nr)		_IO(WL_IOCTL_BASE, nr)
#define WL_IOR(nr, type)	_IOR(WL_IOCTL_BASE, nr, type)
#define WL_IOW(nr, type)	_IOW(WL_IOCTL_BASE, nr, type)
#define WL_IOWR(nr, type)	_IOWR(WL_IOCTL_BASE, nr, type)

#define WL_IOCTL_NEW_FD WL_IOR(0x00, struct wl_fd)
#ifndef __KERNEL__
#define user_msghdr msghdr
#endif
#define WL_IOCTL_RECVMSG WL_IOWR(0x01, struct user_msghdr)
#define WL_IOCTL_SENDMSG WL_IOW(0x02, struct user_msghdr)
