#pragma once

#include "ThreadPool.h"

#include <cstddef>
#include <vector>

void merge_sort(std::vector<int>& values);

void parallel_merge_sort(
	std::vector<int>& values,
	ThreadPool& pool,
	std::size_t chunk_count = 0
);