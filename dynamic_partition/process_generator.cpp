#include "process_generator.h"
#include <algorithm>
#include <cstdio>

ProcessGenerator::ProcessGenerator()
    : rng_(std::random_device{}())
{}

void ProcessGenerator::setSeed(unsigned int seed)
{
    rng_.seed(seed);
}

int ProcessGenerator::randInt(int min, int max)
{
    if (min >= max) return min;
    std::uniform_int_distribution<int> dist(min, max);
    return dist(rng_);
}

std::vector<Process> ProcessGenerator::generate(int count, int total_memory)
{
    std::vector<Process> processes;
    processes.reserve(count);

    int current_time = 0;

    for (int i = 0; i < count; i++) {
        int pid = i + 1;

        // 到达间隔: 1~5 秒
        int arrival_interval = randInt(AUTO_ARRIVAL_MIN, AUTO_ARRIVAL_MAX);
        current_time += arrival_interval;

        // 运行时长: 5~20 秒
        int run_time = randInt(AUTO_RUNTIME_MIN, AUTO_RUNTIME_MAX);

        // 内存需求: 20~200 KB
        // 但不超过总内存的 60%，避免单个进程占据过大
        int max_mem = std::min(AUTO_MEM_MAX, total_memory * 60 / 100);
        int min_mem = AUTO_MEM_MIN;
        int memory_needed = randInt(min_mem, max_mem);

        // 针对 640K 场景做特殊调整:
        // 前几个进程不要太大，保证初始时能顺利分配
        if (i < 3) {
            memory_needed = randInt(30, 100);
        }

        // 每隔一段时间插入一个小进程 (便于回收和展示)
        if (i > 0 && i % 5 == 0) {
            memory_needed = randInt(20, 50);
        }

        // 确保运行时间不会超过某个合理上界
        // 进程应该在演示期间完成，避免全都不回收
        Process proc(pid, current_time, run_time, memory_needed);
        proc.status = ProcessStatus::WAITING;

        processes.push_back(proc);
    }

    printf("[生成器] 已生成 %d 个进程 (总内存 %d KB)\n", count, total_memory);

    // 打印生成摘要
    int total_duration = current_time;
    int avg_arrival = (count > 0) ? total_duration / count : 0;
    printf("[生成器] 总时间跨度: %d 秒, 平均到达间隔: %d 秒\n",
           total_duration, avg_arrival);

    return processes;
}
