enum {
	STREAM_MAGIC = 0xbeefc1ea,
	EVENT_MAGIC,
	IPC_MAGIC,
};
struct pwrite_stream {
	unsigned int magic;
	int fd;
	unsigned int handle;
	unsigned int offset;
	unsigned int size;
};

#define IPC_PAGE_SIZE 32768

#define IPC_COUNT 4

struct ipc {
  volatile unsigned int seq;
  unsigned int cmd;
  union {
          struct {
		  int arg1;
		  int arg2;
		  int arg3;
		  int pad1;
	  };
	  struct {
		  volatile int64_t ret;
		  int64_t pad2;
	  };
	  struct {
		  int fd;
	  } ioctl;
	  struct {
		  unsigned int pn_count;
	  } hostfd;
	  struct {
		  void* addr;
	  } dmabuf;
	  struct {
		  int fd;
		  unsigned int pn_off;
		  unsigned int pn_count;
	  } mmap;
	  struct {
		  unsigned int pn_off;
		  unsigned int pn_count;
	  } munmap;
	  struct {
		  int fd;
		  int whence;
	  } lseek;
	  struct {
		  int fd;
		  uint32_t fdc;
		  uint32_t size;
	  } msg;
  };
  char data[0];
};

#define WL_IOCTL_BASE 'w'
#define VIRT_WL_MAX 32
#define WL_IO(nr)		_IO(WL_IOCTL_BASE, nr + VIRT_WL_MAX)

#define WL_CMD_NEW_RENDER_FD WL_IO(0x00)
#define WL_CMD_NEW_WL_FD WL_IO(0x01)
#define WL_CMD_NEW_MEM_FD WL_IO(0x02)
#define WL_CMD_NEW_SYNC_FD WL_IO(0x03)
#define WL_CMD_RECVMSG WL_IO(0x04)
#define WL_CMD_SENDMSG WL_IO(0x05)
#define WL_CMD_MMAP WL_IO(0x06)
#define WL_CMD_MUNMAP WL_IO(0x07)
#define WL_CMD_LSEEK WL_IO(0x08)
#define WL_CMD_CLEAR_COUNTER WL_IO(0x09)
#define WL_CMD_SHOW_COUNTER WL_IO(0x0A)
#define WL_CMD_NEW_DMABUF WL_IO(0x0B)

#define SW_SYNC_IOC_MAGIC	'W'

struct sw_sync_create_fence_data {
	unsigned int	value;
	char	name[32];
	int	fence; /* fd of new fence */
};

#define SW_SYNC_IOC_CREATE_FENCE	_IOWR(SW_SYNC_IOC_MAGIC, 0,\
		struct sw_sync_create_fence_data)

#define SW_SYNC_IOC_INC			_IOW(SW_SYNC_IOC_MAGIC, 1, __u32)

#define KVM_HC_FORWARDING 70
