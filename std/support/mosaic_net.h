#ifndef MOSAIC_NET_H
#define MOSAIC_NET_H

#include <stddef.h>

typedef long long mosaic_net_handle;

mosaic_net_handle mosaic_net_tcp_connect(const char* host, size_t host_length, int port);
mosaic_net_handle mosaic_net_tcp_listen(const char* host, size_t host_length, int port);
mosaic_net_handle mosaic_net_tcp_accept(mosaic_net_handle listener);
long long mosaic_net_send(mosaic_net_handle socket, const unsigned char* data, size_t length);
long long mosaic_net_recv(mosaic_net_handle socket, unsigned char* data, size_t length);
void mosaic_net_close(mosaic_net_handle socket);
int mosaic_net_shutdown_write(mosaic_net_handle socket);
int mosaic_net_local_port(mosaic_net_handle socket);

mosaic_net_handle mosaic_net_udp_bind(const char* host, size_t host_length, int port);
mosaic_net_handle mosaic_net_udp_connect(const char* host, size_t host_length, int port);
long long mosaic_net_udp_send_to(
    mosaic_net_handle socket,
    const unsigned char* data,
    size_t length,
    const char* host,
    size_t host_length,
    int port
);
long long mosaic_net_udp_recv_from(
    mosaic_net_handle socket,
    unsigned char* data,
    size_t length,
    char* host,
    size_t host_capacity,
    int* port
);

#endif
