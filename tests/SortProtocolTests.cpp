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
    }
    catch (const std::exception& error)
    {
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }

    std::cout << "All sort protocol checks passed.\n";
    return 0;
}