#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>

#include <string>

class WinsockSession
{
private:
    WSADATA data_{};
    bool initialized_ = false;

public:
    WinsockSession();

    ~WinsockSession();

    WinsockSession(const WinsockSession&) = delete;
    WinsockSession& operator=(const WinsockSession&) = delete;

    bool is_initialized() const;
};

bool set_non_blocking(SOCKET socket);

bool set_socket_timeouts(SOCKET socket, unsigned int timeout_ms);

std::string last_socket_error();

void close_socket(SOCKET socket) noexcept;
