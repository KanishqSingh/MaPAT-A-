const dgram = require('dgram');
const server = dgram.createSocket('udp4');

const MAPAT_MAGIC = 0x5450414D; // "MAPT"
const PORT = 5000;

const routers = new Set(); // We store the IP/Port of the MaPAT router to send media to

function buildMapatHeader(streamId, layerId) {
    const buf = Buffer.alloc(24);
    buf.writeUInt32LE(MAPAT_MAGIC, 0);
    buf.writeUInt32LE(streamId, 4);
    buf.writeUInt32LE(layerId, 8); 
    buf.writeUInt32LE(1000000, 12);
    buf.writeUInt32LE(0, 16); 
    buf.writeUInt16BE(0, 20); 
    buf.writeUInt16LE(0x00, 22); // Just media, no flags
    return buf;
}

server.on('message', (msg, rinfo) => {
    if (msg.length >= 24) {
        const magic = msg.readUInt32LE(0);
        if (magic === MAPAT_MAGIC) {
            const streamId = msg.readUInt32LE(4);
            const flags = msg.readUInt16LE(22);
            if (flags & 0x02) {
                // Client request from router
                const routerKey = `${rinfo.address}:${rinfo.port}`;
                if (!routers.has(routerKey)) {
                    routers.add(routerKey);
                    console.log(`New router connected: ${routerKey} for stream ${streamId}`);
                }
            }
        }
    }
});

server.bind(PORT, () => {
    console.log(`Media Server listening on port ${PORT}`);
});

// Simulate media generation
const streamId = 12345;
let seq = 0;

setInterval(() => {
    if (routers.size === 0) return;
    
    // Simulate layers 0, 1, 2
    for (let layer = 0; layer <= 2; layer++) {
        const header = buildMapatHeader(streamId, layer);
        const payload = Buffer.from(`Simulated video frame ${seq} for layer ${layer}`);
        const packet = Buffer.concat([header, payload]);
        
        routers.forEach(router => {
            const [ip, port] = router.split(':');
            server.send(packet, parseInt(port), ip);
        });
    }
    seq++;
}, 33); // ~30fps
