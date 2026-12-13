#include "Protocol.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <sstream>
#include <utility>

namespace protocol
{
    bool parse_sort_request(
        std::string_view request,
        std::vector<int>& values,
        std::string& error
    )
    {
        std::istringstream input{ std::string(request) };

        std::string command;
        long long count = 0;

        if (!(input >> command >> count) ||
            command != "SORT" ||
            count < 0 ||
            count > static_cast<long long>(MAX_SORT_VALUES))
        {
            error = "expected SORT, a valid count, and values";
            return false;
        }

        std::vector<int> parsed(static_cast<std::size_t>(count));

        for (int& value : parsed)
        {
            if (!(input >> value))
            {
                error = "missing or invalid number";
                return false;
            }
        }

        std::string extra;
        if (input >> extra)
        {
            error = "too many values";
            return false;
        }

        values = std::move(parsed);
        error.clear();
        return true;
    }

    std::string make_sort_response(const std::vector<int>& values)
    {
        std::ostringstream response;
        response << "OK";

        for (const int value : values)
        {
            response << ' ' << value;
        }

        return response.str();
    }



    std::vector<char> make_frame(std::string_view payload)
    {
        if (payload.size() > MAX_PAYLOAD_SIZE)
        {
            throw std::length_error("Payload is too large.");
        }

        const std::uint32_t length =
            static_cast<std::uint32_t>(payload.size());

        std::vector<char> frame(4 + payload.size());

        frame[0] = static_cast<char>((length >> 24) & 0xFF);
        frame[1] = static_cast<char>((length >> 16) & 0xFF);
        frame[2] = static_cast<char>((length >> 8) & 0xFF);
        frame[3] = static_cast<char>(length & 0xFF);

        std::copy(
            payload.begin(),
            payload.end(),
            frame.begin() + 4
        );

        return frame;
    }

    ParseStatus try_extract_frame(
        std::vector<char>& buffer,
        std::string& payload
    )
    {
        if (buffer.size() < 4)
        {
            return ParseStatus::Incomplete;
        }

        const auto* bytes =
            reinterpret_cast<const unsigned char*>(buffer.data());

        const std::uint32_t length =
            (static_cast<std::uint32_t>(bytes[0]) << 24) |
            (static_cast<std::uint32_t>(bytes[1]) << 16) |
            (static_cast<std::uint32_t>(bytes[2]) << 8) |
            static_cast<std::uint32_t>(bytes[3]);

        if (length > MAX_PAYLOAD_SIZE)
        {
            return ParseStatus::Invalid;
        }

        const std::size_t frame_size =
            4 + static_cast<std::size_t>(length);

        if (buffer.size() < frame_size)
        {
            return ParseStatus::Incomplete;
        }

        payload.assign(buffer.data() + 4, length);

        buffer.erase(
            buffer.begin(),
            buffer.begin() + static_cast<std::ptrdiff_t>(frame_size)
        );

        return ParseStatus::Complete;
    }
}