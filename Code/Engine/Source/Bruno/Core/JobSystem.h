#pragma once

#include <thread>
#include <mutex>
#include <condition_variable>
#include <vector>
#include <functional>
#include <queue>
#include <atomic>

namespace Bruno
{
    enum class JobPriority
    {
        High, // Tareas críticas del frame (Culling, Físicas)
        Low   // Tareas de fondo asíncronas (Decodificación de Texturas, I/O)
    };

    // Alineación de Caché para evitar False Sharing
    struct alignas(64) JobDispatchGroup
    {
        std::atomic<uint32_t> pendingJobs{ 0 };
    };
    
    class JobSystem
    {
    public:
        static JobSystem& Get()
        {
            static JobSystem instance;
            return instance;
        }
        
        void Initialize();
        void Shutdown();
        
        // Añadir una tarea individual
        void Execute(std::function<void()> job, JobDispatchGroup* group = nullptr, JobPriority priority = JobPriority::High);

        // Dispatch Masivo (Data-Oriented Map-Reduce)
        // Divide una tarea grande (ej: 10,000 entidades) en "Chunks" para distribuirla en múltiples hilos
        void Dispatch(uint32_t jobCount, uint32_t groupSize, const std::function<void(uint32_t start, uint32_t end)>& job, JobDispatchGroup* group);
        
        // Esperar a que todo termine (Sincronización en el Main Thread)
        void Wait(const JobDispatchGroup& group);
        
    private:
        // Función interna para extraer un job de forma segura y rápida
        bool TryPopHighPriorityOnly(std::function<void()>& outJob);
        
        std::vector<std::thread> m_workers;
        
        std::queue<std::function<void()>> m_highPriorityQueue;
        std::queue<std::function<void()>> m_lowPriorityQueue;
        
        std::mutex m_queueMutex;
        std::condition_variable m_condition;
        
        std::atomic<bool> m_stop{ false };
    };
}