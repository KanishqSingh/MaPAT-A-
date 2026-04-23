#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <errno.h>

#include "../include/mapat.h"

static int fanout_sock = -1;

void init_fanout_engine(void) {
    fanout_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (fanout_sock < 0) {
        perror("fanout socket");
        exit(EXIT_FAILURE);
    }
}

void handle_upstream_packet(struct stream_state *stream, uint8_t *buf, size_t len) {
    if (len < sizeof(struct mapat_header)) return;
    
    struct mapat_header *hdr = (struct mapat_header *)buf;
    uint32_t pkt_layer = hdr->layer_id;
    
    pthread_mutex_lock(&stream->lock);
    
    // If layer > max_requested, drop it
    if (pkt_layer > stream->max_layer_requested) {
        __atomic_fetch_add(&g_state.total_drops, 1, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&stream->lock);
        return;
    }
    
    // Batching with sendmmsg
    struct mmsghdr msgs[MAX_CLIENTS_PER_STREAM];
    struct iovec iovs[MAX_CLIENTS_PER_STREAM];
    struct sockaddr_in addrs[MAX_CLIENTS_PER_STREAM];
    
    int vlen = 0;
    
    for (int i = 0; i < MAX_CLIENTS_PER_STREAM; i++) {
        struct client_state *c = &stream->clients[i];
        if (c->active && c->max_layer_allowed >= pkt_layer) {
            memset(&msgs[vlen], 0, sizeof(struct mmsghdr));
            
            addrs[vlen].sin_family = AF_INET;
            addrs[vlen].sin_port = c->port;
            addrs[vlen].sin_addr.s_addr = c->ip;
            
            iovs[vlen].iov_base = buf;
            iovs[vlen].iov_len = len;
            
            msgs[vlen].msg_hdr.msg_name = &addrs[vlen];
            msgs[vlen].msg_hdr.msg_namelen = sizeof(struct sockaddr_in);
            msgs[vlen].msg_hdr.msg_iov = &iovs[vlen];
            msgs[vlen].msg_hdr.msg_iovlen = 1;
            
            vlen++;
        }
    }
    
    pthread_mutex_unlock(&stream->lock);
    
    if (vlen > 0) {
        int ret = sendmmsg(fanout_sock, msgs, vlen, MSG_DONTWAIT);
        if (ret < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            // Drop on congestion or error
            __atomic_fetch_add(&g_state.total_drops, vlen, __ATOMIC_RELAXED);
        }
    }
}
