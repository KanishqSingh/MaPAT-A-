#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <linux/types.h>

#define MAPAT_MAGIC 0x5450414D /* "MAPT" in little endian */
#define MAPAT_PORT 1611

/* Flags */
#define MAPAT_FLAG_KEY_FRAME 0x01
#define MAPAT_FLAG_CLIENT_REQ 0x02

struct mapat_header {
    __u32 magic;
    __u32 stream_id;
    __u32 layer_id;
    __u32 max_bandwidth;
    __u32 upstream_ip;   /* Network byte order */
    __u16 upstream_port; /* Network byte order */
    __u16 flags;
} __attribute__((packed));

#endif /* PROTOCOL_H */
