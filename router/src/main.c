#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/poll.h>

#include "../include/mapat.h"

void *cleanup_thread_func(void *arg) {
    while (1) {
        sleep(1);
        cleanup_stale_clients();
    }
    return NULL;
}

void *upstream_rx_thread_func(void *arg) {
    uint8_t buffer[65536];
    struct pollfd pfds[MAX_STREAMS];
    int stream_map[MAX_STREAMS];
    
    while (1) {
        int nfds = 0;
        
        pthread_mutex_lock(&g_state.map_lock);
        for (int i = 0; i < MAX_STREAMS; i++) {
            if (g_state.streams[i].active && g_state.streams[i].upstream_sock >= 0) {
                pfds[nfds].fd = g_state.streams[i].upstream_sock;
                pfds[nfds].events = POLLIN;
                stream_map[nfds] = i;
                nfds++;
            }
        }
        pthread_mutex_unlock(&g_state.map_lock);

        if (nfds == 0) {
            usleep(100000); // 100ms
            continue;
        }

        int ret = poll(pfds, nfds, 100);
        if (ret > 0) {
            for (int i = 0; i < nfds; i++) {
                if (pfds[i].revents & POLLIN) {
                    struct stream_state *stream = &g_state.streams[stream_map[i]];
                    ssize_t len = recv(pfds[i].fd, buffer, sizeof(buffer), 0);
                    if (len > 0) {
                        handle_upstream_packet(stream, buffer, len);
                    }
                }
            }
        }
    }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <interface>\n", argv[0]);
        return EXIT_FAILURE;
    }
    const char *ifname = argv[1];

    stream_map_init();
    init_fanout_engine();

    pthread_t cleanup_tid, rx_tid;
    pthread_create(&cleanup_tid, NULL, cleanup_thread_func, NULL);
    pthread_create(&rx_tid, NULL, upstream_rx_thread_func, NULL);

    printf("Starting MaPAT on interface %s\n", ifname);
    
    if (setup_af_xdp(ifname, 0) < 0) {
        fprintf(stderr, "Failed to setup AF_XDP. Is mapat_xdp.o built and in same dir?\n");
        return EXIT_FAILURE;
    }

    enter_af_xdp_loop();

    return EXIT_SUCCESS;
}
