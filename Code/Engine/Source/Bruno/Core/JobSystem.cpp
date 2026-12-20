#include "brpch.h"
#include "JobSystem.h"

namespace Bruno
{
    void JobSystem::Initialize()
    {
        // Obtenemos los cores reales del procesador (dejamos 1 para el Main Thread / OS)
        uint32_t numThreads = std::thread::hardware_concurrency() - 1;
        if (numThreads == 0)
        {
            numThreads = 1;
        }
        
        for (uint32_t i = 0; i < numThreads; ++i)
        {
            m_workers.emplace_back([this]()
            {
                while (true)
                {
                    std::function<void()> job;
                    
                    // Esperar a que haya trabajo
                    {
                        std::unique_lock<std::mutex> lock(m_queueMutex);
                        m_condition.wait(lock, [this]
                        { 
                            return m_stop.load(std::memory_order_acquire) || 
                                       !m_highPriorityQueue.empty() || 
                                       !m_lowPriorityQueue.empty();
                        });

                        if (m_stop.load(std::memory_order_acquire) && 
                                m_highPriorityQueue.empty() && 
                                m_lowPriorityQueue.empty())
                        {
                            return;
                        }
                        
                        // PREFERENCIA ESTRICTA: Siempre vaciar alta prioridad primero
                        if (!m_highPriorityQueue.empty())
                        {
                            job = std::move(m_highPriorityQueue.front());
                            m_highPriorityQueue.pop();
                        }
                        else if (!m_lowPriorityQueue.empty())
                        {
                            job = std::move(m_lowPriorityQueue.front());
                            m_lowPriorityQueue.pop();
                        }
                    }
                    
                    // Ejecutar fuera del lock
                    if (job)
                    {
                        job();
                    }
                }
            });
        }
    }

    void JobSystem::Shutdown()
    {
        m_stop.store(true);
        m_condition.notify_all();
        for (std::thread& worker : m_workers)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }
    }

    void JobSystem::Execute(std::function<void()> job, JobDispatchGroup* group, JobPriority priority)
    {
        if (group)
        {
            group->pendingJobs.fetch_add(1, std::memory_order_relaxed);
        }

        {
            std::scoped_lock lock(m_queueMutex);
            auto jobWrapper = [job = std::move(job), group]()
            {
                job();
                if (group)
                {
                    group->pendingJobs.fetch_sub(1, std::memory_order_release);
                }
            };
            
            if (priority == JobPriority::High)
            {
                m_highPriorityQueue.emplace(std::move(jobWrapper));
            }
            else
            {
                m_lowPriorityQueue.emplace(std::move(jobWrapper));
            }
            
        }
        m_condition.notify_one();
    }

    void JobSystem::Dispatch(uint32_t jobCount, uint32_t groupSize, const std::function<void(uint32_t start, uint32_t end)> &job, JobDispatchGroup* group)
    {
        if (jobCount == 0)
        {
            return;
        }
        
        uint32_t groupCount = (jobCount + groupSize - 1) / groupSize;
        
        if (group)
        {
            group->pendingJobs.fetch_add(groupCount, std::memory_order_relaxed);
        }

        {
            std::scoped_lock lock(m_queueMutex);
            for (uint32_t i = 0; i < groupCount; ++i)
            {
                uint32_t start = i * groupSize;
                uint32_t end = std::min<uint32_t>(start + groupSize, jobCount);

                m_highPriorityQueue.emplace([job, start, end, group]()
                {
                    job(start, end);
                    if (group)
                    {
                        group->pendingJobs.fetch_sub(1, std::memory_order_release);
                    }
                });
            }
        }
        
        // Despertamos a todos los hilos posibles para este trabajo masivo
        m_condition.notify_all();
    }

    void JobSystem::Wait(const JobDispatchGroup& group)
    {
        // Mientras haya tareas en este grupo...
        while (group.pendingJobs.load(std::memory_order_acquire) > 0)
        {
            std::function<void()> job;
            
            // ¡CRÍTICO! El hilo principal roba tareas, pero JAMÁS toca m_lowPriorityQueue
            if (TryPopHighPriorityOnly(job))
            {
                job();
            }
            else
            {
                // Si la cola está vacía pero el grupo no ha terminado, cedemos ciclos
                std::this_thread::yield();
            }
        }
    }
    
    bool JobSystem::TryPopHighPriorityOnly(std::function<void()>& outJob)
    {
        std::scoped_lock lock(m_queueMutex);
        if (m_highPriorityQueue.empty() || m_stop.load(std::memory_order_relaxed))
        {
            return false;
        }
        
        outJob = std::move(m_highPriorityQueue.front());
        m_highPriorityQueue.pop();
        return true;
    }
}
