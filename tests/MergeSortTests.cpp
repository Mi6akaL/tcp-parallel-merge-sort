#include "MergeSort.h"

#include <algorithm>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>


namespace
{
	void check(
		const std::string& test_name,
		const std::vector<int>& input,
		const std::vector<int>& expected,
		ThreadPool& pool
	)
    {
        std::vector<int> sequential_result = input;
        merge_sort(sequential_result);

        if (sequential_result != expected)
        {
            throw std::runtime_error(
                test_name + ": merge_sort returned an incorrect result"
            );
        }

        for (const std::size_t chunk_count : {1, 2, 4, 10})
        {
            std::vector<int> parallel_result = input;
            parallel_merge_sort(parallel_result, pool, chunk_count);

            if (parallel_result != expected)
            {
                throw std::runtime_error(
                    test_name +
                    ": parallel_merge_sort returned an incorrect result"
                );
            }
        }

        std::cout << "[OK] " << test_name << '\n';
    }
}

int main()
{
    ThreadPool pool(4);

    try
    {
        check("empty input", {}, {}, pool);
        check("single element", { 42 }, { 42 }, pool);
        check("already sorted", { 1, 2, 3, 4 }, { 1, 2, 3, 4 }, pool);
        check("reverse order", { 9, 7, 5, 3, 1 }, { 1, 3, 5, 7, 9 }, pool);
        check("duplicate values", { 4, 2, 4, 1, 2 }, { 1, 2, 2, 4, 4 }, pool);
        check("negative values", { -5, 3, -1, 0 }, { -5, -1, 0, 3 }, pool);
        check(
            "integer boundary values",
            {
                std::numeric_limits<int>::max(),
                0,
                std::numeric_limits<int>::min(),
                -1,
                std::numeric_limits<int>::max(),
                std::numeric_limits<int>::min()
            },
            {
                std::numeric_limits<int>::min(),
                std::numeric_limits<int>::min(),
                -1,
                0,
                std::numeric_limits<int>::max(),
                std::numeric_limits<int>::max()
            },
            pool
        );
        check(
            "uneven chunks",
            { 12, 4, 9, 1, 8, 2, 11 },
            { 1, 2, 4, 8, 9, 11, 12 },
            pool
        );

        std::mt19937 random_engine(0x5EED);
        std::uniform_int_distribution<int> value_distribution(
            std::numeric_limits<int>::min(),
            std::numeric_limits<int>::max()
        );
        std::vector<int> random_values(100000);

        for (int& value : random_values)
        {
            value = value_distribution(random_engine);
        }

        std::vector<int> expected_random_values = random_values;
        std::sort(
            expected_random_values.begin(),
            expected_random_values.end()
        );

        check(
            "large deterministic random input",
            random_values,
            expected_random_values,
            pool
        );
    }
    catch (const std::exception& error)
    {
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }

    std::cout << "All merge sort checks passed.\n";
    return 0;
}
