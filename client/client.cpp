#include <winsock2.h>

#include <algorithm>
#include <climits>
#include <iostream>
#include <string>
#include <vector>

#include "../common/Protocol.h"
#include "../common/SocketUtils.h"

constexpr unsigned short SERVER_PORT = 54000;

bool send_all(
    SOCKET socket,
    const char* data,
    std::size_t size
)
{
    std::size_t sent = 0;

    while (sent < size)
    {
        const int amount = static_cast<int>(
            std::min<std::size_t>(
                size - sent,
                INT_MAX
            )
            );

        const int result = send(
            socket,
            data + sent,
            amount,
            0
        );

        if (result > 0)
        {
            sent += static_cast<std::size_t>(result);
            continue;
        }

        if (result == SOCKET_ERROR)
        {
            const int error = WSAGetLastError();

            if (error == WSAEINTR)
            {
                continue;
            }

            std::cerr << "Send failed. Winsock error "
                << error << '\n';

            return false;
        }

        return false;
    }

    return true;
}

bool receive_frame(
    SOCKET socket,
    std::string& message
)
{
    std::vector<char> incoming;
    char buffer[4096];

    while (true)
    {
        const int received = recv(
            socket,
            buffer,
            sizeof(buffer),
            0
        );

        if (received > 0)
        {
            incoming.insert(
                incoming.end(),
                buffer,
                buffer + received
            );

            const auto status =
                protocol::try_extract_frame(incoming, message);

            if (status == protocol::ParseStatus::Complete)
            {
                return true;
            }

            if (status == protocol::ParseStatus::Invalid)
            {
                std::cerr << "Invalid response received.\n";
                return false;
            }

            continue;
        }

        if (received == 0)
        {
            std::cerr << "Server closed the connection.\n";
            return false;
        }

        const int error = WSAGetLastError();

        if (error == WSAEINTR)
        {
            continue;
        }

        std::cerr << "Receive failed. Winsock error "
            << error << '\n';

        return false;
    }
}

int main()
{
    WinsockSession winsock;

    if (!winsock.is_initialized())
    {
        std::cerr << "Winsock initialization failed.\n";
        return 1;
    }

    SOCKET client_socket = socket(
        AF_INET,
        SOCK_STREAM,
        IPPROTO_TCP
    );

    if (client_socket == INVALID_SOCKET)
    {
        std::cerr << "Socket creation failed: "
            << last_socket_error() << '\n';

        return 1;
    }

    sockaddr_in server_address{};

    server_address.sin_family = AF_INET;
    server_address.sin_port = htons(SERVER_PORT);
    server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    std::cout << "Connecting to server...\n";

    if (connect(
        client_socket,
        reinterpret_cast<sockaddr*>(&server_address),
        sizeof(server_address)
    ) == SOCKET_ERROR)
    {
        std::cerr << "Connection failed: "
            << last_socket_error() << '\n';

        close_socket(client_socket);
        return 1;
    }

    std::cout << "Connected to server!\n";

    const std::string message = "Hello from TCP client!";

    const std::vector<char> frame =
        protocol::make_frame(message);

    if (!send_all(
        client_socket,
        frame.data(),
        frame.size()
    ))
    {
        close_socket(client_socket);
        return 1;
    }

    std::cout << "Sent: " << message << '\n';

    std::string response;

    if (receive_frame(client_socket, response))
    {
        std::cout << "Server response: "
            << response << '\n';
    }

    close_socket(client_socket);

    return 0;
}