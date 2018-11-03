#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include "forwarder.h"

#define debug(...) do { \
	fprintf(stderr, "%s:%d\n", __func__, __LINE__); \
	fprintf(stderr, __VA_ARGS__); \
} while (0)

#define bug(...) do { \
	fprintf(stderr, "%s:%d\n", __func__, __LINE__); \
	fprintf(stderr, __VA_ARGS__); \
	exit(1); \
} while (0)

static const char wname[] = "wayland-0";

struct worker {
	pthread_t tid;
	int src;
	int dst;
	int done;
	struct worker* peer;
	char buf[16384];
	char cmsg[1024];
};

void do_send(int fd, char * buf, int len){
	int ret = send(fd, buf, len, 0);
	if (ret != len) {
		bug("send buf");
	}
}

void do_sendmsg(int fd, struct msghdr* msg){
	int ret = sendmsg(fd, msg, 0);
	if (ret < 0) {
		bug("send msg");
	}
}

void close_all(struct worker *w)
{
	if (w->src >=0 ) {
		close(w->src);
		w->src = -1;
		w->peer->dst = -1;
	}
	if (w->dst >=0 ) {
		close(w->dst);
		w->dst = -1;
		w->peer->src = -1;
	}
}

void * forward_for_vm(void * arg)
{
	struct worker*  w = arg;
	int cfd = w->src;
	int wl = w->dst;
	struct cmsghdr *cmsg;

	struct iovec iov;
        struct msghdr msg = {};

	iov.iov_base = w->buf;

        for(;;) {
		iov.iov_len = sizeof(w->buf);
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;
		msg.msg_control = w->cmsg;
		msg.msg_controllen = sizeof (w->cmsg);

		ssize_t ret = recvmsg(cfd, &msg, 0);
		if (ret < 0 || (ret == 0 && msg.msg_controllen == 0)) {
			//FIXME lock
			close_all(w);
			w->done = 1;
			if (!w->peer->done)
				pthread_cancel(w->peer->tid);
			return NULL;
		}
		cmsg = CMSG_FIRSTHDR(&msg);
		if (cmsg && CMSG_NXTHDR(&msg, cmsg))
			bug("multiple cmsg");
		if (cmsg && (cmsg->cmsg_level != SOL_SOCKET ||
			     cmsg->cmsg_type != SCM_RIGHTS))
			bug("level:%d type:%d\n", cmsg->cmsg_level,
			    cmsg->cmsg_type);
		iov.iov_len = ret;
		ret = ioctl(wl, WL_IOCTL_SENDMSG, &msg);
		if (ret < 0) {
			debug("send msg fail");
			//FIXME lock
			close_all(w);
			w->done = 1;
			if (!w->peer->done)
				pthread_cancel(w->peer->tid);
			return NULL;
		}
	}
}

void * forward_for_wl(void * arg)
{
	struct worker*  w = arg;
	int wl = w->src;
	int cfd = w->dst;
	int ret;

	struct iovec iov;
        struct msghdr msg = {};

	iov.iov_base = w->buf;
	pthread_setcanceltype(PTHREAD_CANCEL_ASYNCHRONOUS, NULL);

        for(;;) {
		iov.iov_len = sizeof(w->buf);
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;
		msg.msg_control = w->cmsg;
		msg.msg_controllen = sizeof (w->cmsg);

		ret = ioctl(wl, WL_IOCTL_RECVMSG, &msg);
		if (ret < 0 || (ret == 0 && msg.msg_controllen == 0)) {
			debug("recv msg %d %d", ret, errno);
			//FIXME lock
			close_all(w);
			w->done = 1;
			if (!w->peer->done)
				pthread_cancel(w->peer->tid);
			return NULL;
		}
		if (msg.msg_controllen)
			bug("unexpected");
		do_send(cfd, w->buf, ret);
	}
}

static void create_thread(void *(*start_routing) (void *), void *arg)
{
	pthread_attr_t attr;
	int ret = pthread_attr_init(&attr);
	if (ret)
		bug("init thread attr");
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	struct worker * w = arg;
	ret = pthread_create(&w->tid, &attr, start_routing, arg);
	if (ret)
		bug("create thread %d\n", ret);
}

int open_wl_dev()
{
	int fd = open("/dev/lepton0", O_RDWR);
	if (fd < 0)
		return -1;
	struct wl_fd wl;
	int ret = ioctl(fd, WL_IOCTL_NEW_FD, &wl);
	if (ret < 0)
		return -1;
	close(fd);
	debug("Got fd %d\n", wl.fd);
	return wl.fd;
}

int main(int argc, char* argv[])
{
	struct sockaddr_un listen_addr={};
	int dst_fd, listen_fd;
	int cfd;
	int opt = 1;

	if((dst_fd = open_wl_dev()) < 0){
	    bug("connect to wl dev\n");
	}
	close(dst_fd);
	char * proxy_dir = getenv("XDG_RUNTIME_DIR");
	if (proxy_dir == NULL || !proxy_dir[0]) {
		bug("No a valid XDG_RUNTIME_DIR\n");
	}
	if((listen_fd = socket(AF_UNIX, SOCK_STREAM, 0)) < 0){
	    bug("create socket\n");
	}
	if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT,
		       &opt, sizeof(opt))) {
		bug("setsockopt");
	}
	listen_addr.sun_family = AF_UNIX;
	snprintf(listen_addr.sun_path, sizeof(listen_addr.sun_path), "%s/%s", proxy_dir, wname);
	unlink(listen_addr.sun_path);
	if (bind(listen_fd, (struct sockaddr *)&listen_addr, sizeof(listen_addr)) < 0) {
		bug("bind failed");
	}
	if (listen(listen_fd, 3) < 0) {
		bug("listen");
	}
	size_t addrlen = sizeof(listen_addr);
	for(;;) {
		cfd = accept(listen_fd, (struct sockaddr *)&listen_addr,
			    (socklen_t *) & addrlen);
		if (cfd <0) {
			bug("accept");
		}
		if((dst_fd = open_wl_dev()) < 0){
			bug("connect to wl dev\n");
		}
		struct  worker* w = malloc(sizeof(*w) * 2);
		w[0].src = cfd;
		w[0].dst = dst_fd;
		w[0].peer = &w[1];
		w[0].done = 0;
		w[1].src = dst_fd;
		w[1].dst = cfd;
		w[1].peer = &w[0];
		w[1].done = 0;
		create_thread(forward_for_vm, &w[0]);
		create_thread(forward_for_wl, &w[1]);
	}
}
