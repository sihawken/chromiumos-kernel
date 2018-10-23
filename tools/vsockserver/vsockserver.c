#include <unistd.h>
#include <stdio.h>
#include <sys/socket.h>
#include <linux/vm_sockets.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <libdrm/i915_drm.h>
#include <sys/ioctl.h>
#include <errno.h>

#define PORT 30000
int main(int argc, char const *argv[])
{
	int server_fd, new_socket, valread;
	struct sockaddr_vm address = { };
	int opt = 1, ret;
	int addrlen = sizeof(address);
	char buffer[1024] = { 0 };
	int *header = (int *)buffer;

	if ((server_fd = socket(AF_VSOCK, SOCK_STREAM, 0)) == 0) {
		perror("socket failed");
		exit(EXIT_FAILURE);
	}
	if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT,
		       &opt, sizeof(opt))) {
		perror("setsockopt");
		exit(EXIT_FAILURE);
	}
	address.svm_family = AF_VSOCK;
	address.svm_port = PORT;
	address.svm_cid = VMADDR_CID_ANY;

	// Forcefully attaching socket to the port 8080 
	if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
		perror("bind failed");
		exit(EXIT_FAILURE);
	}
	if (listen(server_fd, 3) < 0) {
		perror("listen");
		exit(EXIT_FAILURE);
	}
	for (;;) {
		new_socket = accept(server_fd, (struct sockaddr *)&address,
				    (socklen_t *) & addrlen);
		if (new_socket < 0) {
			perror("accept");
			exit(EXIT_FAILURE);
		}
		ret = fork();
		if (ret < 0) {
			perror("accept");
			exit(EXIT_FAILURE);
		}
		if (!ret)
			break;
		close(new_socket);
	}
	printf("Client connected\n");
	int dev = open("/dev/dri/renderD128", O_RDWR);
	if (dev < 0) {
		printf("Can't open fd");
		return -1;
	}
	int value;
	for (;;) {
		valread = read(new_socket, buffer, 1024);
		if (valread <= 0 || valread == 1024) {
			printf("read error %d\n", valread);
			return -1;
		}
		if (header[0] == (int)DRM_IOCTL_I915_GETPARAM) {
			drm_i915_getparam_t *a =
			    (drm_i915_getparam_t *) & buffer[8];
			a->value = &value;
		}
		ret = ioctl(dev, header[0], &buffer[8]);
		if (ret == 0 && header[0] == (int)DRM_IOCTL_I915_GETPARAM) {
			drm_i915_getparam_t *a =
			    (drm_i915_getparam_t *) & buffer[8];
			a->value = (void *)value;
		}
		if (ret < 0) {
			printf("we got error! %d", header[0]);
			header[0] = -errno;
		} else
			header[0] = 0;
		ret = write(new_socket, buffer, valread);
		if (ret != valread) {
			printf("write error %d\n", ret);
			return -1;
		}
	}
}
