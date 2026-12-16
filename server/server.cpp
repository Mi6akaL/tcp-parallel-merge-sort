#include <winsock2.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <future>
#include <iostream>
#include <map>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "MergeSort.h"
#include "Protocol.h"
#include "SocketUtils.h"

constexpr unsigned short SERVER_PORT = 55000;
constexpr std::size_t MAX_SERVER_WORKERS = 8;
constexpr std::size_t MAX_QUEUED_OUTPUT = 4 * 1024 * 1024;

std::atomic_bool shutdown_requested{ false };

BOOL WINAPI handle_console_control(DWORD control_type)
{
    if (control_type == CTRL_C_EVENT ||
        control_type == CTRL_BREAK_EVENT ||
        control_type == CTRL_CLOSE_EVENT)
    {
        shutdown_requested.store(true);
        return TRUE;
    }

    return FALSE;
}

bool parse_server_port(
    int argument_count,
    char* arguments[],
    unsigned short& port
)
{
    if (argument_count == 1)
    {
        return true;
    }

    if (argument_count != 3 || std::string_view(arguments[1]) != "--port")
    {
        return false;
    }

    const std::string_view port_text(arguments[2]);
    unsigned int parsed_port = 0;
    const auto [end, error] = std::from_chars(
        port_text.data(),
        port_text.data() + port_text.size(),
        parsed_port
    );

    if (error != std::errc{} ||
        end != port_text.data() + port_text.size() ||
        parsed_port == 0 ||
        parsed_port > 65535)
    {
        return false;
    }

    port = static_cast<unsigned short>(parsed_port);
    return true;
}

struct ClientConnection
{
    std::vector<char> incoming;
    std::vector<char> outgoing;
    std::size_t sent = 0;
    std::future<std::string> pending_response;
    bool processing = false;
};

bool queue_response(
    ClientConnection& connection,
    const std::string& response_text
)
{
    std::vector<char> response = protocol::make_frame(response_text);

    if (connection.sent > 0)
    {
        connection.outgoing.erase(
            connection.outgoing.begin(),
            connection.outgoing.begin() +
                static_cast<std::ptrdiff_t>(connection.sent)
        );
        connection.sent = 0;
    }

    if (connection.outgoing.size() > MAX_QUEUED_OUTPUT ||
        response.size() >
            MAX_QUEUED_OUTPUT - connection.outgoing.size())
    {
        return false;
    }

    connection.outgoing.insert(
        connection.outgoing.end(),
        response.begin(),
        response.end()
    );

    return true;
}


std::string process_sort_request(
    const std::string& request,
    ThreadPool& pool
)
{
    std::vector<int> values;
    std::string error;

    if (!protocol::parse_sort_request(request, values, error))
    {
        return "ERROR " + error;
    }

    parallel_merge_sort(values, pool);
    return protocol::make_sort_response(values);
}

bool start_sort_request(
    ClientConnection& connection,
    ThreadPool& request_pool,
    ThreadPool& sort_pool
)
{
    std::string request;
    const auto status = protocol::try_extract_frame(
        connection.incoming,
        request
    );

    if (status == protocol::ParseStatus::Incomplete)
    {
        return true;
    }

    if (status == protocol::ParseStatus::Invalid)
    {
        return false;
    }

    std::cout << "Received sort request ("
        << request.size() << " payload bytes).\n";

    connection.pending_response = request_pool.submit(
        [request = std::move(request), &sort_pool]()
        {
            return process_sort_request(request, sort_pool);
        }
    );
    connection.processing = true;
    return true;
}

int main(int argument_count, char* arguments[])
{
    unsigned short server_port = SERVER_PORT;
    if (!parse_server_port(argument_count, arguments, server_port))
    {
        std::cerr << "Usage: server.exe [--port <1-65535>]\n";
        return 1;
    }

    WinsockSession winsock;

    if (!winsock.is_initialized())
    {
        std::cerr << "Winsock initialization failed.\n";
        return 1;
    }

    int exit_code = 0;

    {
        const unsigned int hardware_threads =
            std::thread::hardware_concurrency();
        const std::size_t available_threads = std::min<std::size_t>(
            std::max(1u, hardware_threads),
            MAX_SERVER_WORKERS
        );
        const std::size_t request_worker_count =
            available_threads >= 4 ? 2 : 1;
        const std::size_t sort_worker_count =
            available_threads > request_worker_count
                ? available_threads - request_worker_count
                : 1;

        ThreadPool sort_pool(sort_worker_count);
        ThreadPool request_pool(request_worker_count);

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
        server_address.sin_port = htons(server_port);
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

        if (!SetConsoleCtrlHandler(handle_console_control, TRUE))
        {
            std::cerr << "Could not register the console shutdown handler.\n";
            close_socket(listener);
            return 1;
        }

        std::cout << "Server is listening on port "
            << server_port << '\n';

        std::cout << "Waiting for connections...\n";

        while (!shutdown_requested.load())
        {
            for (auto it = clients.begin(); it != clients.end();)
            {
                ClientConnection& connection = it->second;
                bool should_close = false;

                if (connection.processing &&
                    connection.pending_response.wait_for(
                        std::chrono::milliseconds(0)
                    ) == std::future_status::ready)
                {
                    std::string response_text;

                    try
                    {
                        response_text = connection.pending_response.get();
                    }
                    catch (const std::exception& error)
                    {
                        std::cerr << "Sort request failed: "
                            << error.what() << '\n';
                        response_text = "ERROR request processing failed";
                    }

                    connection.processing = false;

                    if (!queue_response(connection, response_text))
                    {
                        std::cerr << "Client output queue is too large.\n";
                        should_close = true;
                    }
                }

                if (!should_close && !connection.processing &&
                    !start_sort_request(
                        connection,
                        request_pool,
                        sort_pool
                    ))
                {
                    std::cerr << "Invalid message received.\n";
                    should_close = true;
                }

                if (should_close)
                {
                    close_socket(it->first);
                    it = clients.erase(it);
                }
                else
                {
                    ++it;
                }
            }

            fd_set read_set;
            fd_set write_set;

            FD_ZERO(&read_set);
            FD_ZERO(&write_set);

            FD_SET(listener, &read_set);

            for (const auto& [client_socket, connection] : clients)
            {
                if (!connection.processing)
                {
                    FD_SET(client_socket, &read_set);
                }

                if (connection.sent < connection.outgoing.size())
                {
                    FD_SET(client_socket, &write_set);
                }
            }

            timeval timeout{};
            timeout.tv_sec = 0;
            timeout.tv_usec = 100000;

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

                exit_code = 1;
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

                            if (!start_sort_request(
                                connection,
                                request_pool,
                                sort_pool
                            ))
                            {
                                std::cerr << "Invalid message received.\n";
                                should_close = true;
                            }

                            if (should_close)
                            {
                                break;
                            }

                            if (connection.processing)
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

        std::cout << "Shutdown requested. Closing listener and clients...\n";
        close_socket(listener);

        for (const auto& [client_socket, connection] : clients)
        {
            (void)connection;
            close_socket(client_socket);
        }
    }

    SetConsoleCtrlHandler(handle_console_control, FALSE);
    std::cout << "Server stopped cleanly.\n";

    return exit_code;
}
