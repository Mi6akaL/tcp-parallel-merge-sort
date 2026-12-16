#include "SocketUtils.h"

WinsockSession::WinsockSession()
{
    initialized_ = WSAStartup(MAKEWORD(2, 2), &data_) == 0;
}

WinsockSession::~WinsockSession()
{
    if (initialized_)
    {
        WSACleanup();
    }
}

bool WinsockSession::is_initialized() const
{
    return initialized_;
}

bool set_non_blocking(SOCKET socket)
{
    u_long mode = 1;

    return ioctlsocket(socket, FIONBIO, &mode) == 0;
}

bool set_socket_timeouts(SOCKET socket, unsigned int timeout_ms)
{
    const DWORD timeout = static_cast<DWORD>(timeout_ms);
    const char* timeout_value = reinterpret_cast<const char*>(&timeout);
    const int timeout_size = static_cast<int>(sizeof(timeout));

    return setsockopt(
        socket,
        SOL_SOCKET,
        SO_RCVTIMEO,
        timeout_value,
        timeout_size
    ) == 0 &&
        setsockopt(
            socket,
            SOL_SOCKET,
            SO_SNDTIMEO,
            timeout_value,
            timeout_size
        ) == 0;
}

std::string last_socket_error()
{
    return "Winsock error " + std::to_string(WSAGetLastError());
}

void close_socket(SOCKET socket) noexcept
{
    if (socket != INVALID_SOCKET)
    {
        closesocket(socket);
    }
}
