/**
 * @file main.cpp
 * @brief 内存管理模拟系统 — HTTP 服务器主入口
 *
 * 启动后端 HTTP 服务，提供 REST API 和 Web 前端。
 * 支持:
 *   - 动态分区分配 (首次适应 / 最佳适应)
 *   - 请求调页存储管理 (FIFO / LRU)
 */

#include "memory_manager.h"
#include "process_generator.h"
#include "paging_manager.h"
#include "instruction_generator.h"
#include "types.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <shellapi.h>
#endif

#include "third_party/httplib.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <atomic>
#include <sstream>
#include <fstream>

// ============================================================
// 全局对象
// ============================================================

static MemoryManager g_mgr(TOTAL_MEMORY_SIZE);
static std::atomic<bool> g_auto_running{false};
static std::thread g_auto_thread;
static std::mutex g_auto_mutex;

static PagingManager g_paging;
static std::atomic<bool> g_paging_running{false};
static std::thread g_paging_thread;
static std::mutex g_paging_mutex;
static std::atomic<int> g_paging_speed_ms{600};

// ============================================================
// 辅助工具
// ============================================================

/// 停止动态分区自动演示线程
static void stopAutoThread() {
    g_auto_running.store(false);
    g_mgr.setAutoRunning(false);
    std::lock_guard<std::mutex> lock(g_auto_mutex);
    if (g_auto_thread.joinable()) g_auto_thread.join();
}

/// 停止请求调页自动执行线程
static void stopPagingThread() {
    g_paging_running.store(false);
    std::lock_guard<std::mutex> lock(g_paging_mutex);
    if (g_paging_thread.joinable()) g_paging_thread.join();
}

/// 从 JSON body 解析整数 (简陋但够用)
static int parseJsonInt(const std::string& body, const std::string& key, int default_val = 0) {
    size_t pos = body.find("\"" + key + "\"");
    if (pos == std::string::npos) return default_val;
    size_t colon = body.find(":", pos);
    if (colon == std::string::npos) return default_val;
    size_t start = colon + 1;
    while (start < body.size() && (body[start] == ' ' || body[start] == '\t')) start++;
    std::string num;
    while (start < body.size() && std::isdigit(body[start])) num += body[start++];
    return num.empty() ? default_val : std::stoi(num);
}

/// JSON 字符串转义
static std::string jsonEscape(const std::string& s) {
    std::string out; out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:   out += c;
        }
    }
    return out;
}

static std::string js(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }
static std::string ok(const std::string& m = "ok") { return "{\"success\":true,\"message\":" + js(m) + "}"; }
static std::string err(const std::string& m) { return "{\"success\":false,\"message\":" + js(m) + "}"; }

// ============================================================
// 动态分区 - 类型 → JSON
// ============================================================

static std::string toJson(const FreeBlock& b) {
    std::ostringstream o;
    o << "{\"start_addr\":" << b.start_addr << ",\"size\":" << b.size << ",\"end_addr\":" << b.endAddr() << "}";
    return o.str();
}
static std::string toJson(const AllocatedBlock& b) {
    std::ostringstream o;
    o << "{\"start_addr\":" << b.start_addr << ",\"size\":" << b.size << ",\"pid\":" << b.pid << ",\"end_addr\":" << b.endAddr() << "}";
    return o.str();
}
static std::string toJson(const Process& p) {
    std::ostringstream o;
    o << "{\"pid\":" << p.pid
      << ",\"arrival_time\":" << p.arrival_time
      << ",\"run_time\":" << p.run_time
      << ",\"remaining_time\":" << p.remaining_time
      << ",\"memory_needed\":" << p.memory_needed
      << ",\"allocated_addr\":" << p.allocated_addr
      << ",\"status\":\"" << statusName(p.status) << "\""
      << ",\"status_code\":" << static_cast<int>(p.status)
      << ",\"is_manual\":" << (p.is_manual ? "true" : "false") << "}";
    return o.str();
}
template<typename T>
static std::string toJsonArray(const T& c) {
    std::ostringstream o; o << "[";
    bool f = true;
    for (const auto& item : c) { if (!f) o << ","; o << toJson(item); f = false; }
    o << "]"; return o.str();
}
static std::string toJson(const MemoryState& s) {
    std::ostringstream o;
    o << "{"
      << "\"total_memory\":" << s.total_memory
      << ",\"free_memory\":" << s.free_memory
      << ",\"used_memory\":" << s.used_memory
      << ",\"simulation_time\":" << s.simulation_time
      << ",\"auto_running\":" << (s.auto_running ? "true" : "false")
      << ",\"sim_mode\":" << static_cast<int>(s.sim_mode)
      << ",\"sim_mode_name\":\"" << simModeName(s.sim_mode) << "\""
      << ",\"algorithm\":\"" << algorithmName(s.current_algo) << "\""
      << ",\"algorithm_code\":" << static_cast<int>(s.current_algo)
      << ",\"free_blocks\":" << toJsonArray(s.free_blocks)
      << ",\"allocated_blocks\":" << toJsonArray(s.allocated_blocks)
      << ",\"processes\":" << toJsonArray(s.processes) << "}";
    return o.str();
}

