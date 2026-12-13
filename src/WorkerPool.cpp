#include "../include/LavaEngine/WorkerPool.hpp"

#include <cstdio>

namespace LavaEngine
{
    namespace
    {
        thread_local bool t_isWorkerThread = false;
    }

    WorkerPool::WorkerPool(
        std::size_t workerCount,
        ErrorHandler onError,
        std::size_t marketCapacity
    )
        : m_market(marketCapacity),
          m_onError(std::move(onError))
    {
        if (workerCount == 0)
            workerCount = 1;

        m_states.reserve(workerCount);
        m_workers.reserve(workerCount);

        for (std::size_t i = 0; i < workerCount; ++i)
            m_states.push_back(std::make_unique<WorkerState>());

        try
        {
            for (std::size_t i = 0; i < workerCount; ++i)
            {
                m_workers.emplace_back(
                    [this, i]
                    {
                        run(i);
                    }
                );
            }
        }
        catch (...)
        {
            m_market.close();

            for (std::thread& worker : m_workers)
            {
                if (worker.joinable())
                    worker.join();
            }

            throw;
        }
    }

    WorkerPool::~WorkerPool()
    {
        stop();
    }

    bool WorkerPool::post(JobMarket::WorkItem item)
    {
        return m_market.post(std::move(item));
    }

    bool WorkerPool::post(
        std::function<void()> task,
        std::string name,
        int priority
    )
    {
        return post(
            JobMarket::WorkItem{
                std::move(name),
                std::move(task),
                priority
            }
        );
    }

    void WorkerPool::stop()
    {
        std::call_once(
            m_stopOnce,
            [this]
            {
                m_stopped.store(true, std::memory_order_release);

                m_market.close();

                for (std::thread& worker : m_workers)
                {
                    if (worker.joinable())
                        worker.join();
                }
            }
        );
    }

    bool WorkerPool::stopped() const
    {
        return m_stopped.load(std::memory_order_acquire);
    }

    std::size_t WorkerPool::workerCount() const
    {
        return m_workers.size();
    }

    std::size_t WorkerPool::idleWorkerCount() const
    {
        return m_idle.load(std::memory_order_relaxed);
    }

    std::vector<WorkerPool::WorkerSnapshot> WorkerPool::workerSnapshots() const
    {
        std::vector<WorkerSnapshot> snapshots;
        snapshots.reserve(m_states.size());

        for (std::size_t id = 0; id < m_states.size(); ++id)
        {
            const WorkerState& state = *m_states[id];

            WorkerSnapshot snapshot{
                .id = id,
                .busy = state.busy.load(std::memory_order_relaxed),
                .jobName = {}
            };

            std::lock_guard<std::mutex> lock(state.nameMutex);
            snapshot.jobName = state.jobName;

            snapshots.push_back(std::move(snapshot));
        }

        return snapshots;
    }

    JobMarket& WorkerPool::market()
    {
        return m_market;
    }

    const JobMarket& WorkerPool::market() const
    {
        return m_market;
    }

    bool WorkerPool::currentThreadIsWorker()
    {
        return t_isWorkerThread;
    }

    void WorkerPool::run(std::size_t id)
    {
        t_isWorkerThread = true;

        JobMarket::WorkItem item;

        while (true)
        {
            m_idle.fetch_add(1, std::memory_order_relaxed);

            const bool hired = m_market.waitTake(item);

            m_idle.fetch_sub(1, std::memory_order_relaxed);

            if (!hired)
            {
                t_isWorkerThread = false;
                return;
            }

            WorkerState& state = *m_states[id];
            const bool named = !item.name.empty();

            state.busy.store(true, std::memory_order_relaxed);

            if (named)
            {
                std::lock_guard<std::mutex> lock(state.nameMutex);
                state.jobName = item.name;
            }

            try
            {
                if (item.task)
                    item.task();
            }
            catch (...)
            {
                handleError(std::current_exception());
            }

            state.busy.store(false, std::memory_order_relaxed);

            if (named)
            {
                std::lock_guard<std::mutex> lock(state.nameMutex);
                state.jobName.clear();
            }
        }
    }

    void WorkerPool::handleError(std::exception_ptr error) const
    {
        try
        {
            if (m_onError)
            {
                m_onError(error);
                return;
            }

            if (error)
                std::rethrow_exception(error);
        }
        catch (const std::exception& e)
        {
            std::fprintf(
                stderr,
                "LavaEngine::WorkerPool: unhandled exception: %s\n",
                e.what()
            );

            return;
        }
        catch (...)
        {
            std::fprintf(
                stderr,
                "LavaEngine::WorkerPool: unhandled unknown exception\n"
            );

            return;
        }

        std::fprintf(
            stderr,
            "LavaEngine::WorkerPool: unhandled empty exception\n"
        );
    }
}
