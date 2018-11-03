enum forward_call {
  IOCTL,
  MMAP,
};

struct ioctl {
  unsigned int cmd;
  unsigned int len;
  char arg[128];
};

struct syscall_data {
  union {
  unsigned int call;
  unsigned int ret;
  };
  union {
    struct ioctl ioctl;
  };
};
