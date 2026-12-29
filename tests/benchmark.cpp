// Standalone, run after warm-up: benchmark.exe <pid> <seconds>.
// Link pdh + psapi (MinGW also needs -municode). No hooks or page scans.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0a00
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <cstdio>
#include <cwchar>
#include <cstdlib>
#include <map>
#include <vector>

namespace {
constexpr double MiB = 1048576.0;

struct Metric {
    double sum = 0;
    bool available = true;
    void Print(double divisor) const {
        if (available && divisor > 0) std::printf(",%.4f", sum / divisor);
        else std::printf(",NA");
    }
};

struct Totals {
    Metric cpu, processes, threads, handles, commit, workingSet;
    Metric gpu3d, decode, dedicated, shared;
    void Print(unsigned samples, double seconds, DWORD cores) const {
        cpu.Print(seconds * 100000.0); // elapsed 100 ns CPU ticks / wall time * 100
        cpu.Print(seconds * 100000.0 * cores);
        processes.Print(samples);
        threads.Print(samples);
        handles.Print(samples);
        commit.Print(samples * MiB);
        workingSet.Print(samples * MiB);
        gpu3d.Print(samples);
        decode.Print(samples);
        dedicated.Print(samples * MiB);
        shared.Print(samples * MiB);
    }
};

ULONGLONG Ticks(FILETIME time) {
    return (ULONGLONG(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}

struct Process {
    HANDLE handle = nullptr;
    ULONGLONG previous = 0, created = 0;
    Totals* totals = nullptr;
    ~Process() { if (handle) CloseHandle(handle); }

    void Read(bool baseline, DWORD threads) {
        FILETIME start, end, kernel, user;
        Totals& out = *totals;
        if (!handle || !GetProcessTimes(handle, &start, &end, &kernel, &user)) {
            out.cpu.available = false;
        } else {
            created = Ticks(start);
            ULONGLONG cpu = Ticks(kernel) + Ticks(user);
            if (!baseline) out.cpu.sum += double(cpu - previous);
            previous = cpu;
        }
        if (baseline || !threads) return;
        ++out.processes.sum;
        out.threads.sum += threads;
        DWORD count;
        if (handle && GetProcessHandleCount(handle, &count)) out.handles.sum += count;
        else out.handles.available = false;

        // PROCESS_MEMORY_COUNTERS_EX2 is missing from some MinGW SDKs.
        struct Counters {
            PROCESS_MEMORY_COUNTERS_EX ex;
            SIZE_T privateWorkingSet;
            ULONG64 sharedCommit;
        } data{};
        data.privateWorkingSet = SIZE_T(-1);
        auto p = reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&data);
        if (!handle || !GetProcessMemoryInfo(handle, p, sizeof(data))) {
            if (!handle || !GetProcessMemoryInfo(handle, p, sizeof(data.ex)))
                out.commit.available = false;
            out.workingSet.available = false;
        }
        out.commit.sum += double(data.ex.PrivateUsage);
        if (data.privateWorkingSet == SIZE_T(-1)) out.workingSet.available = false;
        else out.workingSet.sum += double(data.privateWorkingSet);
    }
};

struct Tree {
    DWORD root, session = 0, dwmPid = 0;
    Totals app, dwm;
    std::map<DWORD, Process> live;
    explicit Tree(DWORD pid) : root(pid) { ProcessIdToSessionId(pid, &session); }

    // Keep handles until the following sample so exiting children still
    // contribute their final CPU interval. Track surviving orphaned children.
    bool Snapshot(bool baseline) {
        struct Entry { DWORD id, parent, threads; bool compositor; };
        std::vector<Entry> entries;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return false;
        PROCESSENTRY32W e{};
        e.dwSize = sizeof(e);
        DWORD uniqueDwm = 0, count = 0;
        dwmPid = 0;
        if (Process32FirstW(snap, &e)) do {
            if (!_wcsicmp(e.szExeFile, L"dwm.exe")) {
                DWORD sid = 0;
                uniqueDwm = e.th32ProcessID;
                ++count;
                if (ProcessIdToSessionId(uniqueDwm, &sid)) {
                    if (sid == session) dwmPid = uniqueDwm;
                    else uniqueDwm = 0;
                } else if (GetLastError() != ERROR_ACCESS_DENIED) uniqueDwm = 0;
            }
            entries.push_back({e.th32ProcessID, e.th32ParentProcessID, e.cntThreads, false});
        } while (Process32NextW(snap, &e));
        CloseHandle(snap);
        // Protected DWM often denies ProcessIdToSessionId. A single DWM
        // remains unambiguous. Never guess between inaccessible sessions.
        if (!dwmPid && count == 1) dwmPid = uniqueDwm;
        for (auto& entry : entries) entry.compositor = entry.id && entry.id == dwmPid;
        bool added;
        do {
            added = false;
            for (auto& entry : entries) {
                if (!entry.id || live.count(entry.id)) continue;
                auto parent = live.find(entry.parent);
                bool child = parent != live.end() && parent->second.totals == &app;
                if (!entry.compositor && entry.id != root && !child) continue;
                HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.id);
                FILETIME start, end, kernel, user;
                ULONGLONG created = handle && GetProcessTimes(handle, &start, &end, &kernel, &user)
                    ? Ticks(start) : 0;
                // Avoid descendants left by an older owner of a reused PID.
                if (child && created && created < parent->second.created) {
                    if (handle) CloseHandle(handle);
                    entry.id = 0;
                    continue;
                }
                Process& process = live[entry.id];
                process.handle = handle;
                process.created = created;
                process.totals = entry.compositor ? &dwm : &app;
                added = true;
            }
        } while (added);
        bool found = false, hasDwm = false;
        for (auto it = live.begin(); it != live.end();) {
            DWORD threads = 0;
            for (auto& entry : entries)
                if (entry.id == it->first) { threads = entry.threads; break; }
            it->second.Read(baseline, threads);
            if (!threads) { it = live.erase(it); continue; }
            found |= it->first == root;
            hasDwm |= it->second.totals == &dwm;
            ++it;
        }
        if (!hasDwm) {
            dwm.cpu.available = dwm.commit.available = dwm.workingSet.available = false;
            dwm.processes.available = dwm.threads.available = dwm.handles.available = false;
            dwm.gpu3d.available = dwm.decode.available = dwm.shared.available = dwm.dedicated.available = false;
        }
        return found;
    }
};

struct PerformanceCounters {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER engines = nullptr, dedicated = nullptr, shared = nullptr;
    PDH_HCOUNTER dwmPid = nullptr, dwmCpu = nullptr, dwmHandles = nullptr,
                 dwmCommit = nullptr, dwmWs = nullptr;
    Metric cpu, handles, commit, ws;
    std::vector<PDH_FMT_COUNTERVALUE_ITEM_W> buffer;