// ============================================================
// 请求调页 - 类型 → JSON
// ============================================================

static std::string toJson(const MemoryFrame& f) {
    std::ostringstream o;
    o << "{\"frame_no\":" << f.frame_no << ",\"page_no\":" << f.page_no << ",\"is_current\":" << (f.is_current ? "true" : "false") << "}";
    return o.str();
}
static std::string toJson(const PageTableEntry& e) {
    std::ostringstream o;
    o << "{\"page_no\":" << e.page_no << ",\"frame_no\":" << e.frame_no << ",\"valid\":" << (e.valid ? "true" : "false")
      << ",\"load_time\":" << e.load_time << ",\"last_access_time\":" << e.last_access_time << "}";
    return o.str();
}
static std::string toJson(const Instruction& i) {
    std::ostringstream o;
    o << "{\"addr\":" << i.addr << ",\"page_no\":" << i.page_no << ",\"offset\":" << i.offset
      << ",\"physical_addr\":" << i.physical_addr << ",\"is_current\":" << (i.is_current ? "true" : "false") << "}";
    return o.str();
}
static std::string toJsonArrayInt(const std::vector<int>& a) {
    std::ostringstream o; o << "[";
    for (size_t i = 0; i < a.size(); i++) { if (i > 0) o << ","; o << a[i]; }
    o << "]"; return o.str();
}
static std::string toJson(const PagingState& s) {
    std::ostringstream exe; exe << "[";
    for (size_t i = 0; i < s.executed_addrs.size(); i++) {
        if (i > 0) exe << ",";
        exe << (s.executed_addrs[i] ? "1" : "0");
    }
    exe << "]";

    std::ostringstream o;
    o << "{"
      << "\"algorithm\":\"" << pageAlgoName(s.algorithm) << "\""
      << ",\"algorithm_code\":" << static_cast<int>(s.algorithm)
      << ",\"total_instructions\":" << s.total_instructions
      << ",\"total_pages\":" << s.total_pages
      << ",\"frame_count\":" << s.frame_count
      << ",\"frames\":" << toJsonArray(s.frames)
      << ",\"page_table\":" << toJsonArray(s.page_table)
      << ",\"current_instruction\":" << toJson(s.current_instruction)
      << ",\"current_step\":" << s.current_step
      << ",\"total_accesses\":" << s.total_accesses
      << ",\"page_faults\":" << s.page_faults
      << ",\"fault_rate\":" << s.fault_rate
      << ",\"seq_index\":" << s.seq_index
      << ",\"running\":" << (s.running ? "true" : "false")
      << ",\"finished\":" << (s.finished ? "true" : "false")
      << ",\"evicted_page\":" << s.evicted_page
      << ",\"loaded_page\":" << s.loaded_page
      << ",\"had_page_fault\":" << (s.had_page_fault ? "true" : "false")
      << ",\"last_event\":" << js(s.last_event)
      << ",\"instruction_sequence\":" << toJsonArrayInt(s.instruction_sequence)
      << ",\"executed_addrs\":" << exe.str()
      << ",\"speed_ms\":" << s.speed_ms << "}";
    return o.str();
}

