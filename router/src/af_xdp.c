#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>
#include <pthread.h>
#include <bpf/libbpf.h>
#include <bpf/bpf.h>
#include <xdp/libxdp.h>
#include <xdp/xsk.h>
#include <linux/if_link.h>
#include <net/if.h>
#include <linux/if_ether.h>
#include <linux/ip.h>
#include <linux/udp.h>

#include "../include/mapat.h"

#define NUM_FRAMES 4096
#define FRAME_SIZE XSK_UMEM__DEFAULT_FRAME_SIZE
#define BATCH_SIZE 64

static struct xsk_umem *umem;
static struct xsk_socket *xsk;
static struct xsk_ring_prod fill_ring;
static struct xsk_ring_cons comp_ring;
static struct xsk_ring_cons rx_ring;
static struct xsk_ring_prod tx_ring;
static void *umem_buffer;

int setup_af_xdp(const char *ifname, int queue_id) {
    int ret;
    uint32_t prog_id;
    int ifindex = if_nametoindex(ifname);
    
    // Load XDP program
    struct xdp_program *prog = xdp_program__open_file("mapat_xdp.o", "xdp", NULL);
    if (libxdp_get_error(prog)) {
        fprintf(stderr, "Failed to load mapat_xdp.o\n");
        return -1;
    }
    
    ret = xdp_program__attach(prog, ifindex, XDP_MODE_NATIVE, 0);
    if (ret) {
        ret = xdp_program__attach(prog, ifindex, XDP_MODE_SKB, 0);
        if (ret) {
            fprintf(stderr, "Failed to attach XDP program\n");
            return -1;
        }
    }

    int xsks_map_fd = bpf_obj_get("/sys/fs/bpf/xsks_map"); // Simplified map retrieval, typically from object
    // Note: For a robust implementation, the map fd should be retrieved from the loaded bpf object.
    
    /* Allocate UMEM memory */
    if (posix_memalign(&umem_buffer, getpagesize(), NUM_FRAMES * FRAME_SIZE)) {
        return -1;
    }
    
    ret = xsk_umem__create(&umem, umem_buffer, NUM_FRAMES * FRAME_SIZE, &fill_ring, &comp_ring, NULL);
    if (ret) return -1;
    
    struct xsk_socket_config xsk_cfg = {
        .rx_size = XSK_RING_CONS__DEFAULT_NUM_DESCS,
        .tx_size = XSK_RING_PROD__DEFAULT_NUM_DESCS,
        .libxdp_flags = 0,
        .xdp_flags = XDP_USE_NEED_WAKEUP,
        .bind_flags = XDP_USE_NEED_WAKEUP
    };
    
    ret = xsk_socket__create(&xsk, ifname, queue_id, umem, &rx_ring, &tx_ring, &xsk_cfg);
    if (ret) return -1;
    
    // Pre-fill ring
    uint32_t idx;
    ret = xsk_ring_prod__reserve(&fill_ring, XSK_RING_PROD__DEFAULT_NUM_DESCS, &idx);
    for (int i = 0; i < ret; i++) {
        *xsk_ring_prod__fill_addr(&fill_ring, idx++) = i * FRAME_SIZE;
    }
    xsk_ring_prod__submit(&fill_ring, ret);
    
    return 0;
}

static void process_packet(void *pkt, size_t len) {
    if (len < sizeof(struct ethhdr) + sizeof(struct iphdr) + sizeof(struct udphdr) + sizeof(struct mapat_header))
        return;

    struct ethhdr *eth = pkt;
    struct iphdr *ip = (struct iphdr *)(eth + 1);
    struct udphdr *udp = (struct udphdr *)(ip + 1);
    struct mapat_header *mhdr = (struct mapat_header *)(udp + 1);

    if (mhdr->magic != MAPAT_MAGIC) return;

    __atomic_fetch_add(&g_state.total_packets_processed, 1, __ATOMIC_RELAXED);

    struct stream_state *stream = get_or_create_stream(mhdr->stream_id, mhdr->upstream_ip, mhdr->upstream_port);
    if (!stream) {
        __atomic_fetch_add(&g_state.total_drops, 1, __ATOMIC_RELAXED);
        return;
    }

    if (mhdr->flags & MAPAT_FLAG_CLIENT_REQ) {
        // Client joining
        add_client_to_stream(stream, ip->saddr, udp->source, mhdr->layer_id);
        
        // Forward request upstream to trigger stream (only if client is asking for more)
        if (stream->upstream_sock >= 0) {
            struct sockaddr_in up_addr;
            up_addr.sin_family = AF_INET;
            up_addr.sin_port = stream->upstream_port;
            up_addr.sin_addr.s_addr = stream->upstream_ip;
            
            // Just forward the request packet
            sendto(stream->upstream_sock, (uint8_t*)mhdr, len - (sizeof(*eth)+sizeof(*ip)+sizeof(*udp)), 
                   0, (struct sockaddr*)&up_addr, sizeof(up_addr));
        }
    }
}

void enter_af_xdp_loop(void) {
    struct pollfd fds[1];
    int ret, nfds = 1;
    
    fds[0].fd = xsk_socket__fd(xsk);
    fds[0].events = POLLIN;

    while (1) {
        if (xsk_ring_prod__needs_wakeup(&fill_ring)) {
            ret = poll(fds, nfds, 10);
            if (ret <= 0) continue;
        }

        uint32_t idx_rx, idx_fq;
        uint32_t rcvd = xsk_ring_cons__peek(&rx_ring, BATCH_SIZE, &idx_rx);
        if (!rcvd) continue;

        uint32_t free_frames[BATCH_SIZE];

        for (int i = 0; i < rcvd; i++) {
            uint64_t addr = *xsk_ring_cons__rx_desc(&rx_ring, idx_rx).addr;
            uint32_t len = *xsk_ring_cons__rx_desc(&rx_ring, idx_rx++).len;
            
            void *pkt = xsk_umem__get_data(umem_buffer, addr);
            process_packet(pkt, len);
            
            free_frames[i] = addr;
        }

        xsk_ring_cons__release(&rx_ring, rcvd);

        ret = xsk_ring_prod__reserve(&fill_ring, rcvd, &idx_fq);
        while (ret != rcvd) {
            ret = xsk_ring_prod__reserve(&fill_ring, rcvd, &idx_fq);
        }
        for (int i = 0; i < rcvd; i++) {
            *xsk_ring_prod__fill_addr(&fill_ring, idx_fq++) = free_frames[i];
        }
        xsk_ring_prod__submit(&fill_ring, rcvd);
    }
}
