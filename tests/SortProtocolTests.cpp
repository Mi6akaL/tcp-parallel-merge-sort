#include "Protocol.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    void expect_valid(
        const std::string& name,
        const std::string& request,
        const std::vector<int>& expected
    )
    {
        std::vector<int> values;
        std::string error;

        if (!protocol::parse_sort_request(request, values, error))
        {
            throw std::runtime_error(name + ": " + error);
        }

        if (values != expected)
        {
            throw std::runtime_error(name + ": parsed values differ");
        }

        std::cout << "[OK] " << name << '\n';
    }

    void expect_invalid(
        const std::string& name,
        const std::string& request
    )
    {
        std::vector<int> values;
        std::string error;

        if (protocol::parse_sort_request(request, values, error))
        {
            throw std::runtime_error(name + ": request was accepted");
        }

        std::cout << "[OK] " << name << '\n';
    }

    void test_frame_parsing()
    {
        const std::string expected_payload = "SORT 3 8 2 5";
        const std::vector<char> frame =
            protocol::make_frame(expected_payload);

        std::vector<char> fragmented(frame.begin(), frame.begin() + 2);
        std::string payload;

        if (protocol::try_extract_frame(fragmented, payload) !=
            protocol::ParseStatus::Incomplete)
        {
            throw std::runtime_error("partial header was not incomplete");
        }

        fragmented.insert(
            fragmented.end(),
            frame.begin() + 2,
            frame.begin() + 5
        );

        if (protocol::try_extract_frame(fragmented, payload) !=
            protocol::ParseStatus::Incomplete)
        {
            throw std::runtime_error("partial payload was not incomplete");
        }

        fragmented.insert(
            fragmented.end(),
            frame.begin() + 5,
            frame.end()
        );

        if (protocol::try_extract_frame(fragmented, payload) !=
                protocol::ParseStatus::Complete ||
            payload != expected_payload ||
            !fragmented.empty())
        {
            throw std::runtime_error("fragmented frame was not reconstructed");
        }

        std::cout << "[OK] fragmented frame\n";

        const std::vector<char> first_frame = protocol::make_frame("first");
        const std::vector<char> second_frame = protocol::make_frame("second");
        std::vector<char> consecutive_frames = first_frame;
        consecutive_frames.insert(
            consecutive_frames.end(),
            second_frame.begin(),
            second_frame.end()
        );

        if (protocol::try_extract_frame(consecutive_frames, payload) !=
                protocol::ParseStatus::Complete ||
            payload != "first" ||
            protocol::try_extract_frame(consecutive_frames, payload) !=
                protocol::ParseStatus::Complete ||
            payload != "second" ||
            !consecutive_frames.empty())
        {
            throw std::runtime_error("consecutive frames were not separated");
        }

        std::cout << "[OK] consecutive frames\n";

        std::vector<char> oversized_header{ 0x00, 0x10, 0x00, 0x01 };
        if (protocol::try_extract_frame(oversized_header, payload) !=
            protocol::ParseStatus::Invalid)
        {
            throw std::runtime_error("oversized frame was not rejected");
        }

        std::cout << "[OK] oversized frame\n";
    }
}

int main()
{
    try
    {
        expect_valid("empty list", "SORT 0", {});
        expect_valid("valid numbers", "SORT 5 4 -1 4 0 2",
            { 4, -1, 4, 0, 2 });

        expect_invalid("wrong command", "HELLO 2 1 2");
        expect_invalid("negative count", "SORT -1");
        expect_invalid("count above limit", "SORT 50001");
        expect_invalid("missing number", "SORT 3 1 2");
        expect_invalid("extra number", "SORT 1 7 8");
        expect_invalid("invalid number", "SORT 2 1 x");
        expect_invalid("integer overflow", "SORT 1 999999999999999");

        if (protocol::make_sort_response({ -1, 0, 4 }) != "OK -1 0 4")
        {
            throw std::runtime_error("response formatting failed");
        }

        std::cout << "[OK] response formatting\n";
        test_frame_parsing();
    }
    catch (const std::exception& error)
    {
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }

    std::cout << "All sort protocol checks passed.\n";
    return 0;
}
