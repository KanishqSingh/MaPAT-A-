CC = clang
CFLAGS = -O2 -g -Wall -I./include
LDFLAGS = -lbpf -lxdp -lpthread

all: mapat_xdp.o mapat_daemon

mapat_xdp.o: src/mapat_xdp.c
	$(CC) -O2 -target bpf -D__TARGET_ARCH_x86 -c $< -o $@

mapat_daemon: src/main.c src/af_xdp.c src/stream_map.c src/fanout.c
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

clean:
	rm -f mapat_xdp.o mapat_daemon
