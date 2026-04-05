#pragma once
#ifndef CLIENT_NET_H
#define CLIENT_NET_H

#include <string>

/**
 * net_connect   – Create a TCP socket and connect to host:port.
 * @return  socket fd on success, -1 on error
 */
int net_connect(const char *host, int port);

/**
 * net_send_sql  – Send a length-prefixed SQL message.
 * @return  true on success
 */
bool net_send_sql(int fd, const std::string &sql);

/**
 * net_recv_response – Receive the complete server response.
 * Reads until the server sends "OK\n" or "ERR\t…\n".
 * @return  true on success (response text stored in @out)
 */
bool net_recv_response(int fd, std::string &out);

/**
 * net_close – Close socket.
 */
void net_close(int fd);

#endif /* CLIENT_NET_H */
