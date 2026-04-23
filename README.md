# MaPAT (Multicast-aware Port Address Translation)

MaPAT is an application-aware edge routing and UDP stream aggregation proxy designed for high-performance live streaming. It converts N identical unicast client requests into 1 upstream fetch and N local multicast/fan-out deliveries.

## System Architecture

**Core Components:**
1. **Packet Interceptor (XDP):** Runs in the kernel (eBPF) to intercept incoming UDP packets destined for the MaPAT port (default 1611). Non-MaPAT traffic is passed to the kernel's normal network stack.
2. **Userspace Router Daemon:** Written in C, receives packets from XDP via zero-copy AF_XDP sockets. It maintains stream states, client states, and handles fan-out.
3. **Stream Registry:** A lock-free hash map (using FNV-1a) mapping `(Upstream IP, Port, Stream ID)` to a stream state.
4. **Client Registry:** Tracks connected clients and their requested maximum layer (for SVC/Simulcast).
5. **Fan-out Engine:** Delivers upstream media packets to eligible clients using batched `sendmmsg` calls over non-blocking UDP sockets. If a client's buffer is full or there is memory pressure, packets are silently dropped (loss-tolerant design).
6. **Client API:** A Node.js application to request streams via the MaPAT edge router.
7. **Upstream Server:** A simple Node.js media server sending simulated video data over UDP.

## Protocol Specification

MaPAT uses a custom UDP protocol for both client-to-router requests and router-to-client/server media delivery.

**Header Format (16 Bytes):**
```
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                       Magic ("MAPT")                          |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                         Stream ID                             |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|          Layer ID             |         Quality Tier          |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|       Max Bandwidth           |  Flags      |  Reserved       |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                        Upstream IP                            |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|       Upstream Port           |       Reserved                |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|                    Payload begins here                        |
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```
*(Note: To keep it concise and fixed size, we assume a 24-byte header here including upstream info for initial requests. See `protocol.h` for exact `struct`).*

## Deployment Guide

### Prerequisites
- Linux Kernel 5.15+ (for AF_XDP and libbpf support)
- `clang`, `llvm`, `libbpf-dev`, `libxdp-dev`, `make`, `pkg-config`
- `iproute2`, `ethtool`
- Node.js (v16+)

### Build Router
```bash
cd router
make
```

### Run Server & Client
```bash
# Terminal 1: Upstream Media Server
cd server
npm install
node index.js

# Terminal 2: Run Router
cd router
sudo ./mapat_daemon eth0

# Terminal 3: Client
cd client
npm install
node index.js
```

### XDP Attach Details
The `mapat_daemon` uses `libbpf` and `libxdp` to automatically load and attach the XDP program to the specified interface.
You can manually inspect the XDP attachment via:
```bash
ip link show eth0
bpftool prog show
```
