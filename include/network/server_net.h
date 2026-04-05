#pragma once
#ifndef SERVER_NET_H
#define SERVER_NET_H

#include "storage/storage.h"
#include "cache/cache.h"
#include <string>

/**
 * run_server  – Start the FlexQL TCP server (single-threaded).
 *
 * Listens on @port and handles one client connection at a time
 * using a select/accept loop.  Each client sends SQL strings and
 * receives response lines as defined in protocol.h.
 *
 * @port     TCP port to listen on
 * @db       Shared in-memory database
 * @cache    Shared LRU cache
 * @return   0 on clean shutdown, -1 on fatal error
 */
int run_server(int port, Database &db, LRUCache &cache);

#endif /* SERVER_NET_H */
