function createHandler() {
    return function(req, res) {
        res.end("ok");
    };
}

const processRequest = (req) => {
    return req.url;
};

module.exports = { createHandler, processRequest };
