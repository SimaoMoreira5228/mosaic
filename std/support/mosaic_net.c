#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif

#include "mosaic_net.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET native_socket;
typedef int native_length;
#define MOSAIC_INVALID_SOCKET INVALID_SOCKET
static int mosaic_net_ready(void) {
    static int ready = 0;
    if (ready) {
        return 0;
    }
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        return -1;
    }
    ready = 1;
    return 0;
}
static void mosaic_net_close_native(native_socket socket) {
    closesocket(socket);
}
static int mosaic_net_shutdown_native(native_socket socket) {
    return shutdown(socket, SD_SEND);
}
#else
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int native_socket;
typedef socklen_t native_length;
#define MOSAIC_INVALID_SOCKET (-1)
static int mosaic_net_ready(void) {
    return 0;
}
static void mosaic_net_close_native(native_socket socket) {
    close(socket);
}
static int mosaic_net_shutdown_native(native_socket socket) {
    return shutdown(socket, SHUT_WR);
}
#endif

static mosaic_net_handle handle_of(native_socket socket) {
    return (mosaic_net_handle)socket;
}

static native_socket socket_of(mosaic_net_handle handle) {
    return (native_socket)handle;
}

static int copy_text(const char* text, size_t length, char* out, size_t capacity) {
    if (length == 0) {
        return 0;
    }
    if (text == NULL || length >= capacity) {
        return -1;
    }
    memcpy(out, text, length);
    out[length] = '\0';
    return 1;
}

static int format_port(int port, char out[8]) {
    if (port < 0 || port > 65535) {
        return -1;
    }
    snprintf(out, 8, "%d", port);
    return 0;
}

static int send_limits(size_t length) {
    if (length > (size_t)INT_MAX) {
        return INT_MAX;
    }
    return (int)length;
}

static int port_from_address(const struct sockaddr_storage* storage) {
    const struct sockaddr* base = (const struct sockaddr*)storage;
    if (base->sa_family == AF_INET) {
        const struct sockaddr_in* address = (const struct sockaddr_in*)storage;
        return (int)ntohs(address->sin_port);
    }
    if (base->sa_family == AF_INET6) {
        const struct sockaddr_in6* address = (const struct sockaddr_in6*)storage;
        return (int)ntohs(address->sin6_port);
    }
    return -1;
}

static mosaic_net_handle connect_socket(int type, const char* host, size_t host_length, int port) {
    if (mosaic_net_ready() != 0) {
        return -1;
    }
    char host_buffer[256];
    char port_buffer[8];
    const int host_result = copy_text(host, host_length, host_buffer, sizeof(host_buffer));
    if (host_result < 0 || format_port(port, port_buffer) != 0) {
        return -1;
    }
    const char* node = host_result == 0 ? NULL : host_buffer;
    struct addrinfo* addresses = NULL;
    if (getaddrinfo(node, port_buffer, NULL, &addresses) != 0) {
        return -1;
    }
    native_socket result = MOSAIC_INVALID_SOCKET;
    for (struct addrinfo* current = addresses; current != NULL; current = current->ai_next) {
        if (current->ai_socktype != type) {
            continue;
        }
        native_socket candidate =
            socket(current->ai_family, current->ai_socktype, current->ai_protocol);
        if (candidate == MOSAIC_INVALID_SOCKET) {
            continue;
        }
        if (connect(candidate, current->ai_addr, (native_length)current->ai_addrlen) == 0) {
            result = candidate;
            break;
        }
        mosaic_net_close_native(candidate);
    }
    freeaddrinfo(addresses);
    return result == MOSAIC_INVALID_SOCKET ? -1 : handle_of(result);
}

static mosaic_net_handle bind_socket(int type, const char* host, size_t host_length, int port) {
    if (mosaic_net_ready() != 0) {
        return -1;
    }
    char host_buffer[256];
    char port_buffer[8];
    const int host_result = copy_text(host, host_length, host_buffer, sizeof(host_buffer));
    if (host_result < 0 || format_port(port, port_buffer) != 0) {
        return -1;
    }
    const char* node = host_result == 0 ? NULL : host_buffer;
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_flags = AI_PASSIVE;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = type;
    struct addrinfo* addresses = NULL;
    if (getaddrinfo(node, port_buffer, &hints, &addresses) != 0) {
        return -1;
    }
    native_socket result = MOSAIC_INVALID_SOCKET;
    for (struct addrinfo* current = addresses; current != NULL; current = current->ai_next) {
        native_socket candidate =
            socket(current->ai_family, current->ai_socktype, current->ai_protocol);
        if (candidate == MOSAIC_INVALID_SOCKET) {
            continue;
        }
        int enabled = 1;
        setsockopt(
            candidate,
            SOL_SOCKET,
            SO_REUSEADDR,
            (const char*)&enabled,
            (native_length)sizeof(enabled)
        );
        if (bind(candidate, current->ai_addr, (native_length)current->ai_addrlen) == 0 &&
            (type != SOCK_STREAM || listen(candidate, 16) == 0)) {
            result = candidate;
            break;
        }
        mosaic_net_close_native(candidate);
    }
    freeaddrinfo(addresses);
    return result == MOSAIC_INVALID_SOCKET ? -1 : handle_of(result);
}

