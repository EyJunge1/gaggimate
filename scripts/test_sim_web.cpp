// Link against the display-sim objects (see sim/README.md).
#include "ESPAsyncWebServer.h"
#include <cassert>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

int main(int argc, char **argv) {
    assert(argc == 2);
    SimOutput queue;
    int pair[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    assert(fcntl(pair[0], F_SETFL, O_NONBLOCK) == 0);
    std::string data(1024 * 1024, 'x');
    while (send(pair[0], data.data(), data.size(), 0) > 0) {}
    queue.append("x", 1);
    assert(queue.flush(pair[0]) && queue.offset == 0);
    queue.progress -= std::chrono::seconds(6);
    assert(!queue.flush(pair[0]));
    close(pair[0]);
    close(pair[1]);
    queue.append("x", 17 * 1024 * 1024); // rejected before dereferencing
    assert(queue.failed);

    AsyncWebServer server(atoi(argv[1]));
    server.on("/large", [](AsyncWebServerRequest *req) {
        static const std::string body(8 * 1024 * 1024, 'x');
        req->send(req->beginResponse(200, "application/octet-stream", (const uint8_t *)body.data(), body.size()));
    });
    server.on("/ping", [](AsyncWebServerRequest *req) { req->send(200, "text/plain", "ok"); });
    server.begin();
    for (int tick = 0; tick < 15000; ++tick) {
        gm_web_pump();
        usleep(1000);
    }
}
