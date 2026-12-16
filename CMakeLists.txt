cmake_minimum_required(VERSION 3.20)

project(NetworkProgrammingProject LANGUAGES CXX)

include(CTest)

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
)

add_executable(server
    server/server.cpp
    common/Protocol.cpp
    common/SocketUtils.cpp
    algorithms/MergeSort.cpp
)

add_executable(merge_sort_tests
    tests/MergeSortTests.cpp
    algorithms/MergeSort.cpp
)

add_executable(merge_sort_benchmark
    benchmarks/MergeSortBenchmark.cpp
    algorithms/MergeSort.cpp
)

add_executable(sort_protocol_tests
    tests/SortProtocolTests.cpp
    common/Protocol.cpp
)

add_executable(server_integration_tests
    tests/ServerIntegrationTests.cpp
    common/Protocol.cpp
    common/SocketUtils.cpp
)

target_include_directories(sort_protocol_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/common
)

target_include_directories(server_integration_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/common
)

target_include_directories(merge_sort_benchmark PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/algorithms
)

target_include_directories(merge_sort_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/algorithms
)

target_include_directories(server PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/algorithms
)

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

if(WIN32)
    target_compile_definitions(server_integration_tests PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )

    target_link_libraries(server_integration_tests PRIVATE ws2_32)
endif()

if(BUILD_TESTING)
    add_test(NAME merge_sort_tests COMMAND merge_sort_tests)
    add_test(NAME sort_protocol_tests COMMAND sort_protocol_tests)
    add_test(
        NAME server_integration_tests
        COMMAND server_integration_tests $<TARGET_FILE:server>
    )
    set_tests_properties(server_integration_tests PROPERTIES TIMEOUT 40)
endif()
