#pragma once

// Platform abstraction — Linux / SteamOS ARM64

#include <cstdio>
#include <csignal>
#include <filesystem>
#include <string>
#include <vector>
#include <sys/wait.h>
#include <unistd.h>

namespace platform {

struct Process {
    pid_t pid = -1;
    bool owned = false;
    bool valid() const { return pid > 0; }
};

inline bool spawnProcess(const char* shellCmd, Process& proc) {
    const pid_t child = fork();
    if (child < 0) return false;
    if (child == 0) {
        setpgid(0, 0);
        execl("/bin/sh", "sh", "-c", shellCmd, (char*)nullptr);
        _exit(127);
    }
    proc.pid = child;
    proc.owned = true;
    return true;
}

inline bool stopProcess(Process& proc) {
    if (!proc.valid()) return false;
    const pid_t pid = proc.pid;
    const bool owned = proc.owned;
    proc.pid = -1;
    proc.owned = false;
    kill(pid, SIGINT);
    if (!owned) {
        for (int i = 0; i < 30; ++i) {
            if (kill(pid, 0) != 0) return true;
            usleep(100 * 1000);
        }
        kill(pid, SIGKILL);
        for (int i = 0; i < 10; ++i) {
            if (kill(pid, 0) != 0) return true;
            usleep(100 * 1000);
        }
        return kill(pid, 0) != 0;
    }
    int status = 0;
    for (int i = 0; i < 30; ++i) {
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) return true;
        if (w < 0) return false;
        usleep(100 * 1000);
    }
    kill(pid, SIGKILL);
    waitpid(pid, &status, 0);
    return true;
}

// Run a shell command that outlives this process (double fork + setsid), so
// long jobs like a post-recording remux survive the GUI exiting. The
// intermediate child is reaped immediately: no zombies.
inline bool spawnDetached(const char* shellCmd) {
    const pid_t child = fork();
    if (child < 0) return false;
    if (child == 0) {
        setsid();
        if (fork() != 0) _exit(0);
        execl("/bin/sh", "sh", "-c", shellCmd, (char*)nullptr);
        _exit(127);
    }
    int status = 0;
    waitpid(child, &status, 0);
    return true;
}

inline void sleepMs(int ms)  { usleep(ms * 1000); }
inline void sleepUs(int us)  { usleep(us); }

inline std::filesystem::path getExePath() {
    std::vector<char> buf(1024, '\0');
    const ssize_t len = readlink("/proc/self/exe", buf.data(), buf.size() - 1);
    if (len <= 0) return {};
    buf[(size_t)len] = '\0';
    return std::filesystem::path(buf.data());
}

inline std::filesystem::path getTempDir() {
    return std::filesystem::temp_directory_path();
}

inline int getPid() { return (int)getpid(); }

inline FILE* popenCmd(const char* cmd, const char* mode) { return ::popen(cmd, mode); }
inline int   pcloseCmd(FILE* f)                         { return ::pclose(f); }

namespace detail {
    inline volatile bool gQuitFlag = false;
    inline void posixHandler(int) { gQuitFlag = true; }
}
inline void setQuitHandler() {
    signal(SIGINT,  detail::posixHandler);
    signal(SIGTERM, detail::posixHandler);
}
inline bool pollQuit() { return detail::gQuitFlag; }

inline bool removeFile(const std::filesystem::path& p) {
    std::error_code ec;
    return std::filesystem::remove(p, ec);
}

inline bool killProcessByPid(int pid) {
    if (pid <= 0) return false;
    return kill(-(pid_t)pid, SIGTERM) == 0;
}

} // namespace platform

#include <atomic>
struct AtomicFlag {
    std::atomic<bool> flag{false};
    void set()   { flag.store(true, std::memory_order_release); }
    void clear() { flag.store(false, std::memory_order_release); }
    bool test()  { return flag.load(std::memory_order_acquire); }
};