// ============================================================
// Web 文件加载
// ============================================================

static std::string readWebFile(const std::string& filename) {
    for (const auto& prefix : {"web/"}) {
        std::ifstream file(std::string(prefix) + filename);
        if (file.is_open()) {
            std::ostringstream ss; ss << file.rdbuf();
            printf("[Server] 已加载: %s%s\n", prefix, filename.c_str());
            return ss.str();
        }
    }
    fprintf(stderr, "[Server] 警告: 找不到文件 %s\n", filename.c_str());
    return "";
}

// ============================================================
// 自动演示线程
// ============================================================

static void autoDemoThread() {
    printf("[AutoDemo] 自动演示线程启动\n");
    ProcessGenerator gen;
    auto processes = gen.generate(AUTO_PROCESS_COUNT, TOTAL_MEMORY_SIZE);
    g_mgr.loadProcesses(processes);

    int max_time = 0;
    for (const auto& p : processes)
        if (p.arrival_time + p.run_time > max_time) max_time = p.arrival_time + p.run_time;
    printf("[AutoDemo] 预计总时长: %d 秒\n", max_time);

    int sim_time = 0;
    while (g_auto_running.load()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (!g_auto_running.load()) break;
        g_mgr.tick(1);
        sim_time++;

        MemoryState state = g_mgr.getState();
        bool all_done = true;
        for (const auto& p : state.processes) {
            if (p.status == ProcessStatus::RUNNING || p.status == ProcessStatus::WAITING)
            { all_done = false; break; }
        }
        if (all_done && sim_time > max_time) {
            printf("[AutoDemo] 执行完毕, 演示结束\n");
            g_mgr.setAutoRunning(false);
            g_auto_running.store(false);
            break;
        }
        if (sim_time > max_time * 2 + 30) {
            printf("[AutoDemo] 超时, 强制结束\n");
            g_mgr.setAutoRunning(false);
            g_auto_running.store(false);
            break;
        }
    }
    printf("[AutoDemo] 自动演示线程结束\n");
}

// ============================================================
// 主函数
// ============================================================

