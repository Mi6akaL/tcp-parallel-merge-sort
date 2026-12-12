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