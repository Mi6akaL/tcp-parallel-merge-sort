cmake_minimum_required(VERSION 3.20)

project(NetworkProgrammingProject LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /permissive-)
endif()

add_executable(client
    client/client.cpp
    common/Protocol.cpp
    common/SocketUtils.cpp
 "algorithms/ThreadPool.h" "algorithms/MergeSort.h" "algorithms/MergeSort.cpp")

add_executable(server
    server/server.cpp
    common/Protocol.cpp
    common/SocketUtils.cpp
 "algorithms/ThreadPool.h" "algorithms/MergeSort.h" "algorithms/MergeSort.cpp")

foreach(target client server)
    target_include_directories(${target} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/common
    )

    if(WIN32)
        target_compile_definitions(${target} PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
        )

        target_link_libraries(${target} PRIVATE ws2_32)
    endif()
endforeach()