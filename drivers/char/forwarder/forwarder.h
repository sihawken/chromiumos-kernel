enum forward_call {
  IOCTL,
  MMAP,
  HOSTFD,
  MUNMAP,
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