int main(int argc, char* argv[]) {
    int port = (argc > 1) ? atoi(argv[1]) : 8080;

    printf("========================================\n");
    printf("  内存管理模拟系统 v1.0\n");
    printf("  动态分区分配 + 请求调页存储管理\n");
    printf("  端口: %d, 总内存: %d KB\n", port, TOTAL_MEMORY_SIZE);
    printf("========================================\n\n");

    httplib::Server svr;

    // ---- 静态文件 ----
    std::string html = readWebFile("index.html");
    svr.Get("/", [&html](const httplib::Request&, httplib::Response& res) {
        if (html.empty())
            res.set_content("<h1>index.html not found</h1>", "text/html; charset=utf-8");
        else
            res.set_content(html, "text/html; charset=utf-8");
    });

    // ========================================================
    //  动态分区 API
    // ========================================================

    svr.Get("/api/state", [](const httplib::Request&, httplib::Response& res) {
        MemoryState s = g_mgr.getState();
        s.auto_running = g_auto_running.load();
        res.set_content(toJson(s), "application/json; charset=utf-8");
    });

    svr.Post("/api/allocate", [](const httplib::Request& req, httplib::Response& res) {
        int memory = parseJsonInt(req.body, "memory", 0);
        if (memory <= 0 || memory > TOTAL_MEMORY_SIZE) {
            res.set_content(err("内存大小必须在 1~" + std::to_string(TOTAL_MEMORY_SIZE) + " KB 之间"),
                           "application/json; charset=utf-8");
            return;
        }
        const Process& proc = g_mgr.allocateManualProcess(memory);
        std::ostringstream o;
        o << "{\"success\":" << (proc.status == ProcessStatus::RUNNING ? "true" : "false")
          << ",\"process\":" << toJson(proc)
          << ",\"message\":" << js(proc.status == ProcessStatus::RUNNING
                ? "进程 P" + std::to_string(proc.pid) + " 分配成功 (" + std::to_string(memory) + "KB)"
                : "进程 P" + std::to_string(proc.pid) + " 分配失败: 内存不足") << "}";
        res.set_content(o.str(), "application/json; charset=utf-8");
    });

    svr.Post(R"(/api/release/(\d+))", [](const httplib::Request& req, httplib::Response& res) {
        int pid = std::stoi(req.matches[1]);
        res.set_content(g_mgr.releaseProcess(pid) ? ok("进程 P" + std::to_string(pid) + " 已回收")
                                                   : err("进程 P" + std::to_string(pid) + " 回收失败"),
                       "application/json; charset=utf-8");
    });

    svr.Post("/api/mode/manual", [](const httplib::Request&, httplib::Response& res) {
        stopAutoThread();
        g_mgr.setMode(SimMode::MANUAL);
        res.set_content(ok("已切换到手动模式"), "application/json; charset=utf-8");
    });
    svr.Post("/api/mode/auto", [](const httplib::Request&, httplib::Response& res) {
        stopAutoThread();
        g_mgr.setMode(SimMode::AUTO);
        res.set_content(ok("已切换到自动演示模式"), "application/json; charset=utf-8");
    });

    svr.Post("/api/algorithm/first_fit", [](const httplib::Request&, httplib::Response& res) {
        g_mgr.setAlgorithm(Algorithm::FIRST_FIT);
        res.set_content(ok("已切换为首次适应算法"), "application/json; charset=utf-8");
    });
    svr.Post("/api/algorithm/best_fit", [](const httplib::Request&, httplib::Response& res) {
        g_mgr.setAlgorithm(Algorithm::BEST_FIT);
        res.set_content(ok("已切换为最佳适应算法"), "application/json; charset=utf-8");
    });

    svr.Post("/api/auto/start", [](const httplib::Request&, httplib::Response& res) {
        if (g_auto_running.load()) {
            res.set_content(err("自动演示已在运行中"), "application/json; charset=utf-8");
            return;
        }
        g_mgr.reset();
        g_auto_running.store(true);
        g_mgr.setAutoRunning(true);
        {
            std::lock_guard<std::mutex> lock(g_auto_mutex);
            if (g_auto_thread.joinable()) g_auto_thread.join();
            g_auto_thread = std::thread(autoDemoThread);
        }
        res.set_content(ok("自动演示已启动"), "application/json; charset=utf-8");
    });
    svr.Post("/api/auto/stop", [](const httplib::Request&, httplib::Response& res) {
        if (!g_auto_running.load()) {
            res.set_content(err("自动演示未在运行"), "application/json; charset=utf-8");
            return;
        }
        stopAutoThread();
        res.set_content(ok("自动演示已停止"), "application/json; charset=utf-8");
    });

    svr.Post("/api/reset", [](const httplib::Request&, httplib::Response& res) {
        stopAutoThread();
        g_mgr.reset();
        res.set_content(ok("系统已重置"), "application/json; charset=utf-8");
    });

    svr.Get("/api/events", [](const httplib::Request&, httplib::Response& res) {
        auto events = g_mgr.drainEvents();
        std::ostringstream o; o << "{\"events\":[";
        for (size_t i = 0; i < events.size(); i++) { if (i > 0) o << ","; o << js(events[i]); }
        o << "]}";
        res.set_content(o.str(), "application/json; charset=utf-8");
    });

    // ========================================================
    //  请求调页 API
    // ========================================================

    svr.Get("/api/paging/state", [](const httplib::Request&, httplib::Response& res) {
        PagingState s = g_paging.getState();
        s.running = g_paging_running.load();
        s.speed_ms = g_paging_speed_ms.load();
        res.set_content(toJson(s), "application/json; charset=utf-8");
    });

    svr.Post("/api/paging/start", [](const httplib::Request&, httplib::Response& res) {
        if (g_paging_running.load()) {
            res.set_content(err("调页模拟已在运行中"), "application/json; charset=utf-8");
            return;
        }
        InstructionGenerator gen;
        auto seq = gen.generate();
        g_paging.init(seq);
        g_paging_running.store(true);
        {
            std::lock_guard<std::mutex> lock(g_paging_mutex);
            if (g_paging_thread.joinable()) g_paging_thread.join();
            g_paging_thread = std::thread([]() {
                while (g_paging_running.load() && !g_paging.isFinished()) {
                    int delay = g_paging_speed_ms.load();
                    if (delay < 20) delay = 20;
                    std::this_thread::sleep_for(std::chrono::milliseconds(delay));
                    if (!g_paging_running.load()) break;
                    g_paging.step();
                }
                g_paging_running.store(false);
            });
        }
        res.set_content(ok("调页模拟已启动 (" + std::to_string(seq.size()) + "条指令)"),
                       "application/json; charset=utf-8");
    });
    svr.Post("/api/paging/stop", [](const httplib::Request&, httplib::Response& res) {
        if (!g_paging_running.load()) {
            res.set_content(err("调页模拟未在运行"), "application/json; charset=utf-8");
            return;
        }
        stopPagingThread();
        res.set_content(ok("调页模拟已停止"), "application/json; charset=utf-8");
    });
    svr.Post("/api/paging/step", [](const httplib::Request&, httplib::Response& res) {
        int r = g_paging.step();
        std::ostringstream o;
        o << "{\"success\":true,\"result\":" << r
          << ",\"finished\":" << (g_paging.isFinished() ? "true" : "false")
          << ",\"step\":" << g_paging.currentStep() << "}";
        res.set_content(o.str(), "application/json; charset=utf-8");
    });

    svr.Post("/api/paging/algorithm/fifo", [](const httplib::Request&, httplib::Response& res) {
        g_paging.setAlgorithm(PageAlgorithm::FIFO);
        res.set_content(ok("已切换为 FIFO 算法"), "application/json; charset=utf-8");
    });
    svr.Post("/api/paging/algorithm/lru", [](const httplib::Request&, httplib::Response& res) {
        g_paging.setAlgorithm(PageAlgorithm::LRU);
        res.set_content(ok("已切换为 LRU 算法"), "application/json; charset=utf-8");
    });

    svr.Post("/api/paging/speed", [](const httplib::Request& req, httplib::Response& res) {
        int delay = parseJsonInt(req.body, "delay_ms", -1);
        if (delay < 20 || delay > 5000) {
            res.set_content(err("速度必须在 20~5000 毫秒之间"), "application/json; charset=utf-8");
            return;
        }
        g_paging_speed_ms.store(delay);
        res.set_content(ok("执行速度已设置为 " + std::to_string(delay) + "ms/条"),
                       "application/json; charset=utf-8");
    });
    svr.Post("/api/paging/reset", [](const httplib::Request&, httplib::Response& res) {
        stopPagingThread();
        g_paging.reset();
        res.set_content(ok("调页系统已重置"), "application/json; charset=utf-8");
    });

    // ---- 404 ----
    svr.set_error_handler([](const httplib::Request&, httplib::Response& res) {
        res.set_content(err("Not Found"), "application/json; charset=utf-8");
    });

    // ---- 启动 ----
    printf("[Server] 启动 HTTP 服务器 (端口 %d)...\n", port);
    printf("[Server] 打开浏览器访问: http://localhost:%d\n", port);
#ifdef _WIN32
    ShellExecuteA(nullptr, "open", ("http://localhost:" + std::to_string(port)).c_str(),
                  nullptr, nullptr, SW_SHOWNORMAL);
#endif
    if (!svr.listen("0.0.0.0", port)) {
        fprintf(stderr, "[Server] 服务器启动失败! 端口 %d 可能被占用。\n", port);
        return 1;
    }
    return 0;
}