    PerformanceCounters() {
        if (PdhOpenQueryW(nullptr, 0, &query)) return;
        PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &engines);
        PdhAddEnglishCounterW(query, L"\\GPU Process Memory(*)\\Dedicated Usage", 0, &dedicated);
        PdhAddEnglishCounterW(query, L"\\GPU Process Memory(*)\\Shared Usage", 0, &shared);
        PdhAddEnglishCounterW(query, L"\\Process(dwm)\\ID Process", 0, &dwmPid);
        PdhAddEnglishCounterW(query, L"\\Process(dwm)\\% Processor Time", 0, &dwmCpu);
        PdhAddEnglishCounterW(query, L"\\Process(dwm)\\Handle Count", 0, &dwmHandles);
        PdhAddEnglishCounterW(query, L"\\Process(dwm)\\Private Bytes", 0, &dwmCommit);
        PdhAddEnglishCounterW(query, L"\\Process(dwm)\\Working Set - Private", 0, &dwmWs);
        PdhCollectQueryData(query);
    }
    ~PerformanceCounters() { if (query) PdhCloseQuery(query); }

    static void ReadProcess(PDH_HCOUNTER counter, Metric& metric) {
        PDH_FMT_COUNTERVALUE value{};
        if (!counter || PdhGetFormattedCounterValue(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
                                                     nullptr, &value) ||
            (value.CStatus != PDH_CSTATUS_VALID_DATA && value.CStatus != PDH_CSTATUS_NEW_DATA))
            metric.available = false;
        else metric.sum += value.doubleValue;
    }

    void ApplyDwmFallback(Totals& dwm, double wall, DWORD samples) {
        if (!dwm.cpu.available && cpu.available)
            dwm.cpu = { cpu.sum / samples * wall * 100000, true };
        if (!dwm.handles.available) dwm.handles = handles;
        if (!dwm.commit.available) dwm.commit = commit;
        if (!dwm.workingSet.available) dwm.workingSet = ws;
    }

