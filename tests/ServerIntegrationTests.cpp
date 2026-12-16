#include <winsock2.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "Protocol.h"
#include "SocketUtils.h"

namespace
{
    constexpr std::size_t CONCURRENT_CLIENT_COUNT = 8;
    constexpr std::size_t VALUES_PER_CLIENT = 2000;
    constexpr unsigned int SOCKET_TIMEOUT_MS = 5000;

    void require(bool condition, const std::string& message)
    {
        if (!condition)
        {
            throw std::runtime_error(message);
        }
    }

    unsigned short reserve_ephemeral_port()
    {
        SOCKET reservation = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        require(reservation != INVALID_SOCKET, "Could not create port probe socket.");

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;

        if (bind(
            reservation,
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address)
        ) == SOCKET_ERROR)
        {
            close_socket(reservation);
            throw std::runtime_error("Could not reserve a temporary port.");
        }

        int address_size = sizeof(address);
        if (getsockname(
            reservation,
            reinterpret_cast<sockaddr*>(&address),
            &address_size
        ) == SOCKET_ERROR)
        {
            close_socket(reservation);
            throw std::runtime_error("Could not read the temporary port.");
        }

        const unsigned short port = ntohs(address.sin_port);
        close_socket(reservation);
        return port;
    }

    PROCESS_INFORMATION launch_server(
        const std::filesystem::path& executable,
        unsigned short port
    )
    {
        std::wstring command_line = L"\"" + executable.wstring() +
            L"\" --port " + std::to_wstring(port);

        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};

        const BOOL started = CreateProcessW(
            executable.c_str(),
            command_line.data(),
            nullptr,
            nullptr,
            FALSE,
            CREATE_NEW_PROCESS_GROUP,
            nullptr,
            executable.parent_path().c_str(),
            &startup,
            &process
        );

        require(
            started != FALSE,
            "Could not start the server process. Windows error " +
                std::to_string(GetLastError())
        );

        return process;
    }

    void stop_server(PROCESS_INFORMATION& process, bool graceful)
    {
        if (process.hProcess == nullptr)
        {
            return;
        }

        if (WaitForSingleObject(process.hProcess, 0) == WAIT_TIMEOUT)
        {
            if (graceful)
            {
                require(
                    GenerateConsoleCtrlEvent(
                        CTRL_BREAK_EVENT,
                        process.dwProcessId
                    ) != FALSE,
                    "Could not send Ctrl+Break to the server. Windows error " +
                        std::to_string(GetLastError())
                );

                require(
                    WaitForSingleObject(process.hProcess, 5000) == WAIT_OBJECT_0,
                    "Server did not stop after Ctrl+Break."
                );

                DWORD exit_code = 1;
                require(
                    GetExitCodeProcess(process.hProcess, &exit_code) != FALSE,
                    "Could not read the server exit code."
                );
                require(exit_code == 0, "Server did not exit cleanly.");
            }
            else
            {
                TerminateProcess(process.hProcess, 1);
                WaitForSingleObject(process.hProcess, 5000);
            }
        }

        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        process = {};
    }

    void wait_for_server(unsigned short port, PROCESS_INFORMATION& process)
    {
        const auto deadline = std::chrono::steady_clock::now() +
            std::chrono::seconds(10);
        int last_socket_error_code = 0;

        while (std::chrono::steady_clock::now() < deadline)
        {
            if (WaitForSingleObject(process.hProcess, 0) == WAIT_OBJECT_0)
            {
                DWORD exit_code = 1;
                GetExitCodeProcess(process.hProcess, &exit_code);
                throw std::runtime_error(
                    "Server exited before listening. Exit code " +
                    std::to_string(exit_code)
                );
            }

            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_port = htons(port);
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

            SOCKET socket_probe = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (socket_probe != INVALID_SOCKET)
            {
                if (!set_non_blocking(socket_probe))
                {
                    close_socket(socket_probe);
                    throw std::runtime_error(
                        "Could not make the readiness probe non-blocking."
                    );
                }

                int connected = connect(
                    socket_probe,
                    reinterpret_cast<sockaddr*>(&address),
                    sizeof(address)
                );
                int error = connected == SOCKET_ERROR
                    ? WSAGetLastError()
                    : 0;

                if (connected == SOCKET_ERROR &&
                    (error == WSAEWOULDBLOCK || error == WSAEINPROGRESS))
                {
                    fd_set write_set;
                    FD_ZERO(&write_set);
                    FD_SET(socket_probe, &write_set);

                    timeval timeout{};
                    timeout.tv_sec = 0;
                    timeout.tv_usec = 100000;

                    const int ready = select(
                        0,
                        nullptr,
                        &write_set,
                        nullptr,
                        &timeout
                    );

                    if (ready > 0)
                    {
                        int socket_error = 0;
                        int socket_error_size = sizeof(socket_error);
                        if (getsockopt(
                            socket_probe,
                            SOL_SOCKET,
                            SO_ERROR,
                            reinterpret_cast<char*>(&socket_error),
                            &socket_error_size
                        ) == SOCKET_ERROR)
                        {
                            socket_error = WSAGetLastError();
                        }

                        error = socket_error;
                        connected = socket_error == 0 ? 0 : SOCKET_ERROR;
                    }
                    else if (ready == 0)
                    {
                        error = WSAEWOULDBLOCK;
                    }
                    else
                    {
                        error = WSAGetLastError();
                    }
                }

                close_socket(socket_probe);

                if (connected != SOCKET_ERROR)
                {
                    std::cout << "[OK] test server started on port "
                        << port << '\n';
                    return;
                }

                last_socket_error_code = error;
                if (error != WSAECONNREFUSED &&
                    error != WSAETIMEDOUT &&
                    error != WSAEWOULDBLOCK)
                {
                    throw std::runtime_error(
                        "Server readiness probe failed with Winsock error " +
                        std::to_string(error)
                    );
                }
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        throw std::runtime_error(
            "Server did not listen on requested port " +
            std::to_string(port) + "; last Winsock error " +
            std::to_string(last_socket_error_code)
        );
    }

    SOCKET connect_client(unsigned short port)
    {
        SOCKET client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        require(client != INVALID_SOCKET, "Could not create client socket.");
        require(
            set_socket_timeouts(client, SOCKET_TIMEOUT_MS),
            "Could not set client socket timeouts."
        );

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

        if (connect(
            client,
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address)
        ) == SOCKET_ERROR)
        {
            const std::string error = last_socket_error();
            close_socket(client);
            throw std::runtime_error("Client connection failed: " + error);
        }

        return client;
    }

    void send_all(SOCKET socket, const char* data, std::size_t size)
    {
        std::size_t sent = 0;
        while (sent < size)
        {
            const int result = ::send(
                socket,
                data + sent,
                static_cast<int>(size - sent),
                0
            );

            if (result > 0)
            {
                sent += static_cast<std::size_t>(result);
                continue;
            }

            if (result == SOCKET_ERROR && WSAGetLastError() == WSAEINTR)
            {
                continue;
            }

            throw std::runtime_error("Could not send the full test frame.");
        }
    }

    void receive_all(SOCKET socket, char* data, std::size_t size)
    {
        std::size_t received_total = 0;
        while (received_total < size)
        {
            const int received = ::recv(
                socket,
                data + received_total,
                static_cast<int>(size - received_total),
                0
            );

            if (received > 0)
            {
                received_total += static_cast<std::size_t>(received);
                continue;
            }

            if (received == SOCKET_ERROR && WSAGetLastError() == WSAEINTR)
            {
                continue;
            }

            throw std::runtime_error("Could not receive a complete test frame.");
        }
    }

    std::string receive_frame(SOCKET socket)
    {
        unsigned char header[4]{};
        receive_all(socket, reinterpret_cast<char*>(header), sizeof(header));

        const std::uint32_t payload_size =
            (static_cast<std::uint32_t>(header[0]) << 24) |
            (static_cast<std::uint32_t>(header[1]) << 16) |
            (static_cast<std::uint32_t>(header[2]) << 8) |
            static_cast<std::uint32_t>(header[3]);

        require(
            payload_size <= protocol::MAX_PAYLOAD_SIZE,
            "Server returned an oversized frame."
        );

        std::string payload(payload_size, '\0');
        receive_all(socket, payload.data(), payload.size());
        return payload;
    }

    void send_payload(SOCKET socket, const std::string& payload)
    {
        const std::vector<char> frame = protocol::make_frame(payload);
        send_all(socket, frame.data(), frame.size());
    }

    void test_repeated_requests(unsigned short port)
    {
        const std::vector<std::vector<int>> inputs{
            { 8, 3, 5, 1, 9, 2 },
            {},
            { -7, 4, 4, 0, -2 }
        };

        std::vector<std::string> expected;
        std::vector<char> combined_frames;

        for (const auto& input : inputs)
        {
            std::vector<int> sorted = input;
            std::sort(sorted.begin(), sorted.end());
            expected.push_back(protocol::make_sort_response(sorted));

            const std::string request = "SORT " +
                std::to_string(input.size()) + [&input]()
                {
                    std::string suffix;
                    for (const int value : input)
                    {
                        suffix += ' ' + std::to_string(value);
                    }
                    return suffix;
                }();

            const std::vector<char> frame = protocol::make_frame(request);
            combined_frames.insert(
                combined_frames.end(),
                frame.begin(),
                frame.end()
            );
        }

        SOCKET client = connect_client(port);
        try
        {
            send_all(client, combined_frames.data(), combined_frames.size());

            for (std::size_t i = 0; i < expected.size(); ++i)
            {
                require(
                    receive_frame(client) == expected[i],
                    "Repeated request " + std::to_string(i + 1) +
                        " returned an incorrect response."
                );
            }
        }
        catch (...)
        {
            close_socket(client);
            throw;
        }

        close_socket(client);
        std::cout << "[OK] repeated requests on one connection\n";
    }

    void test_concurrent_clients(unsigned short port)
    {
        std::vector<std::string> errors(CONCURRENT_CLIENT_COUNT);
        std::vector<std::jthread> clients;
        clients.reserve(CONCURRENT_CLIENT_COUNT);

        for (std::size_t client_index = 0;
            client_index < CONCURRENT_CLIENT_COUNT;
            ++client_index)
        {
            clients.emplace_back([&, client_index]()
            {
                SOCKET client = INVALID_SOCKET;
                try
                {
                    std::mt19937 engine(
                        static_cast<std::mt19937::result_type>(client_index + 42)
                    );
                    std::uniform_int_distribution<int> distribution(-100000, 100000);
                    std::vector<int> values(VALUES_PER_CLIENT);

                    for (int& value : values)
                    {
                        value = distribution(engine);
                    }

                    std::vector<int> expected_values = values;
                    std::sort(expected_values.begin(), expected_values.end());

                    std::string request = "SORT " +
                        std::to_string(values.size());
                    for (const int value : values)
                    {
                        request += ' ' + std::to_string(value);
                    }

                    client = connect_client(port);
                    send_payload(client, request);

                    const std::string response = receive_frame(client);
                    require(
                        response == protocol::make_sort_response(expected_values),
                        "Concurrent client received an incorrect sort result."
                    );
                }
                catch (const std::exception& error)
                {
                    errors[client_index] = error.what();
                }

                close_socket(client);
            });
        }

        for (std::jthread& client : clients)
        {
            client.join();
        }

        for (std::size_t i = 0; i < errors.size(); ++i)
        {
            require(
                errors[i].empty(),
                "Concurrent client " + std::to_string(i + 1) +
                    " failed: " + errors[i]
            );
        }

        std::cout << "[OK] concurrent clients\n";
    }
}

int main(int argument_count, char* arguments[])
{
    if (argument_count != 2)
    {
        std::cerr << "Usage: server_integration_tests.exe <server.exe>\n";
        return 2;
    }

    WinsockSession winsock;
    if (!winsock.is_initialized())
    {
        std::cerr << "Winsock initialization failed.\n";
        return 1;
    }

    PROCESS_INFORMATION server{};
    bool graceful_shutdown = false;

    try
    {
        const unsigned short port = reserve_ephemeral_port();
        std::cout << "Starting test server on port " << port << '\n';
        server = launch_server(arguments[1], port);
        wait_for_server(port, server);

        test_repeated_requests(port);
        test_concurrent_clients(port);

        stop_server(server, true);
        graceful_shutdown = true;
        std::cout << "[OK] graceful Ctrl+Break shutdown\n";
    }
    catch (const std::exception& error)
    {
        if (server.hProcess != nullptr)
        {
            stop_server(server, false);
        }

        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }

    if (!graceful_shutdown)
    {
        return 1;
    }

    std::cout << "All server integration checks passed.\n";
    return 0;
}
