#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

#include "../include/mapat.h"

struct global_state g_state;

/* FNV-1a Hash */
static uint32_t fnv1a_hash(uint32_t stream_id) {
    uint32_t hash = 2166136261u;
    uint8_t *bytes = (uint8_t *)&stream_id;
    for (int i = 0; i < 4; i++) {
        hash ^= bytes[i];
        hash *= 16777619;
    }
    return hash;
}

void stream_map_init(void) {
    memset(&g_state, 0, sizeof(g_state));
    pthread_mutex_init(&g_state.map_lock, NULL);
    for (int i = 0; i < MAX_STREAMS; i++) {
        pthread_mutex_init(&g_state.streams[i].lock, NULL);
    }
}

static uint64_t get_current_time_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec;
}

struct stream_state *get_or_create_stream(uint32_t stream_id, uint32_t up_ip, uint16_t up_port) {
    uint32_t hash = fnv1a_hash(stream_id) % MAX_STREAMS;
    
    pthread_mutex_lock(&g_state.map_lock);
    
    // Simple linear probe for collision resolution
    for (int i = 0; i < MAX_STREAMS; i++) {
        int idx = (hash + i) % MAX_STREAMS;
        struct stream_state *s = &g_state.streams[idx];
        
        if (s->active && s->stream_id == stream_id) {
            pthread_mutex_unlock(&g_state.map_lock);
            return s;
        }
        
        if (!s->active) {
            s->active = true;
            s->stream_id = stream_id;
            s->upstream_ip = up_ip;
            s->upstream_port = up_port;
            s->active_clients_count = 0;
            s->max_layer_requested = 0;
            s->last_activity_time_sec = get_current_time_sec();
            
            // Open upstream socket (UDP, non-blocking)
            s->upstream_sock = socket(AF_INET, SOCK_DGRAM, 0);
            if (s->upstream_sock >= 0) {
                int flags = fcntl(s->upstream_sock, F_GETFL, 0);
                fcntl(s->upstream_sock, F_SETFL, flags | O_NONBLOCK);
            }
            
            pthread_mutex_unlock(&g_state.map_lock);
            return s;
        }
    }
    
    pthread_mutex_unlock(&g_state.map_lock);
    return NULL; // OOM or hash map full
}

static void update_max_layer(struct stream_state *stream) {
    uint32_t max_layer = 0;
    for (int i = 0; i < MAX_CLIENTS_PER_STREAM; i++) {
        if (stream->clients[i].active && stream->clients[i].max_layer_allowed > max_layer) {
            max_layer = stream->clients[i].max_layer_allowed;
        }
    }
    stream->max_layer_requested = max_layer;
}

void add_client_to_stream(struct stream_state *stream, uint32_t c_ip, uint16_t c_port, uint32_t layer) {
    pthread_mutex_lock(&stream->lock);
    
    uint64_t now = get_current_time_sec();
    stream->last_activity_time_sec = now;
    
    // Look for existing
    int free_idx = -1;
    for (int i = 0; i < MAX_CLIENTS_PER_STREAM; i++) {
        struct client_state *c = &stream->clients[i];
        if (c->active && c->ip == c_ip && c->port == c_port) {
            c->max_layer_allowed = layer;
            c->last_seen_time_sec = now;
            update_max_layer(stream);
            pthread_mutex_unlock(&stream->lock);
            return;
        }
        if (!c->active && free_idx == -1) {
            free_idx = i;
        }
    }
    
    // Add new client
    if (free_idx != -1) {
        struct client_state *c = &stream->clients[free_idx];
        c->active = true;
        c->ip = c_ip;
        c->port = c_port;
        c->max_layer_allowed = layer;
        c->last_seen_time_sec = now;
        stream->active_clients_count++;
        update_max_layer(stream);
    } else {
        // Drop client (loss-tolerant)
        __atomic_fetch_add(&g_state.total_drops, 1, __ATOMIC_RELAXED);
    }
    
    pthread_mutex_unlock(&stream->lock);
}

void cleanup_stale_clients(void) {
    uint64_t now = get_current_time_sec();
    for (int i = 0; i < MAX_STREAMS; i++) {
        struct stream_state *s = &g_state.streams[i];
        if (!s->active) continue;
        
        pthread_mutex_lock(&s->lock);
        bool changed = false;
        for (int j = 0; j < MAX_CLIENTS_PER_STREAM; j++) {
            struct client_state *c = &s->clients[j];
            if (c->active && (now - c->last_seen_time_sec > CLIENT_TIMEOUT_SEC)) {
                c->active = false;
                s->active_clients_count--;
                changed = true;
            }
        }
        if (changed) {
            update_max_layer(s);
        }
        if (s->active_clients_count == 0 && (now - s->last_activity_time_sec > CLIENT_TIMEOUT_SEC + 2)) {
            // Teardown stream
            s->active = false;
            if (s->upstream_sock >= 0) {
                close(s->upstream_sock);
                s->upstream_sock = -1;
            }
        }
        pthread_mutex_unlock(&s->lock);
    }
}