    // Numbers are sums across all matching processes and physical engines.
    // A multi-GPU workload can therefore exceed 100% for one engine type.
    void Read(Tree& tree, PDH_HCOUNTER counter, Metric Totals::*field) {
        DWORD bytes = 0, count = 0;
        constexpr DWORD format = PDH_FMT_DOUBLE | PDH_FMT_NOCAP100;
        bool valid = false, decode = false;
        if (counter && PdhGetFormattedCounterArrayW(counter, format, &bytes, &count, nullptr) ==
                           static_cast<PDH_STATUS>(PDH_MORE_DATA)) {
            buffer.resize(bytes / sizeof(buffer.front()) + 1);
            if (!PdhGetFormattedCounterArrayW(counter, format, &bytes, &count, buffer.data())) {
                for (DWORD i = 0; i < count; ++i) {
                    const auto& item = buffer[i];
                    if (item.FmtValue.CStatus != PDH_CSTATUS_VALID_DATA &&
                        item.FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
                    const wchar_t* name = item.szName;
                    if (!name || wcsncmp(name, L"pid_", 4)) continue;
                    auto metric = field;
                    if (field == &Totals::gpu3d) {
                        if (wcsstr(name, L"_engtype_VideoDecode")) {
                            metric = &Totals::decode;
                            decode = true;
                        } else if (!wcsstr(name, L"_engtype_3D")) continue;
                    }
                    if (metric == field) valid = true;
                    DWORD pid = wcstoul(name + 4, nullptr, 10);
                    auto it = tree.live.find(pid);
                    if (it != tree.live.end())
                        (it->second.totals->*metric).sum += item.FmtValue.doubleValue;
                }
            }
        }
        if (!valid) (tree.app.*field).available = (tree.dwm.*field).available = false;
        if (field == &Totals::gpu3d && !decode)
            tree.app.decode.available = tree.dwm.decode.available = false;
    }

    void Collect(Tree& tree) {
        bool ok = query && !PdhCollectQueryData(query);
        Read(tree, ok ? engines : nullptr, &Totals::gpu3d);
        Read(tree, ok ? dedicated : nullptr, &Totals::dedicated);
        Read(tree, ok ? shared : nullptr, &Totals::shared);
        // Protected system processes commonly refuse OpenProcess. Only use
        // the alternate process counters if their instance PID is a match.
        Metric pid;
        ReadProcess(ok ? dwmPid : nullptr, pid);
        if (!pid.available || !tree.dwmPid || pid.sum != tree.dwmPid) {
            cpu.available = handles.available = commit.available = ws.available = false;
            return;
        }
        ReadProcess(dwmCpu, cpu);
        ReadProcess(dwmHandles, handles);
        ReadProcess(dwmCommit, commit);
        ReadProcess(dwmWs, ws);
    }
};

DWORD Positive(const wchar_t* arg) {
    wchar_t* end;
    unsigned long value = wcstoul(arg, &end, 10);
    return *arg >= L'0' && *arg <= L'9' && !*end && value < MAXDWORD ? value : 0;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    DWORD pid = argc == 3 ? Positive(argv[1]) : 0;
    DWORD seconds = argc == 3 ? Positive(argv[2]) : 0;
    if (!pid || !seconds || seconds > 86400) {
        std::fprintf(stderr, "Usage: benchmark <PID> <seconds (1..86400)>\n");
        return 2;
    }
    Tree tree(pid);
    PerformanceCounters counters;
    if (!tree.Snapshot(true)) {
        std::fprintf(stderr, "Cannot find PID %lu in the process snapshot\n", pid);
        return 3;
    }
    LARGE_INTEGER start, end, frequency;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    for (DWORD i = 1; i <= seconds; ++i) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        LONGLONG left = start.QuadPart + frequency.QuadPart * i - now.QuadPart;
        if (left > 0) Sleep(DWORD(left * 1000 / frequency.QuadPart));
        if (!tree.Snapshot(false)) {
            std::fprintf(stderr, "Target exited or process snapshot failed at second %lu\n", i);
            return 4;
        }
        QueryPerformanceCounter(&end);
        counters.Collect(tree);
    }
    double wall = double(end.QuadPart - start.QuadPart) / double(frequency.QuadPart);
    counters.ApplyDwmFallback(tree.dwm, wall, seconds);
    DWORD cores = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    std::puts("pid,seconds,logical_cpus,cpu_one_core_pct,cpu_machine_pct,processes,threads,handles,"
              "private_commit_mib,private_ws_mib,gpu_3d_pct,gpu_video_decode_pct,gpu_dedicated_mib,gpu_shared_mib,"
              "dwm_cpu_one_core_pct,dwm_cpu_machine_pct,dwm_processes,dwm_threads,dwm_handles,"
              "dwm_private_commit_mib,dwm_private_ws_mib,dwm_gpu_3d_pct,dwm_gpu_video_decode_pct,"
              "dwm_gpu_dedicated_mib,dwm_gpu_shared_mib");
    std::printf("%lu,%.4f,%lu", pid, wall, cores);
    tree.app.Print(seconds, wall, cores);
    tree.dwm.Print(seconds, wall, cores);
    std::puts("");
    return 0;
}
