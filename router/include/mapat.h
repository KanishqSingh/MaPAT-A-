#ifndef MAPAT_H
#define MAPAT_H

#include <stdint.h>
#include <stdbool.h>
#include <netinet/in.h>
#include <pthread.h>
#include <linux/if_xdp.h>
#include "protocol.h"

#define MAX_STREAMS 8192
#define MAX_CLIENTS_PER_STREAM 256
#define CLIENT_TIMEOUT_SEC 3

/* Client state within a stream */
struct client_state {
    uint32_t ip;        /* Network byte order */
    uint16_t port;      /* Network byte order */
    uint32_t max_layer_allowed;
    uint64_t last_seen_time_sec;
    bool active;
};

/* Stream state */
struct stream_state {
    uint32_t stream_id;
    uint32_t upstream_ip;
    uint16_t upstream_port;
    
    int upstream_sock; /* Socket to send to and receive from upstream server */
    
    pthread_mutex_t lock; /* Protects clients map and upstream_sock */
    
    struct client_state clients[MAX_CLIENTS_PER_STREAM];
    uint32_t active_clients_count;
    uint32_t max_layer_requested;
    
    bool active;
    uint64_t last_activity_time_sec;
};

/* Global state */
struct global_state {
    struct stream_state streams[MAX_STREAMS];
    pthread_mutex_t map_lock;
    uint64_t total_packets_processed;
    uint64_t total_drops;
};

extern struct global_state g_state;

/* Hash map functions */
void stream_map_init(void);
struct stream_state *get_or_create_stream(uint32_t stream_id, uint32_t up_ip, uint16_t up_port);
void add_client_to_stream(struct stream_state *stream, uint32_t c_ip, uint16_t c_port, uint32_t layer);
void cleanup_stale_clients(void);

/* Fanout functions */
void init_fanout_engine(void);
void handle_upstream_packet(struct stream_state *stream, uint8_t *buf, size_t len);

/* AF_XDP processing */
int setup_af_xdp(const char *ifname, int queue_id);
void enter_af_xdp_loop(void);

#endif /* MAPAT_H */