mosaic_net_handle mosaic_net_tcp_connect(const char* host, size_t host_length, int port) {
    return connect_socket(SOCK_STREAM, host, host_length, port);
}

mosaic_net_handle mosaic_net_tcp_listen(const char* host, size_t host_length, int port) {
    return bind_socket(SOCK_STREAM, host, host_length, port);
}

mosaic_net_handle mosaic_net_tcp_accept(mosaic_net_handle listener) {
    native_socket accepted = accept(socket_of(listener), NULL, NULL);
    return accepted == MOSAIC_INVALID_SOCKET ? -1 : handle_of(accepted);
}

long long mosaic_net_send(mosaic_net_handle socket, const unsigned char* data, size_t length) {
    if (length == 0) {
        return 0;
    }
    int sent = send(socket_of(socket), (const char*)data, send_limits(length), 0);
    return (long long)sent;
}

long long mosaic_net_recv(mosaic_net_handle socket, unsigned char* data, size_t length) {
    if (length == 0) {
        return 0;
    }
    int received = recv(socket_of(socket), (char*)data, send_limits(length), 0);
    return (long long)received;
}

void mosaic_net_close(mosaic_net_handle socket) {
    if (socket >= 0) {
        mosaic_net_close_native(socket_of(socket));
    }
}

int mosaic_net_shutdown_write(mosaic_net_handle socket) {
    return mosaic_net_shutdown_native(socket_of(socket));
}

int mosaic_net_local_port(mosaic_net_handle socket) {
    struct sockaddr_storage address;
    memset(&address, 0, sizeof(address));
    native_length length = (native_length)sizeof(address);
    if (getsockname(socket_of(socket), (struct sockaddr*)&address, &length) != 0) {
        return -1;
    }
    return port_from_address(&address);
}

mosaic_net_handle mosaic_net_udp_bind(const char* host, size_t host_length, int port) {
    return bind_socket(SOCK_DGRAM, host, host_length, port);
}

mosaic_net_handle mosaic_net_udp_connect(const char* host, size_t host_length, int port) {
    return connect_socket(SOCK_DGRAM, host, host_length, port);
}

long long mosaic_net_udp_send_to(
    mosaic_net_handle socket,
    const unsigned char* data,
    size_t length,
    const char* host,
    size_t host_length,
    int port
) {
    if (mosaic_net_ready() != 0) {
        return -1;
    }
    char host_buffer[256];
    char port_buffer[8];
    const int host_result = copy_text(host, host_length, host_buffer, sizeof(host_buffer));
    if (host_result < 0 || format_port(port, port_buffer) != 0) {
        return -1;
    }
    const char* node = host_result == 0 ? NULL : host_buffer;
    struct addrinfo* addresses = NULL;
    if (getaddrinfo(node, port_buffer, NULL, &addresses) != 0) {
        return -1;
    }
    long long result = -1;
    for (struct addrinfo* current = addresses; current != NULL; current = current->ai_next) {
        if (current->ai_socktype != SOCK_DGRAM) {
            continue;
        }
        int sent = (int)sendto(
            socket_of(socket),
            (const char*)data,
            send_limits(length),
            0,
            current->ai_addr,
            (native_length)current->ai_addrlen
        );
        if (sent >= 0) {
            result = (long long)sent;
            break;
        }
    }
    freeaddrinfo(addresses);
    return result;
}

long long mosaic_net_udp_recv_from(
    mosaic_net_handle socket,
    unsigned char* data,
    size_t length,
    char* host,
    size_t host_capacity,
    int* port
) {
    struct sockaddr_storage peer;
    memset(&peer, 0, sizeof(peer));
    native_length peer_length = (native_length)sizeof(peer);
    int received = (int)recvfrom(
        socket_of(socket),
        (char*)data,
        send_limits(length),
        0,
        (struct sockaddr*)&peer,
        &peer_length
    );
    if (received < 0) {
        return -1;
    }
    if (host != NULL && host_capacity > 0 && port != NULL) {
        char peer_host[128];
        char peer_service[16];
        if (getnameinfo(
                (const struct sockaddr*)&peer,
                peer_length,
                peer_host,
                (native_length)sizeof(peer_host),
                peer_service,
                (native_length)sizeof(peer_service),
                NI_NUMERICHOST | NI_NUMERICSERV
            ) == 0) {
            size_t host_length = strlen(peer_host);
            if (host_length >= host_capacity) {
                host_length = host_capacity - 1;
            }
            memcpy(host, peer_host, host_length);
            host[host_length] = '\0';
            *port = atoi(peer_service);
        } else {
            host[0] = '\0';
            *port = -1;
        }
    }
    return (long long)received;
}
