import socket
import struct
import time
import threading

MAPAT_MAGIC = 0x5450414D
ROUTER_IP = "127.0.0.1"
ROUTER_PORT = 1611
STREAM_ID = 12345
UPSTREAM_IP = "127.0.0.1"
UPSTREAM_PORT = 5000

def inet_aton(ip):
    parts = ip.split('.')
    return (int(parts[0]) | (int(parts[1]) << 8) | (int(parts[2]) << 16) | (int(parts[3]) << 24))

def build_mapat_header(layer_id):
    ip_int = inet_aton(UPSTREAM_IP)
    # <I = little endian uint32, >H = big endian uint16
    return struct.pack("<III I I", MAPAT_MAGIC, STREAM_ID, layer_id, 1000000, ip_int) + \
           struct.pack(">H", UPSTREAM_PORT) + \
           struct.pack("<H", 0x02) # flags

def simulate_client(client_id, target_layer):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(1.0)
    
    header = build_mapat_header(target_layer)
    packets_received = 0
    
    start_time = time.time()
    
    # Send join request
    sock.sendto(header, (ROUTER_IP, ROUTER_PORT))
    
    while time.time() - start_time < 5.0: # Run for 5 seconds
        try:
            data, _ = sock.recvfrom(2048)
            if len(data) >= 24:
                magic, sid, layer = struct.unpack("<III", data[:12])
                if magic == MAPAT_MAGIC and layer <= target_layer:
                    packets_received += 1
        except socket.timeout:
            # Re-send heartbeat
            sock.sendto(header, (ROUTER_IP, ROUTER_PORT))
            
    print(f"Client {client_id} (Layer {target_layer}) received {packets_received} packets in 5 seconds.")
    sock.close()

if __name__ == "__main__":
    print("Starting Load Test...")
    threads = []
    
    # Spawn 50 clients
    for i in range(50):
        target_layer = i % 3 # Spread across layers 0, 1, 2
        t = threading.Thread(target_layer=simulate_client, args=(i, target_layer))
        threads.append(t)
        t.start()
        
    for t in threads:
        t.join()
        
    print("Load Test Complete.")
