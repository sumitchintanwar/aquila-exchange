#pragma once
// benchmarks/framework/hardware_context.hpp
//
// Hardware context collector.
//
// Gathers all benchmark-relevant system properties at startup:
//   - CPU model, microarchitecture
//   - Compiler identity and flags
//   - Kernel version
//   - SMT (Hyper-Threading) on/off
//   - CPU frequency governor
//   - NUMA topology
//   - Huge Pages status
//
// Used by every benchmark to record the execution environment alongside
// timing results, making numbers reproducible and comparable.
//
// Platform support:
//   Linux  — reads /proc/cpuinfo, /sys/devices, /proc/meminfo, sysctl
//   Windows — reads registry / WMI via wmic (best-effort)
//   macOS  — reads sysctl
//   Other  — returns "unknown" for unavailable fields

#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#define popen  _popen
#define pclose _pclose
#endif

namespace hft::bench {

// ─────────────────────────────────────────────────────────────────────────────
// HardwareContext — immutable snapshot collected once at program startup
// ─────────────────────────────────────────────────────────────────────────────

struct HardwareContext {
    // CPU
    std::string cpu_model;           // e.g. "Intel(R) Xeon(R) Gold 6154 CPU @ 3.00GHz"
    std::string microarchitecture;   // e.g. "Skylake-SP", "Zen 3", "Alder Lake"
    int         logical_cpus{0};     // total logical CPUs (including SMT)
    int         physical_cores{0};   // physical cores (best effort)
    std::string smt_status;          // "on" | "off" | "unknown"
    std::string freq_governor;       // "performance" | "powersave" | "schedutil" | "unknown"
    double      base_freq_ghz{0.0};  // nominal base frequency in GHz
    std::string numa_topology;       // e.g. "2 nodes: [0-15] [16-31]"

    // Compiler
    std::string compiler;            // e.g. "GCC 12.3.0" or "Clang 16.0.6"
    std::string compiler_flags;      // populated from __OPTIMIZE__ and compile-time macros
    std::string cpp_standard;        // e.g. "C++20"

    // Kernel / OS
    std::string kernel_version;      // e.g. "6.5.0-1024-aws"
    std::string os_description;      // e.g. "Ubuntu 22.04.3 LTS"

    // Memory
    std::string hugepages_status;    // "enabled (2MB)" | "enabled (1GB)" | "disabled"
    std::string hugepages_details;   // e.g. "HugePages_Total: 512"

    // Collection timestamp
    std::string collected_at;        // ISO-8601
};

// ─────────────────────────────────────────────────────────────────────────────
// Internal helpers
// ─────────────────────────────────────────────────────────────────────────────

namespace detail {

inline std::string run_cmd(const std::string& cmd) {
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return "";
    std::array<char, 256> buf{};
    std::string result;
    while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe)) {
        result += buf.data();
    }
    pclose(pipe);
    // Strip trailing whitespace/newlines
    while (!result.empty() && (result.back() == '\n' || result.back() == '\r'
                               || result.back() == ' '))
        result.pop_back();
    return result;
}

inline std::string read_first_line(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) return "";
    std::string line;
    std::getline(f, line);
    return line;
}

inline std::string grep_proc_cpuinfo(const std::string& key) {
#ifdef __linux__
    std::ifstream f("/proc/cpuinfo");
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind(key, 0) == 0) {
            auto pos = line.find(':');
            if (pos != std::string::npos) {
                auto val = line.substr(pos + 2);
                while (!val.empty() && (val.back() == '\n' || val.back() == '\r'))
                    val.pop_back();
                return val;
            }
        }
    }
#endif
    (void)key;
    return "";
}

inline std::string compiler_id() {
    std::string id;
#if defined(__clang__)
    id = "Clang " + std::to_string(__clang_major__) + "."
       + std::to_string(__clang_minor__) + "."
       + std::to_string(__clang_patchlevel__);
#elif defined(__GNUC__)
    id = "GCC " + std::to_string(__GNUC__) + "."
       + std::to_string(__GNUC_MINOR__) + "."
       + std::to_string(__GNUC_PATCHLEVEL__);
#elif defined(_MSC_VER)
    id = "MSVC " + std::to_string(_MSC_VER);
#else
    id = "unknown";
#endif
    return id;
}

inline std::string compiler_flags_str() {
    std::string flags;
#if defined(__OPTIMIZE__)
    flags += "-O";
  #if defined(__OPTIMIZE_SIZE__)
    flags += "s";
  #else
    flags += "2+";
  #endif
#else
    flags += "-O0";
#endif
#if defined(__LTO__)
    flags += " -flto";
#endif
#if defined(__AVX2__)
    flags += " -mavx2";
#elif defined(__AVX__)
    flags += " -mavx";
#elif defined(__SSE4_2__)
    flags += " -msse4.2";
#endif
#if defined(NDEBUG)
    flags += " -DNDEBUG";
#endif
    return flags.empty() ? "unknown" : flags;
}

