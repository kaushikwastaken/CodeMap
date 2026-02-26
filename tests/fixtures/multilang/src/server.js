import { createHandler } from './handler';
const http = require('http');

class Server {
    constructor(port) {
        this.port = port;
    }

    start() {
        const handler = createHandler();
        console.log("started");
    }
}

function createServer(port) {
    return new Server(port);
}

module.exports = { createServer };
