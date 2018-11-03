all: test wayland-proxy test-wl
test: simple-gl.c
	gcc -Wall -o $@ $^ -I. -lgbm -lEGL -lGLESv2
test-wl: simple-wl-gl.c linux-dmabuf-unstable-v1-protocol.c drm-protocol.c
	gcc -Wall -o $@ $^ -I. -lgbm -lwayland-client -lEGL -lGLESv2
wayland-proxy: wayland-proxy.c
	gcc -g -Wall -o $@ $^ -lpthread
