#include "instruction_generator.h"
#include <cstdio>

InstructionGenerator::InstructionGenerator()
    : rng_(std::random_device{}())
{}

void InstructionGenerator::setSeed(unsigned int seed) { rng_.seed(seed); }

int InstructionGenerator::randInt(int min, int max) {
    if (min >= max) return min;
    std::uniform_int_distribution<int> dist(min, max);
    return dist(rng_);
}

void InstructionGenerator::resetStats() {
    stat_sequential_ = 0;
    stat_forward_ = 0;
    stat_backward_ = 0;
}

std::vector<int> InstructionGenerator::generate()
{
    resetStats();

    const int TOTAL = PAGING_TOTAL_INSTRUCTIONS;  // 320
    std::vector<int> sequence;
    std::vector<bool> used(TOTAL, false);

    // 1. 随机选取起始指令 m
    int m = randInt(0, TOTAL - 1);
    sequence.push_back(m);
    used[m] = true;

    // 2. m+1 (顺序执行)
    if (m + 1 < TOTAL && !used[m + 1]) {
        sequence.push_back(m + 1);
        used[m + 1] = true;
        stat_sequential_++;
    }

    // 3. 主循环: 向前跳转 → 顺序 → 向后跳转 → 顺序 → ...
    while ((int)sequence.size() < TOTAL) {
        // ---- 向前跳转: 在 [0, m-1] 中选取未执行指令 ----
        std::vector<int> forward;
        for (int i = 0; i < m; i++) {
            if (!used[i]) forward.push_back(i);
        }

        if (forward.empty()) break;  // 无法继续

        int m1 = forward[randInt(0, (int)forward.size() - 1)];
        sequence.push_back(m1);
        used[m1] = true;
        stat_forward_++;

        if ((int)sequence.size() >= TOTAL) break;

        // ---- m1+1 (顺序执行) ----
        if (m1 + 1 < TOTAL && !used[m1 + 1]) {
            sequence.push_back(m1 + 1);
            used[m1 + 1] = true;
            stat_sequential_++;
        }

        if ((int)sequence.size() >= TOTAL) break;

        // ---- 向后跳转: 在 [m1+2, 319] 中选取未执行指令 ----
        std::vector<int> backward;
        for (int i = m1 + 2; i < TOTAL; i++) {
            if (!used[i]) backward.push_back(i);
        }

        if (backward.empty()) break;

        int m2 = backward[randInt(0, (int)backward.size() - 1)];
        sequence.push_back(m2);
        used[m2] = true;
        stat_backward_++;

        if ((int)sequence.size() >= TOTAL) break;

        // ---- m2+1 (顺序执行) ----
        if (m2 + 1 < TOTAL && !used[m2 + 1]) {
            sequence.push_back(m2 + 1);
            used[m2 + 1] = true;
            stat_sequential_++;
        }

        // 更新 m 为 m2, 继续下一轮
        m = m2;
    }

    // 4. 如果未填满 320 条, 用剩余指令补全
    if ((int)sequence.size() < TOTAL) {
        for (int i = 0; i < TOTAL; i++) {
            if (!used[i]) {
                sequence.push_back(i);
                used[i] = true;
                // 剩余补全的计为顺序执行
                stat_sequential_++;
                if ((int)sequence.size() >= TOTAL) break;
            }
        }
    }

    printf("[指令生成] 共生成 %zu 条指令 (目标 %d)\n", sequence.size(), TOTAL);
    printf("  顺序执行: %d (%.1f%%)\n",
           stat_sequential_, 100.0 * stat_sequential_ / TOTAL);
    printf("  向前跳转: %d (%.1f%%)\n",
           stat_forward_, 100.0 * stat_forward_ / TOTAL);
    printf("  向后跳转: %d (%.1f%%)\n",
           stat_backward_, 100.0 * stat_backward_ / TOTAL);

    return sequence;
}
