#include "MergeSort.h"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <vector>


namespace
{
    constexpr std::size_t TRIAL_COUNT = 5;

    template <typename SortFunction>
    double average_milliseconds(
        const std::vector<int>& input,
        const std::vector<int>& expected,
        SortFunction sort_function
    )
    {
        std::vector<double> times;
        times.reserve(TRIAL_COUNT);

        for (std::size_t trial = 0; trial < TRIAL_COUNT; ++trial)
        {
            std::vector<int> values = input;

            const auto start = std::chrono::steady_clock::now();
            sort_function(values);
            const auto finish = std::chrono::steady_clock::now();

            if (values != expected)
            {
                throw std::runtime_error("Sort result is incorrect.");
            }

            const std::chrono::duration<double, std::milli> elapsed =
                finish - start;

            times.push_back(elapsed.count());
        }

        double total = 0.0;
        for (const double time : times)
        {
            total += time;
        }

        return total / static_cast<double>(times.size());
    }
}

int main()
{
    const std::vector<std::size_t> input_sizes{
        10000,
        50000,
        250000,
        1000000
    };

    const std::vector<std::size_t> worker_counts{ 1, 2, 4, 8 };

    std::mt19937 random_engine(42);
    std::uniform_int_distribution<int> number_distribution(
        -1000000,
        1000000
    );

    try
    {
        for (const std::size_t input_size : input_sizes)
        {
            std::vector<int> input(input_size);

            for (int& value : input)
            {
                value = number_distribution(random_engine);
            }

            std::vector<int> expected = input;
            std::sort(expected.begin(), expected.end());

            const double sequential_ms = average_milliseconds(
                input,
                expected,
                [](std::vector<int>& values)
                {
                    merge_sort(values);
                }
            );

            std::cout << "\nInput size: " << input_size << '\n';
            std::cout << "Sequential: "
                << std::fixed << std::setprecision(2)
                << sequential_ms << " ms\n";

            for (const std::size_t worker_count : worker_counts)
            {
                ThreadPool pool(worker_count);

                const double parallel_ms = average_milliseconds(
                    input,
                    expected,
                    [&pool](std::vector<int>& values)
                    {
                        parallel_merge_sort(values, pool);
                    }
                );

                const double speedup = sequential_ms / parallel_ms;

                std::cout << "Parallel with "
                    << worker_count << " worker(s): "
                    << parallel_ms << " ms, speedup: "
                    << std::setprecision(2) << speedup << "x\n";
            }
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << "Benchmark failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
