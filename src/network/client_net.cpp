/*
 * client_net.cpp – TCP client networking for FlexQL.
 *
 * Implements the same length-prefixed protocol as server_net.cpp.
 */

#include "network/client_net.h"
#include "common/protocol.h"

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <cstring>
#include <cstdint>
#include <cstdio>

/* ─── net_connect ─────────────────────────────────────────────── */

int net_connect(const char *host, int port) {
    struct addrinfo hints{}, *res = nullptr;
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    std::string port_str = std::to_string(port);
    if (getaddrinfo(host, port_str.c_str(), &hints, &res) != 0) {
        perror("getaddrinfo");
        return -1;
    }

    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) { freeaddrinfo(res); perror("socket"); return -1; }

    if (connect(fd, res->ai_addr, res->ai_addrlen) < 0) {
        perror("connect");
        freeaddrinfo(res);
        ::close(fd);
        return -1;
    }

    freeaddrinfo(res);
    return fd;
}

/* ─── net_send_sql ────────────────────────────────────────────── */

bool net_send_sql(int fd, const std::string &sql) {
    uint32_t len = static_cast<uint32_t>(sql.size());
    uint8_t  hdr[4] = {
        static_cast<uint8_t>((len >> 24) & 0xFF),
        static_cast<uint8_t>((len >> 16) & 0xFF),
        static_cast<uint8_t>((len >>  8) & 0xFF),
        static_cast<uint8_t>( len        & 0xFF),
    };

    auto send_all = [&](const char *buf, std::size_t n) -> bool {
        std::size_t sent = 0;
        while (sent < n) {
            ssize_t w = send(fd, buf + sent, n - sent, 0);
            if (w <= 0) return false;
            sent += static_cast<std::size_t>(w);
        }
        return true;
    };

    return send_all(reinterpret_cast<char*>(hdr), 4) &&
           send_all(sql.c_str(), sql.size());
}

/* ─── net_recv_response ───────────────────────────────────────── */

bool net_recv_response(int fd, std::string &out) {
    out.clear();
    char buf[4096];

    while (true) {
        ssize_t r = recv(fd, buf, sizeof(buf) - 1, 0);
        if (r <= 0) return false;
        buf[r] = '\0';
        out   += buf;

        /* Response is complete when the last line is OK\n or ERR\t…\n */
        /* We scan backwards for the terminal marker */
        auto pos_ok  = out.rfind("\nOK\n");
        auto pos_err = out.rfind("\nERR\t");
        if (pos_ok  != std::string::npos) break;
        if (pos_err != std::string::npos) break;
        /* Handle first-line OK/ERR (no preceding \n) */
        if (out.size() >= 3 &&
            (out.substr(0, 3) == "OK\n" ||
             out.substr(0, 4) == "ERR\t")) break;
    }
    return true;
}

/* ─── net_close ───────────────────────────────────────────────── */

void net_close(int fd) {
    if (fd >= 0) ::close(fd);
}
