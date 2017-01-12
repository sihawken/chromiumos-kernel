#ifndef _LINUX_VIRTWL_H
#define _LINUX_VIRTWL_H

#include <asm/ioctl.h>

#define VIRTWL_SEND_MAX_ALLOCS 16

#define VIRTWL_IOCTL_BASE 'w'
#define VIRTWL_IO(nr) 		_IO(VIRTWL_IOCTL_BASE,nr)
#define VIRTWL_IOR(nr,type)	_IOR(VIRTWL_IOCTL_BASE,nr,type)
#define VIRTWL_IOW(nr,type)	_IOW(VIRTWL_IOCTL_BASE,nr,type)
#define VIRTWL_IOWR(nr,type)	_IOWR(VIRTWL_IOCTL_BASE,nr,type)

struct virtwl_ioctl_alloc {
	uint32_t size;
	uint32_t flags;
	int fd;
};


struct virtwl_ioctl_send {
	int fds[VIRTWL_SEND_MAX_ALLOCS];
	uint32_t len;
	uint8_t data[0];
};

#define VIRTWL_IOCTL_ALLOC VIRTWL_IOWR(0x00, struct virtwl_ioctl_alloc)
#define VIRTWL_IOCTL_SEND VIRTWL_IOW(0x01, struct virtwl_ioctl_send)
#define VIRTWL_IOCTL_MAXNR 1


#endif /* _LINUX_VIRTWL_H */

