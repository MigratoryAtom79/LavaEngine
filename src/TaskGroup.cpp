#include "../include/LavaEngine/TaskGroup.hpp"

namespace LavaEngine
{
    TaskGroup::TaskGroup(std::size_t count)
        : m_state(std::make_shared<State>())
    {
        m_state->remaining.store(count, std::memory_order_relaxed);
    }

    void TaskGroup::done()
    {
        std::size_t current =
            m_state->remaining.load(std::memory_order_acquire);

        while (current != 0)
        {
            if (m_state->remaining.compare_exchange_weak(
                current,
                current - 1,
                std::memory_order_acq_rel,
                std::memory_order_acquire
            ))
            {
                if (current == 1)
                    m_state->remaining.notify_all();

                return;
            }
        }
    }

    void TaskGroup::wait()
    {
        std::size_t current =
            m_state->remaining.load(std::memory_order_acquire);

        while (current != 0)
        {
            m_state->remaining.wait(current, std::memory_order_acquire);
            current = m_state->remaining.load(std::memory_order_acquire);
        }
    }

    void TaskGroup::add(std::size_t count)
    {
        m_state->remaining.fetch_add(count, std::memory_order_relaxed);
    }

    std::size_t TaskGroup::remaining() const
    {
        return m_state->remaining.load(std::memory_order_acquire);
    }
}