inline std::string cpp_std() {
#if __cplusplus >= 202302L
    return "C++23";
#elif __cplusplus >= 202002L
    return "C++20";
#elif __cplusplus >= 201703L
    return "C++17";
#else
    return "C++14 or older";
#endif
}

inline std::string iso8601_now() {
    auto now_tp = std::chrono::system_clock::now();
    std::time_t now_t = std::chrono::system_clock::to_time_t(now_tp);
    std::array<char, 32> buf{};
    std::strftime(buf.data(), buf.size(), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now_t));
    return std::string(buf.data());
}

} // namespace detail

// ─────────────────────────────────────────────────────────────────────────────
// collect() — gather all context. Call once at benchmark startup.
// ─────────────────────────────────────────────────────────────────────────────

inline HardwareContext collect_hardware_context() {
    HardwareContext ctx;
    ctx.collected_at   = detail::iso8601_now();
    ctx.compiler       = detail::compiler_id();
    ctx.compiler_flags = detail::compiler_flags_str();
    ctx.cpp_standard   = detail::cpp_std();

#ifdef __linux__
    // ── CPU model ────────────────────────────────────────────────────────────
    ctx.cpu_model = detail::grep_proc_cpuinfo("model name");

    // ── Logical CPUs ─────────────────────────────────────────────────────────
    {
        auto s = detail::run_cmd("nproc 2>/dev/null");
        if (!s.empty()) ctx.logical_cpus = std::stoi(s);
    }

    // ── Physical cores ───────────────────────────────────────────────────────
    {
        auto s = detail::run_cmd(
            "grep -m1 'cpu cores' /proc/cpuinfo 2>/dev/null | awk -F: '{print $2}'");
        if (!s.empty()) {
            try { ctx.physical_cores = std::stoi(s); } catch (...) {}
        }
    }

    // ── SMT ──────────────────────────────────────────────────────────────────
    {
        auto s = detail::read_first_line(
            "/sys/devices/system/cpu/smt/active");
        ctx.smt_status = (s == "1") ? "on" : (s == "0") ? "off" : "unknown";
    }

    // ── CPU frequency governor ────────────────────────────────────────────────
    {
        auto s = detail::run_cmd(
            "cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null");
        ctx.freq_governor = s.empty() ? "unknown" : s;
    }

    // ── Base frequency ────────────────────────────────────────────────────────
    {
        auto s = detail::grep_proc_cpuinfo("cpu MHz");
        if (!s.empty()) {
            try { ctx.base_freq_ghz = std::stod(s) / 1000.0; } catch (...) {}
        }
    }

    // ── Microarchitecture (best-effort via lscpu) ─────────────────────────────
    {
        auto s = detail::run_cmd("lscpu 2>/dev/null | grep 'Model name' | head -1");
        if (!s.empty()) {
            // Try to extract uarch from family/model numbers
            auto fam = detail::run_cmd(
                "lscpu 2>/dev/null | grep 'CPU family' | awk '{print $3}'");
            auto mod = detail::run_cmd(
                "lscpu 2>/dev/null | grep 'Model:' | head -1 | awk '{print $2}'");
            if (!fam.empty() && !mod.empty()) {
                ctx.microarchitecture = "family=" + fam + " model=" + mod;
            } else {
                ctx.microarchitecture = "see cpu_model";
            }
        }
    }

    // ── NUMA topology ─────────────────────────────────────────────────────────
    {
        auto s = detail::run_cmd("numactl --hardware 2>/dev/null | head -3");
        ctx.numa_topology = s.empty() ? "numactl not available" : s;
    }

    // ── Kernel version ────────────────────────────────────────────────────────
    {
        ctx.kernel_version = detail::run_cmd("uname -r 2>/dev/null");
    }

    // ── OS description ────────────────────────────────────────────────────────
    {
        auto s = detail::run_cmd(
            "lsb_release -ds 2>/dev/null || cat /etc/os-release 2>/dev/null | grep PRETTY_NAME | cut -d= -f2");
        ctx.os_description = s.empty() ? "unknown" : s;
    }

    // ── Huge pages ────────────────────────────────────────────────────────────
    {
        auto total_2m = detail::run_cmd(
            "grep HugePages_Total /proc/meminfo 2>/dev/null | awk '{print $2}'");
        auto sz_kb    = detail::run_cmd(
            "grep Hugepagesize /proc/meminfo 2>/dev/null | awk '{print $2}'");
        if (!total_2m.empty() && total_2m != "0") {
            int sz = sz_kb.empty() ? 2048 : std::stoi(sz_kb);
            ctx.hugepages_status  = "enabled (" + std::to_string(sz / 1024) + " MB)";
            ctx.hugepages_details = "HugePages_Total: " + total_2m;
        } else {
            ctx.hugepages_status  = "disabled";
            ctx.hugepages_details = "HugePages_Total: 0";
        }
    }

#elif defined(_WIN32)
    ctx.cpu_model      = detail::run_cmd("wmic cpu get name /value 2>nul | findstr Name");
    ctx.logical_cpus   = std::thread::hardware_concurrency();
    ctx.smt_status     = "unknown (Windows)";
    ctx.freq_governor  = "N/A (Windows)";
    ctx.numa_topology  = "see Task Manager";
    ctx.kernel_version = detail::run_cmd("ver 2>nul");
    ctx.os_description = detail::run_cmd("wmic os get caption /value 2>nul | findstr Caption");
    ctx.hugepages_status = "N/A (use Large Pages API on Windows)";

#elif defined(__APPLE__)
    ctx.cpu_model      = detail::run_cmd("sysctl -n machdep.cpu.brand_string 2>/dev/null");
    ctx.logical_cpus   = std::thread::hardware_concurrency();
    ctx.smt_status     = "unknown (macOS)";
    ctx.freq_governor  = "N/A (macOS)";
    ctx.kernel_version = detail::run_cmd("uname -r 2>/dev/null");
    ctx.os_description = detail::run_cmd("sw_vers -productVersion 2>/dev/null");
    ctx.hugepages_status = "N/A (not applicable on macOS)";

#else
    ctx.cpu_model      = "unknown";
    ctx.smt_status     = "unknown";
    ctx.freq_governor  = "unknown";
    ctx.kernel_version = "unknown";
    ctx.hugepages_status = "unknown";
#endif

    return ctx;
}

