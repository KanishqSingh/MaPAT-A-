const dgram = require('dgram');
const express = require('express');

const app = express();
const client = dgram.createSocket('udp4');

const MAPAT_MAGIC = 0x5450414D; // "MAPT"
const MAPAT_ROUTER_IP = '127.0.0.1'; // Change to router IP in real deployment
const MAPAT_ROUTER_PORT = 1611;

let currentLayer = 0;
const streamId = 12345;
const upstreamIp = '127.0.0.1'; // Change to server IP in real deployment
const upstreamPort = 5000;

function inet_aton(ip) {
    return ip.split('.').reduce((acc, octet, i) => {
        return (acc + (parseInt(octet) << (i * 8))) >>> 0;
    }, 0);
}

function buildMapatHeader(layerId) {
    const buf = Buffer.alloc(24);
    buf.writeUInt32LE(MAPAT_MAGIC, 0);
    buf.writeUInt32LE(streamId, 4);
    buf.writeUInt32LE(layerId, 8); // layer id in first 4 bytes
    buf.writeUInt32LE(1000000, 12); // max bandwidth
    buf.writeUInt32LE(inet_aton(upstreamIp), 16);
    buf.writeUInt16BE(upstreamPort, 20); // Network byte order
    buf.writeUInt16LE(0x02, 22); // Flags: CLIENT_REQ
    return buf;
}

client.on('message', (msg, rinfo) => {
    // Media packet received
    if (msg.length >= 24) {
        const receivedLayer = msg.readUInt32LE(8);
        console.log(`Received media packet from ${rinfo.address}:${rinfo.port} - Layer: ${receivedLayer}, Payload Size: ${msg.length - 24}`);
    }
});

function joinStream() {
    const buf = buildMapatHeader(currentLayer);
    client.send(buf, MAPAT_ROUTER_PORT, MAPAT_ROUTER_IP, (err) => {
        if (err) console.error(err);
        else console.log(`Requested stream ${streamId} at layer ${currentLayer}`);
    });
}

// Send heartbeat every 1 second to keep subscription alive
setInterval(joinStream, 1000);

app.get('/layer/:id', (req, res) => {
    const newLayer = parseInt(req.params.id);
    if (!isNaN(newLayer)) {
        currentLayer = newLayer;
        joinStream();
        res.send(`Changed requested layer to ${currentLayer}`);
    } else {
        res.status(400).send('Invalid layer');
    }
});

const API_PORT = process.env.PORT || 3000;
app.listen(API_PORT, () => {
    console.log(`Client API running on port ${API_PORT}`);
});
