#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>


class ThreadPool
{
public:
	explicit ThreadPool(
		std::size_t thread_count = std::thread::hardware_concurrency()
	)
    {
        if (thread_count == 0)
        {
            thread_count = 1;
        }

        workers_.reserve(thread_count);

        try
        {
            for (std::size_t i = 0; i < thread_count; ++i)
            {
                workers_.emplace_back([this]
                    {
                        while (true)
                        {
                            std::function<void()> task;

                            {
                                std::unique_lock<std::mutex> lock(mutex_);

                                condition_.wait(lock, [this]
                                    {
                                        return stopping_ || !tasks_.empty();
                                    });

                                if (stopping_ && tasks_.empty())
                                {
                                    return;
                                }

                                task = std::move(tasks_.front());
                                tasks_.pop();
                            }

                            task();
                        }
                    });
            }
        }
        catch (...)
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stopping_ = true;
            }

            condition_.notify_all();

            for (std::thread& worker : workers_)
            {
                if (worker.joinable())
                {
                    worker.join();
                }
            }

            throw;
        }
    }

    ~ThreadPool() 
    {
        {
            std::lock_guard <std::mutex> lock(mutex_);
            stopping_ = true;
        }

        condition_.notify_all();

        for (std::thread& worker : workers_)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }
    }

	ThreadPool(const ThreadPool&) = delete;
	ThreadPool& operator=(const ThreadPool&) = delete;
	ThreadPool(ThreadPool&&) = delete;
	ThreadPool& operator=(ThreadPool&&) = delete;

    template <typename Function, typename... Args>
    auto submit(Function&& function, Args&&... args)
        -> std::future<std::invoke_result_t<Function, Args...>>
    {
        using Result = std::invoke_result_t<Function, Args...>;

        auto task = std::make_shared<std::packaged_task<Result()>>(
            std::bind(
                std::forward<Function>(function),
                std::forward<Args>(args)...
            )
        );

        std::future<Result> result = task->get_future();

        {
            std::lock_guard<std::mutex> lock(mutex_);

            if (stopping_)
            {
                throw std::runtime_error("ThreadPool is stopping");
            }

            tasks_.emplace([task]()
                {
                    (*task)();
                });
        }

        condition_.notify_one();
        return result;
    }

    [[nodiscard]] std::size_t worker_count() const noexcept
    {
        return workers_.size();
    }

private:
	std::vector<std::thread> workers_;
	std::queue<std::function<void()>> tasks_;
	std::mutex mutex_;
	std::condition_variable condition_;
	bool stopping_ = false;
};