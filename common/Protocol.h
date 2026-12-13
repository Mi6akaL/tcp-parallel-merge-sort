#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <cstddef>

namespace protocol
{
    constexpr std::uint32_t MAX_PAYLOAD_SIZE = 1024 * 1024;

    constexpr std::size_t MAX_SORT_VALUES = 50000;


    enum class ParseStatus
    {
        Incomplete,
        Complete,
        Invalid
    };

    std::vector<char> make_frame(std::string_view payload);

    ParseStatus try_extract_frame(
        std::vector<char>& buffer,
        std::string& payload
    );
}