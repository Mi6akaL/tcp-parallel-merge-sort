#include <winsock2.h>

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "../common/Protocol.h"
#include "../common/SocketUtils.h"

constexpr unsigned short SERVER_PORT = 54000;

constexpr std::size_t MAX_QUEUED_OUTPUT =
4 * 1024 * 1024;

struct ClientConnection
{
    std::vector<char> incoming;
    std::vector<char> outgoing;
    std::size_t sent = 0;
};

int main()
{
    WinsockSession winsock;

    if (!winsock.is_initialized())
    {
        std::cerr << "Winsock initialization failed.\n";
        return 1;
    }

    SOCKET listener = socket(
        AF_INET,
        SOCK_STREAM,
        IPPROTO_TCP
    );

    if (listener == INVALID_SOCKET)
    {
        std::cerr << "Socket creation failed: "
            << last_socket_error() << '\n';

        return 1;
    }

    sockaddr_in server_address{};

    server_address.sin_family = AF_INET;
    server_address.sin_port = htons(SERVER_PORT);
    server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(
        listener,
        reinterpret_cast<sockaddr*>(&server_address),
        sizeof(server_address)
    ) == SOCKET_ERROR)
    {
        std::cerr << "Bind failed: "
            << last_socket_error() << '\n';

        close_socket(listener);
        return 1;
    }

    if (listen(listener, SOMAXCONN) == SOCKET_ERROR)
    {
        std::cerr << "Listen failed: "
            << last_socket_error() << '\n';

        close_socket(listener);
        return 1;
    }

    if (!set_non_blocking(listener))
    {
        std::cerr << "Failed to make listener non-blocking.\n";

        close_socket(listener);
        return 1;
    }

    std::map<SOCKET, ClientConnection> clients;

    std::cout << "Server is listening on port "
        << SERVER_PORT << '\n';

    std::cout << "Waiting for connections...\n";

    while (true)
    {
        fd_set read_set;
        fd_set write_set;

        FD_ZERO(&read_set);
        FD_ZERO(&write_set);

        FD_SET(listener, &read_set);

        for (const auto& [client_socket, connection] : clients)
        {
            FD_SET(client_socket, &read_set);

            if (connection.sent < connection.outgoing.size())
            {
                FD_SET(client_socket, &write_set);
            }
        }

        timeval timeout{};
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        const int ready = select(
            0,
            &read_set,
            &write_set,
            nullptr,
            &timeout
        );

        if (ready == SOCKET_ERROR)
        {
            const int error = WSAGetLastError();

            if (error == WSAEINTR)
            {
                continue;
            }

            std::cerr << "Select failed. Winsock error "
                << error << '\n';

            break;
        }

        if (FD_ISSET(listener, &read_set))
        {
            while (true)
            {
                SOCKET client_socket = accept(
                    listener,
                    nullptr,
                    nullptr
                );

                if (client_socket == INVALID_SOCKET)
                {
                    const int error = WSAGetLastError();

                    if (error != WSAEWOULDBLOCK)
                    {
                        std::cerr << "Accept failed. Winsock error "
                            << error << '\n';
                    }

                    break;
                }

                if (clients.size() >= FD_SETSIZE - 1)
                {
                    std::cout << "Maximum client capacity reached.\n";
                    close_socket(client_socket);
                    continue;
                }

                if (!set_non_blocking(client_socket))
                {
                    std::cerr << "Could not configure client socket.\n";
                    close_socket(client_socket);
                    continue;
                }

                clients.emplace(
                    client_socket,
                    ClientConnection{}
                );

                std::cout << "New client connected. Active clients: "
                    << clients.size() << '\n';
            }
        }


        for (auto it = clients.begin(); it != clients.end();)
        {
            const SOCKET client_socket = it->first;
            ClientConnection& connection = it->second;

            bool should_close = false;

            if (FD_ISSET(client_socket, &read_set))
            {
                char buffer[4096];

                while (true)
                {
                    const int received = recv(
                        client_socket,
                        buffer,
                        sizeof(buffer),
                        0
                    );

                    if (received > 0)
                    {
                        connection.incoming.insert(
                            connection.incoming.end(),
                            buffer,
                            buffer + received
                        );

                        while (true)
                        {
                            std::string message;

                            const auto status =
                                protocol::try_extract_frame(
                                    connection.incoming,
                                    message
                                );

                            if (status == protocol::ParseStatus::Incomplete)
                            {
                                break;
                            }

                            if (status == protocol::ParseStatus::Invalid)
                            {
                                std::cerr << "Invalid message received.\n";
                                should_close = true;
                                break;
                            }


                            if (connection.sent > 0)
                            {
                                connection.outgoing.erase(
                                    connection.outgoing.begin(),
                                    connection.outgoing.begin() +
                                    static_cast<std::ptrdiff_t>(
                                        connection.sent
                                        )
                                );

                                connection.sent = 0;
                            }


                            std::vector<char> response =
                                protocol::make_frame(message);

                            if (connection.outgoing.size() +
                                response.size() > MAX_QUEUED_OUTPUT)
                            {
                                std::cerr << "Client output queue is too large.\n";
                                should_close = true;
                                break;
                            }

                            connection.outgoing.insert(
                                connection.outgoing.end(),
                                response.begin(),
                                response.end()
                            );

                            std::cout << "Received message: "
                                << message << '\n';
                        }

                        if (should_close)
                        {
                            break;
                        }

                        continue;
                    }

                    if (received == 0)
                    {
                        should_close = true;
                        break;
                    }

                    const int error = WSAGetLastError();

                    if (error == WSAEWOULDBLOCK)
                    {
                        break;
                    }

                    if (error == WSAEINTR)
                    {
                        continue;
                    }

                    std::cerr << "Receive failed. Winsock error "
                        << error << '\n';

                    should_close = true;
                    break;
                }
            }


            if (!should_close &&
                FD_ISSET(client_socket, &write_set))
            {
                while (connection.sent < connection.outgoing.size())
                {
                    const std::size_t remaining =
                        connection.outgoing.size() - connection.sent;

                    const int amount = static_cast<int>(
                        std::min<std::size_t>(remaining, 64 * 1024)
                        );

                    const int sent = send(
                        client_socket,
                        connection.outgoing.data() + connection.sent,
                        amount,
                        0
                    );

                    if (sent > 0)
                    {
                        connection.sent +=
                            static_cast<std::size_t>(sent);

                        continue;
                    }

                    if (sent == 0)
                    {
                        should_close = true;
                        break;
                    }

                    const int error = WSAGetLastError();

                    if (error == WSAEWOULDBLOCK)
                    {
                        break;
                    }

                    if (error == WSAEINTR)
                    {
                        continue;
                    }

                    std::cerr << "Send failed. Winsock error "
                        << error << '\n';

                    should_close = true;
                    break;
                }

                if (connection.sent == connection.outgoing.size())
                {
                    connection.outgoing.clear();
                    connection.sent = 0;
                }
            }


            if (should_close)
            {
                std::cout << "Client disconnected.\n";

                close_socket(client_socket);
                it = clients.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    for (const auto& [client_socket, connection] : clients)
    {
        (void)connection;
        close_socket(client_socket);
    }

    close_socket(listener);

    std::cout << "Server stopped.\n";

    return 0;
}