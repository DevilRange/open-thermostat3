// The sockets of the PC under lwIP's names. Only the port differs: a test may not use port 80.
#pragma once
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

int lwip_connect(int socket, const sockaddr* address, socklen_t length);  // sim/network.cpp
int lwip_shutdown(int socket, int how);                                   // requests/web_double.cpp

inline int lwip_socket(int domain, int type, int protocol) {
    return ::socket(domain, type, protocol);
}
inline int lwip_close(int socket) {
    return ::close(socket);
}
inline int lwip_setsockopt(int socket, int level, int option, const void* value, socklen_t length) {
    return ::setsockopt(socket, level, option, value, length);
}
inline ssize_t lwip_recv(int socket, void* target, std::size_t length, int flags) {
    return ::recv(socket, target, length, flags);
}
inline ssize_t lwip_send(int socket, const void* data, std::size_t length, int flags) {
    return ::send(socket, data, length, flags | MSG_NOSIGNAL);
}