// ─────────────────────────────────────────────────────────────────────────────
// Print the context to stdout in a readable format
// ─────────────────────────────────────────────────────────────────────────────

inline void print_hardware_context(const HardwareContext& ctx) {
    std::cout << "\n╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║              Benchmark Hardware Context              ║\n";
    std::cout << "╠══════════════════════════════════════════════════════╣\n";
    auto row = [](const std::string& k, const std::string& v) {
        std::cout << "║  " << std::left << std::setw(22) << k << v << "\n";
    };
    row("CPU Model:",        ctx.cpu_model.empty() ? "unknown" : ctx.cpu_model);
    row("Microarch:",        ctx.microarchitecture.empty() ? "unknown" : ctx.microarchitecture);
    row("Logical CPUs:",     std::to_string(ctx.logical_cpus));
    row("Physical Cores:",   std::to_string(ctx.physical_cores));
    row("SMT:",              ctx.smt_status);
    row("Base Freq:",        std::to_string(ctx.base_freq_ghz).substr(0,5) + " GHz");
    row("Freq Governor:",    ctx.freq_governor);
    row("NUMA:",             ctx.numa_topology.substr(0, 40));
    row("Huge Pages:",       ctx.hugepages_status);
    row("Kernel:",           ctx.kernel_version);
    row("OS:",               ctx.os_description);
    row("Compiler:",         ctx.compiler);
    row("Flags:",            ctx.compiler_flags);
    row("C++ Standard:",     ctx.cpp_standard);
    row("Collected At:",     ctx.collected_at);
    std::cout << "╚══════════════════════════════════════════════════════╝\n\n";
}

// ─────────────────────────────────────────────────────────────────────────────
// Emit context as a JSON object string (for regression store)
// ─────────────────────────────────────────────────────────────────────────────

inline std::string hardware_context_to_json(const HardwareContext& ctx) {
    auto esc = [](const std::string& s) {
        std::string out; out.reserve(s.size());
        for (char c : s) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') {}
            else out += c;
        }
        return out;
    };
    std::ostringstream ss;
    ss << "{"
       << "\"cpu_model\":\""        << esc(ctx.cpu_model) << "\""
       << ",\"microarch\":\""       << esc(ctx.microarchitecture) << "\""
       << ",\"logical_cpus\":"      << ctx.logical_cpus
       << ",\"physical_cores\":"    << ctx.physical_cores
       << ",\"smt\":\""             << esc(ctx.smt_status) << "\""
       << ",\"base_freq_ghz\":"     << ctx.base_freq_ghz
       << ",\"freq_governor\":\""   << esc(ctx.freq_governor) << "\""
       << ",\"numa\":\""            << esc(ctx.numa_topology.substr(0, 80)) << "\""
       << ",\"hugepages\":\""       << esc(ctx.hugepages_status) << "\""
       << ",\"kernel\":\""          << esc(ctx.kernel_version) << "\""
       << ",\"os\":\""              << esc(ctx.os_description) << "\""
       << ",\"compiler\":\""        << esc(ctx.compiler) << "\""
       << ",\"compiler_flags\":\"" << esc(ctx.compiler_flags) << "\""
       << ",\"cpp_std\":\""         << esc(ctx.cpp_standard) << "\""
       << "}";
    return ss.str();
}

// ─────────────────────────────────────────────────────────────────────────────
// Singleton accessor — collect once, reuse everywhere
// ─────────────────────────────────────────────────────────────────────────────

inline const HardwareContext& get_hardware_context() {
    static HardwareContext ctx = collect_hardware_context();
    return ctx;
}

} // namespace hft::bench
