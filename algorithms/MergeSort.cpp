#include "MergeSort.h"

#include <algorithm>
#include <future>
#include <utility>
#include <vector>

namespace
{
    void merge_range(
        std::vector<int>& values,
        std::vector<int>& scratch,
        std::size_t first,
        std::size_t middle,
        std::size_t last
    )
    {
        std::size_t left = first;
        std::size_t right = middle;
        std::size_t output = first;

        while (left < middle && right < last)
        {
            if (values[left] <= values[right])
            {
                scratch[output++] = values[left++];
            }
            else
            {
                scratch[output++] = values[right++];
            }
        }

        while (left < middle)
        {
            scratch[output++] = values[left++];
        }

        while (right < last)
        {
            scratch[output++] = values[right++];
        }

        std::copy(
            scratch.begin() + static_cast<std::ptrdiff_t>(first),
            scratch.begin() + static_cast<std::ptrdiff_t>(last),
            values.begin() + static_cast<std::ptrdiff_t>(first)
        );
    }

    void merge_sort_range(
        std::vector<int>& values,
        std::vector<int>& scratch,
        std::size_t first,
        std::size_t last
    )
    {
        if (last - first < 2)
        {
            return;
        }

        const std::size_t middle = first + (last - first) / 2;

        merge_sort_range(values, scratch, first, middle);
        merge_sort_range(values, scratch, middle, last);
        merge_range(values, scratch, first, middle, last);
    }

    std::vector<int> merge_sorted_runs(
        std::vector<int> left,
        std::vector<int> right
    )
    {
        std::vector<int> merged;
        merged.reserve(left.size() + right.size());

        std::size_t left_index = 0;
        std::size_t right_index = 0;

        while (left_index < left.size() && right_index < right.size())
        {
            if (left[left_index] <= right[right_index])
            {
                merged.push_back(std::move(left[left_index++]));
            }
            else
            {
                merged.push_back(std::move(right[right_index++]));
            }
        }

        while (left_index < left.size())
        {
            merged.push_back(std::move(left[left_index++]));
        }

        while (right_index < right.size())
        {
            merged.push_back(std::move(right[right_index++]));
        }

        return merged;
    }
}

void merge_sort(std::vector<int>& values)
{
    if (values.size() < 2)
    {
        return;
    }

    std::vector<int> scratch(values.size());
    merge_sort_range(values, scratch, 0, values.size());
}

void parallel_merge_sort(
    std::vector<int>& values,
    ThreadPool& pool,
    std::size_t chunk_count
)
{
    if (values.size() < 2)
    {
        return;
    }

    const std::size_t requested_chunks =
        chunk_count == 0 ? pool.worker_count() : chunk_count;

    const std::size_t actual_chunks =
        std::min(
            values.size(),
            std::max<std::size_t>(1, requested_chunks)
        );

    std::vector<std::future<std::vector<int>>> sort_futures;
    sort_futures.reserve(actual_chunks);

    const std::size_t base_chunk_size =
        values.size() / actual_chunks;

    const std::size_t larger_chunk_count =
        values.size() % actual_chunks;

    std::size_t offset = 0;

    for (std::size_t i = 0; i < actual_chunks; ++i)
    {
        const std::size_t length =
            base_chunk_size + (i < larger_chunk_count ? 1 : 0);

        std::vector<int> chunk(
            values.begin() + static_cast<std::ptrdiff_t>(offset),
            values.begin() + static_cast<std::ptrdiff_t>(offset + length)
        );

        offset += length;

        sort_futures.push_back(
            pool.submit([chunk = std::move(chunk)]() mutable
                {
                    merge_sort(chunk);
                    return chunk;
                })
        );
    }

    std::vector<std::vector<int>> runs;
    runs.reserve(actual_chunks);

    for (auto& future : sort_futures)
    {
        runs.push_back(future.get());
    }

    while (runs.size() > 1)
    {
        std::vector<std::future<std::vector<int>>> merge_futures;
        merge_futures.reserve(runs.size() / 2);

        for (std::size_t i = 0; i + 1 < runs.size(); i += 2)
        {
            merge_futures.push_back(
                pool.submit(
                    [left = std::move(runs[i]),
                    right = std::move(runs[i + 1])]() mutable
                    {
                        return merge_sorted_runs(
                            std::move(left),
                            std::move(right)
                        );
                    }
                )
            );
        }

        const bool has_unpaired_run = runs.size() % 2 != 0;
        std::vector<int> unpaired_run;

        if (has_unpaired_run)
        {
            unpaired_run = std::move(runs.back());
        }

        std::vector<std::vector<int>> merged_runs;
        merged_runs.reserve(
            merge_futures.size() + (has_unpaired_run ? 1 : 0)
        );

        for (auto& future : merge_futures)
        {
            merged_runs.push_back(future.get());
        }

        if (has_unpaired_run)
        {
            merged_runs.push_back(std::move(unpaired_run));
        }

        runs = std::move(merged_runs);
    }

    values = std::move(runs.front());
}