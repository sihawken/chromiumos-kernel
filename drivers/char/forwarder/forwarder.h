enum forward_call {
  IOCTL,
  MMAP,
  HOSTFD,
};

struct mmap {
  union {
  unsigned long off;
  unsigned long pfn;
  };
  unsigned long size;
};

struct ioctl {
  unsigned int cmd;
  unsigned int len;
  char arg[1024];
};

struct syscall_data {
  unsigned int call;
  unsigned int ret;
  union {
    struct ioctl ioctl;
    struct mmap mmap;
    int hostfd;
  };
};
