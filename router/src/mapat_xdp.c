#include <linux/bpf.h>
#include <linux/if_ether.h>
#include <linux/ip.h>
#include <linux/udp.h>
#include <linux/in.h>
#include <bpf/bpf_helpers.h>

#include "protocol.h"

/* eBPF Map for AF_XDP sockets */
struct {
    __uint(type, BPF_MAP_TYPE_XSKMAP);
    __type(key, __u32);
    __type(value, __u32);
    __uint(max_entries, 64);
} xsks_map SEC(".maps");

/* Per-CPU stats map */
struct {
    __uint(type, BPF_MAP_TYPE_PERCPU_ARRAY);
    __type(key, __u32);
    __type(value, __u64);
    __uint(max_entries, 1);
} stats_map SEC(".maps");

SEC("xdp")
int mapat_xdp_prog(struct xdp_md *ctx)
{
    void *data_end = (void *)(long)ctx->data_end;
    void *data = (void *)(long)ctx->data;

    struct ethhdr *eth = data;
    if ((void *)(eth + 1) > data_end)
        return XDP_PASS;

    if (eth->h_proto != __constant_htons(ETH_P_IP))
        return XDP_PASS;

    struct iphdr *ip = (void *)(eth + 1);
    if ((void *)(ip + 1) > data_end)
        return XDP_PASS;

    if (ip->protocol != IPPROTO_UDP)
        return XDP_PASS;

    struct udphdr *udp = (void *)(ip + 1);
    if ((void *)(udp + 1) > data_end)
        return XDP_PASS;

    /* Check if destination port is MaPAT port */
    if (udp->dest != __constant_htons(MAPAT_PORT))
        return XDP_PASS;

    /* Verify minimum size for MaPAT Header */
    struct mapat_header *mhdr = (void *)(udp + 1);
    if ((void *)(mhdr + 1) > data_end)
        return XDP_PASS;

    /* Verify Magic "MAPT" */
    if (mhdr->magic != MAPAT_MAGIC)
        return XDP_PASS;

    /* Update stats */
    __u32 key = 0;
    __u64 *count = bpf_map_lookup_elem(&stats_map, &key);
    if (count) {
        *count += 1;
    }

    /* Redirect packet to AF_XDP socket associated with the queue */
    return bpf_redirect_map(&xsks_map, ctx->rx_queue_index, XDP_PASS);
}

char _license[] SEC("license") = "GPL";
