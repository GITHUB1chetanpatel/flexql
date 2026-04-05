/*
 * server_main.cpp – FlexQL server entry point.
 *
 * Usage: ./flexql-server [port]
 *        Default port: 9000
 */

#include "network/server_net.h"
#include "storage/storage.h"
#include "cache/cache.h"

#include <cstdio>
#include <cstdlib>

int main(int argc, char *argv[]) {
    int port = 9000;
    if (argc >= 2) {
        port = std::atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[1]);
            return 1;
        }
    }

    Database db;
    LRUCache cache(256);   /* 256-entry LRU cache */

    return run_server(port, db, cache);
}
