#include "fixture.h"
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
volatile sig_atomic_t running = 1;
void stop(int) { running = 0; }

using Clock = std::chrono::steady_clock;
constexpr size_t MaxClients = 4;
constexpr auto PartialTimeout = std::chrono::seconds(3);
constexpr auto IdleTimeout = std::chrono::seconds(60);

bool nonblocking(int fd) {
    const int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

int listenOn(uint16_t port) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    const int yes = 1;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) < 0 ||
        !nonblocking(fd) || bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0 ||
        listen(fd, 4) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

struct Client {
    int fd = -1;
    bool scpi = false;
    lab::ScpiSession text;
    lab::ModbusSession binary;
    lab::Response response{};
    size_t sent = 0;
    Clock::time_point activity{}, partialStart{}, replyStart{};

    bool pending() const { return scpi ? text.pending() : binary.pending(); }
    void disconnect() {
        if (fd >= 0) close(fd);
        fd = -1;
        text.reset();
        binary.reset();
        sent = response.size = 0;
    }
    void attach(int socketFd, bool protocol) {
        disconnect();
        fd = socketFd;
        scpi = protocol;
        activity = Clock::now();
    }
    void read(const lab::Cache& cache) {
        for (size_t budget = 0; budget < 256 && !response.size; ++budget) {
            uint8_t byte = 0;
            const ssize_t count = recv(fd, &byte, 1, 0);
            if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
            if (count <= 0) { disconnect(); return; }
            activity = Clock::now();
            if (!pending()) partialStart = activity;
            const auto result = scpi ? text.push(byte, cache, response) : binary.push(byte, cache, response);
            if (result == lab::FeedResult::Close) { disconnect(); return; }
            if (result == lab::FeedResult::Reply) {
                sent = 0;
                replyStart = activity;
            }
        }
    }
    void write() {
        const ssize_t count = send(fd, response.bytes + sent, response.size - sent, 0);
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
        if (count <= 0) { disconnect(); return; }
        activity = Clock::now();
        sent += size_t(count);
        if (sent == response.size) sent = response.size = 0;
    }
    void enforceTimeouts(Clock::time_point now) {
        if (fd >= 0 && ((pending() && now - partialStart >= PartialTimeout) ||
                        (response.size && now - replyStart >= PartialTimeout) ||
                        now - activity >= IdleTimeout))
            disconnect();
    }
};

void acceptOne(int listener, bool scpi, Client (&clients)[MaxClients]) {
    const int fd = accept(listener, nullptr, nullptr);
    if (fd < 0) return;
    if (nonblocking(fd)) {
        for (auto& client : clients) {
            if (client.fd >= 0) continue;
            client.attach(fd, scpi);
            return;
        }
    }
    close(fd);
}
} // namespace

int main(int argc, char** argv) {
    lab::Cache cache = fixtureCache();
    if (argc == 2 && strcmp(argv[1], "--stale") == 0)
        cache.fastFresh = cache.settingsFresh = cache.slowFresh = false;
    else if (argc != 1) {
        fprintf(stderr, "Usage: %s [--stale]\n", argv[0]);
        return 2;
    }
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
    signal(SIGPIPE, SIG_IGN);
    const int scpi = listenOn(15025);
    const int modbus = listenOn(1502);
    if (scpi < 0 || modbus < 0) {
        perror("listen");
        if (scpi >= 0) close(scpi);
        if (modbus >= 0) close(modbus);
        return 1;
    }
    printf("SCPI 127.0.0.1:15025, Modbus TCP 127.0.0.1:1502\n");
    fflush(stdout);
    Client clients[MaxClients];
    while (running) {
        pollfd descriptors[2+MaxClients] = {{scpi, POLLIN, 0}, {modbus, POLLIN, 0}};
        for (size_t i = 0; i < MaxClients; ++i) {
            descriptors[2+i].fd = clients[i].fd;
            descriptors[2+i].events = clients[i].response.size ? POLLOUT : POLLIN;
        }
        const int result = poll(descriptors, 2+MaxClients, 100);
        if (result < 0 && errno != EINTR) break;
        // Handle previously polled clients before accepting replacements.
        for (size_t i = 0; i < MaxClients; ++i) {
            auto& client = clients[i];
            if (client.fd < 0) continue;
            const short events = descriptors[2+i].revents;
            if (events & (POLLERR | POLLNVAL)) client.disconnect();
            else if (events & POLLOUT) client.write();
            else if (events & POLLIN) client.read(cache);
            else if (events & POLLHUP) client.disconnect();
            client.enforceTimeouts(Clock::now());
        }
        if (descriptors[0].revents & POLLIN) acceptOne(scpi, true, clients);
        if (descriptors[1].revents & POLLIN) acceptOne(modbus, false, clients);
    }
    for (auto& client : clients) client.disconnect();
    close(scpi);
    close(modbus);
    return 0;
}
