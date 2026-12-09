#include "recorder.h"
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <csignal>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <filesystem>
#include <sstream>

static std::string shellQuote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

// Read a "key=value" line from the shared state file
static std::string readStateValue(const char* key) {
    std::ifstream f(Recorder::stateFilePath());
    if (!f.is_open()) return {};
    const std::string prefix = std::string(key) + "=";
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind(prefix, 0) == 0) return line.substr(prefix.size());
    }
    return {};
}

static int readStatePid() {
    const std::string raw = readStateValue("pid");
    if (raw.empty()) return -1;
    char* end = nullptr;
    const long pid = std::strtol(raw.c_str(), &end, 10);
    if (end == raw.c_str() || (end && *end != '\0') || pid <= 0) {
        return -1;
    }
    return (int)pid;
}

static bool processExists(pid_t pid) {
    if (pid <= 0) return false;
    return kill(pid, 0) == 0 || errno != ESRCH;
}

static bool isFrameRecorderFfmpegPid(pid_t pid) {
    if (pid <= 0) return false;

    std::ifstream f("/proc/" + std::to_string(pid) + "/cmdline", std::ios::binary);
    if (!f.is_open()) return false;

    std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (raw.empty()) return false;
    for (char& ch : raw) {
        if (ch == '\0') ch = ' ';
    }

    return raw.find("ffmpeg") != std::string::npos &&
           raw.find("/dev/video99") != std::string::npos &&
           raw.find("frame_recording_") != std::string::npos;
}

static int findRunningRecorderPid() {
    const int statePid = readStatePid();
    if (isFrameRecorderFfmpegPid(statePid)) {
        return statePid;
    }

    const std::filesystem::path procDir("/proc");
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(procDir, ec)) {
        if (ec) break;
        if (!entry.is_directory()) continue;

        const std::string name = entry.path().filename().string();
        if (name.empty() ||
            !std::all_of(name.begin(), name.end(),
                         [](unsigned char ch) { return std::isdigit(ch) != 0; })) {
            continue;
        }
        const int pid = std::atoi(name.c_str());

        if (isFrameRecorderFfmpegPid(pid)) {
            return pid;
        }
    }

    return -1;
}

void Recorder::setResolution(int w, int h)  { videoW_ = w; videoH_ = h; saveConfig(); }
void Recorder::setFps(int fps)              { fps_ = fps;                 saveConfig(); }
void Recorder::setEncoderHw(bool hw)        { encoderHw_ = hw;            saveConfig(); }
void Recorder::setCrf(int crf)              { crf_ = crf;                 saveConfig(); }
void Recorder::setKeyframeInterval(int gop) { keyframeInterval_ = gop;    saveConfig(); }
void Recorder::setCpuMode(int mode)         { cpuMode_ = mode;            saveConfig(); }
void Recorder::setMicEnabled(bool on)      { micEnabled_ = on;          saveConfig(); }
void Recorder::setOverlayEnabled(bool on)  { overlayEnabled_ = on;      saveConfig(); }
void Recorder::setDiscordLimitMb(int mb)   { discordLimitMb_ = mb;      saveConfig(); }

static std::string configPath() {
    return std::string(getenv("HOME")) + "/.frame_recorder_config";
}

void Recorder::loadConfig() {
    std::ifstream f(configPath());
    if (!f.is_open()) return;
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("width=", 0) == 0)         videoW_    = std::stoi(line.substr(6));
        else if (line.rfind("height=", 0) == 0)    videoH_  = std::stoi(line.substr(7));
        else if (line.rfind("fps=", 0) == 0)       fps_     = std::stoi(line.substr(4));
        else if (line.rfind("encoder_hw=", 0) == 0) encoderHw_ = (line.substr(11) == "1");
        else if (line.rfind("hw_crashed=", 0) == 0) encoderHwCrashed_ = (line.substr(11) == "1");
        else if (line.rfind("crf=", 0) == 0)       crf_     = std::stoi(line.substr(4));
        else if (line.rfind("keyframe_interval=", 0) == 0) keyframeInterval_ = std::stoi(line.substr(18));
        else if (line.rfind("cpu_mode=", 0) == 0) cpuMode_ = std::stoi(line.substr(9));
        else if (line.rfind("mic_enabled=", 0) == 0) micEnabled_ = (line.substr(12) == "1");
        else if (line.rfind("overlay_enabled=", 0) == 0) overlayEnabled_ = (line.substr(16) == "1");
        else if (line.rfind("discord_limit_mb=", 0) == 0) discordLimitMb_ = std::stoi(line.substr(17));
    }
}

void Recorder::saveConfig() const {
    std::ofstream f(configPath());
    if (f.is_open()) {
        f << "width="             << videoW_    << "\n";
        f << "height="            << videoH_    << "\n";
        f << "fps="               << fps_       << "\n";
        f << "encoder_hw="        << (encoderHw_ ? "1" : "0") << "\n";
        f << "hw_crashed="        << (encoderHwCrashed_ ? "1" : "0") << "\n";
        f << "crf="              << crf_       << "\n";
        f << "keyframe_interval=" << keyframeInterval_ << "\n";
        f << "cpu_mode="         << cpuMode_  << "\n";
        f << "mic_enabled="     << (micEnabled_ ? "1" : "0") << "\n";
        f << "overlay_enabled=" << (overlayEnabled_ ? "1" : "0") << "\n";
        f << "discord_limit_mb=" << discordLimitMb_ << "\n";
    }
}

Recorder::Recorder() {
    outDir_ = std::string(getenv("HOME")) + "/video_captures";
    loadConfig();
}

Recorder::~Recorder() {
    std::string ignored;
    if (proc_.owned && isRecording()) stop(ignored);
}

std::string Recorder::stateFilePath() {
    return std::string(getenv("HOME")) + "/.frame_recorder_state";
}

void Recorder::updateStateFile(bool recording, bool captions) {
    std::ofstream f(stateFilePath());
    if (f.is_open()) {
        f << "recording=" << (recording ? "1" : "0") << "\n";
        f << "captions=" << (captions ? "1" : "0") << "\n";
        f << "show_overlay=" << (overlayEnabled_ ? "1" : "0") << "\n";
        f << "pid=" << (recording && proc_.valid() ? proc_.pid : -1) << "\n";
        f << "file=" << (recording ? currentFile_ : std::string()) << "\n";
    }
}

bool Recorder::start(std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (isRecording()) {
        error = "Already recording.";
        return false;
    }

    // Create output directory
    std::string mkdirCmd = "mkdir -p " + shellQuote(outDir_);
    std::system(mkdirCmd.c_str());

    // Generate filename with timestamp
    time_t now = time(nullptr);
    char tsBuf[64];
    strftime(tsBuf, sizeof(tsBuf), "%Y-%m-%d-%H-%M-%S", localtime(&now));
    std::string outFile = outDir_ + "/frame_recording_" + tsBuf + ".mkv";

    // ffmpeg command: configurable resolution/FPS, HW or SW encoder + pulse audio
    bool useHw = encoderHw_ && !encoderHwCrashed_;
    bool needsScale = (videoW_ != 1920 || videoH_ != 1080);

    // ── CPU affinity: keep ffmpeg off cores the game needs ────────
    // Snapdragon 8 Gen 3: cores 0-3 = prime+performance (game),
    // cores 4-7 = balanced+efficiency (free for recording)
    const char* tasksetArg;
    int encoderThreads;
    if (cpuMode_ == 0) {
        tasksetArg = "taskset -c 4-7 nice -n -10";
        encoderThreads = 3;
    } else {
        tasksetArg = "taskset -c 0-7 nice -n -5";
        encoderThreads = 4;
    }

    const int videoQueueSize = 32;
    const int audioQueueSize = 128;

    std::ostringstream cmd;
    cmd << "exec " << tasksetArg << " ffmpeg "
        // ── Live capture: keep buffering short and timestamp from arrival time ──
        << "-fflags +genpts+igndts+nobuffer "
        << "-f v4l2 -video_size 1920x1080 -framerate " << fps_
        << " -thread_queue_size " << videoQueueSize
        << " -use_wallclock_as_timestamps 1 -i /dev/video99 "
        // ── Audio inputs ──────────────────────────────────────────
        // Speaker sink resolved dynamically so a changed device name
        // (e.g. after an OS update) doesn't break recording.
        << "-f pulse -thread_queue_size " << audioQueueSize
        << " -i \"$(pactl get-default-sink).monitor\" ";
    if (micEnabled_) {
        cmd << "-f pulse -thread_queue_size " << audioQueueSize
            << " -i \"$(pactl get-default-source)\" ";
    }
    // ── Filter graph ──────────────────────────────────────────
    if (needsScale) {
        cmd << "-filter_complex '[0:v]scale=" << videoW_ << ":" << videoH_
            << ":flags=fast_bilinear,setpts=PTS-STARTPTS,fps=" << fps_
            << ":round=down,format=yuv420p[v];";
        if (micEnabled_) {
            cmd << "[1:a][2:a]amix=inputs=2:duration=longest:dropout_transition=0:normalize=0,"
                << "aresample=async=1:min_hard_comp=0.050:first_pts=0[a]' "
                << "-map '[v]' -map '[a]' ";
        } else {
            cmd << "[1:a]aresample=async=1:min_hard_comp=0.050:first_pts=0[a]' "
                << "-map '[v]' -map '[a]' ";
        }
    } else {
        cmd << "-filter_complex '[0:v]setpts=PTS-STARTPTS,fps=" << fps_
            << ":round=down,format=yuv420p[v];";
        if (micEnabled_) {
            cmd << "[1:a][2:a]amix=inputs=2:duration=longest:dropout_transition=0:normalize=0,"
                << "aresample=async=1:min_hard_comp=0.050:first_pts=0[a]' "
                << "-map '[v]' -map '[a]' ";
        } else {
            cmd << "[1:a]aresample=async=1:min_hard_comp=0.050:first_pts=0[a]' "
                << "-map '[v]' -map '[a]' ";
        }
    }
    // ── Video encoder ────────────────────────────────────────────
    if (useHw) {
        cmd << "-c:v h264_v4l2m2m ";
    } else {
        cmd << "-c:v libx264 -preset ultrafast -crf " << crf_
            << " -tune zerolatency ";
    }
    // ── Preserve live capture pacing instead of forcing CFR catch-up ─────────
    cmd << "-fps_mode passthrough "
        // ── Keyframe interval (seeking) ───────────────────────────
        << "-g " << keyframeInterval_ << " "
        // ── Audio ────────────────────────────────────────────────
        << "-c:a aac -ar 48000 -b:a 128k "
        // ── Container & threading ────────────────────────────────
        << "-threads " << encoderThreads << " "
        // Never let a stalled/interleaving input abort the whole recording
        << "-max_muxing_queue_size 4096 -max_interleave_delta 0 "
        // ── Crash-safe container ─────────────────────────────────
        // Matroska keeps every cluster self-contained on disk, so a crashed
        // or killed recorder still leaves a playable file. MP4 instead needs
        // its moov index written (and, with +faststart, the whole file
        // rewritten) at stop time — all-or-nothing if that is interrupted.
        // Short clusters + per-packet flushes bound what a hard kill loses.
        << "-cluster_time_limit 1000 -cluster_size_limit 2097152 "
        << "-flush_packets 1 "
        << "-loglevel error -hide_banner "
        << "-y " << shellQuote(outFile);

    platform::Process proc;
    fprintf(stdout, "[Recorder] %s\n", cmd.str().c_str());
    if (!platform::spawnProcess(cmd.str().c_str(), proc)) {
        error = "Failed to spawn ffmpeg recording process.";
        return false;
    }

    currentFile_ = outFile;
    proc_ = proc;
    std::error_code ec;
    std::filesystem::remove(exportStatusFilePath(), ec);
    updateStateFile(true, false);
    fprintf(stdout, "[Recorder] Recording started: %s\n", outFile.c_str());
    return true;
}

bool Recorder::attachToRunning(std::string& status) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (proc_.valid() && isRecording()) {
        status = "Already attached to active recording.";
        return true;
    }

    const int pid = findRunningRecorderPid();
    if (pid <= 0 || !processExists(pid)) {
        proc_ = platform::Process{};
        return false;
    }

    proc_.pid = pid;
    proc_.owned = false;
    currentFile_ = readStateValue("file");
    updateStateFile(true, false);
    status = "Reattached to active recording.";
    fprintf(stdout, "[Recorder] Reattached to recording PID %d\n", pid);
    return true;
}

static std::string remuxLogPath() {
    return std::string(getenv("HOME")) + "/.frame_recorder_remux.log";
}

std::string Recorder::exportStatusFilePath() {
    return std::string(getenv("HOME")) + "/.frame_recorder_export_status";
}

void Recorder::exportMp4Copy() {
    if (currentFile_.empty()) return;
    const std::string mkv = currentFile_;
    currentFile_.clear();

    std::error_code ec;
    if (!std::filesystem::exists(mkv, ec) || std::filesystem::file_size(mkv, ec) == 0) {
        return;
    }

    std::filesystem::path mp4Path(mkv);
    mp4Path.replace_extension(".mp4");
    const std::string mp4 = mp4Path.string();
    const std::string log = remuxLogPath();
    const std::string stFile = exportStatusFilePath();
    {
        std::ofstream sf(stFile);
        if (sf.is_open()) sf << "Writing MP4 copy...";
    }

    // Stream copy — no re-encode, so a multi-GB session costs seconds. The
    // index goes first (+faststart) so the result streams/uploads cleanly.
    // A failed copy is deleted rather than left looking playable; the .mkv
    // master is always kept, so nothing is ever lost by trying.
    std::ostringstream c;
    c << "ffmpeg -v error -y -i " << shellQuote(mkv)
      << " -c copy -movflags +faststart " << shellQuote(mp4)
      << " ; rc=$? ; if [ $rc -ne 0 ]; then rm -f " << shellQuote(mp4)
      << " ; printf 'MP4 export failed (MKV saved)' > " << shellQuote(stFile) << " ; fi"
      << " ; printf '%s rc=%d %s\\n' \"$(date '+%F %T')\" $rc "
      << shellQuote(mp4) << " >> " << shellQuote(log);

    if (discordLimitMb_ > 0) {
        std::filesystem::path dPath = mp4Path.parent_path() /
            (mp4Path.stem().string() + "_discord_" + std::to_string(discordLimitMb_) + "MB.mp4");
        const std::string dmp4 = dPath.string();
        const long long limitBytes = (long long)discordLimitMb_ * 1000LL * 1000LL;
        c << " ; if [ $rc -eq 0 ] && [ -f " << shellQuote(mp4) << " ]; then"
          << " sz=$(stat -c%s " << shellQuote(mp4) << " 2>/dev/null || echo 0);"
          << " if [ \"$sz\" -le " << limitBytes << " ]; then"
          << " printf 'MP4 ready! (already under " << discordLimitMb_ << " MB)' > " << shellQuote(stFile) << ";"
          << " else"
          << " printf 'MP4 ready! Compressing " << discordLimitMb_ << " MB Discord copy...' > " << shellQuote(stFile) << ";"
          << " dur=$(ffprobe -v error -show_entries format=duration -of default=noprint_wrappers=1:nokey=1 "
          << shellQuote(mp4) << " 2>/dev/null);"
          << " if [ -n \"$dur\" ]; then"
          << " read -r v_kbps a_kbps vf <<EOF\n"
          << "$(awk -v mb=" << discordLimitMb_ << " -v d=\"$dur\" 'BEGIN {"
          << " if (d <= 0.1) d = 1;"
          << " tot = int((mb * 950000 * 8) / (d * 1000));"
          << " a = (tot < 400) ? 64 : 96;"
          << " v = tot - a; if (v < 150) v = 150;"
          << " vf = (v < 800) ? \"scale=-2:480\" : ((v < 2000) ? \"scale=-2:720\" : \"null\");"
          << " printf \"%d %d %s\\n\", v, a, vf;"
          << " }')\n"
          << "EOF\n"
          << " vf_arg=\"\"; if [ \"$vf\" != \"null\" ]; then vf_arg=\"-vf $vf\"; fi;"
          << " nice -n 10 ffmpeg -v error -y -i " << shellQuote(mp4)
          << " $vf_arg -c:v libx264 -preset veryfast -b:v ${v_kbps}k -maxrate ${v_kbps}k -bufsize $((v_kbps * 2))k"
          << " -c:a aac -b:a ${a_kbps}k -movflags +faststart " << shellQuote(dmp4) << ";"
          << " drc=$?; if [ $drc -ne 0 ]; then rm -f " << shellQuote(dmp4)
          << " ; printf 'MP4 ready! (Discord compression failed)' > " << shellQuote(stFile)
          << " ; else printf 'MP4 + " << discordLimitMb_ << " MB Discord copy ready!' > " << shellQuote(stFile) << "; fi;"
          << " printf '%s discord_rc=%d %s\\n' \"$(date '+%F %T')\" $drc "
          << shellQuote(dmp4) << " >> " << shellQuote(log) << ";"
          << " else printf 'MP4 ready!' > " << shellQuote(stFile) << "; fi; fi; fi";
    } else {
        c << " ; if [ $rc -eq 0 ]; then printf 'MP4 ready!' > " << shellQuote(stFile) << "; fi";
    }

    fprintf(stdout, "[Recorder] Writing MP4 copy: %s\n", mp4.c_str());
    if (!platform::spawnDetached(c.str().c_str())) {
        fprintf(stderr, "[Recorder] Failed to start MP4 copy of %s\n", mkv.c_str());
    }
}

bool Recorder::stop(std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!isRecording()) {
        error = "Not recording.";
        return false;
    }

    platform::Process proc = proc_;
    proc_ = platform::Process{};

    if (!platform::stopProcess(proc)) {
        error = "Failed to stop ffmpeg process.";
        updateStateFile(false, false);
        return false;
    }

    updateStateFile(false, false);
    exportMp4Copy();
    fprintf(stdout, "[Recorder] Recording stopped.\n");
    return true;
}

bool Recorder::isRecording() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!proc_.valid()) return false;
    // Detect crashed ffmpeg: waitpid WNOHANG returns positive if child exited
#ifdef _WIN32
    DWORD code;
    if (GetExitCodeProcess(proc_.handle, &code) && code != STILL_ACTIVE) {
        proc_ = platform::Process{};
        return false;
    }
#else
    int status;
    if (waitpid(proc_.pid, &status, WNOHANG) > 0) {
        // ffmpeg exited unexpectedly — if on HW encoder, mark it crashed
        if (encoderHw_ && !encoderHwCrashed_) {
            encoderHwCrashed_ = true;
            saveConfig();
            fprintf(stderr, "[Recorder] Hardware encoder crashed — switched to software\n");
        }
        // Recording ended on its own: still give the user their MP4 copy
        exportMp4Copy();
        proc_ = platform::Process{};
        return false;
    }
#endif
    if (!proc_.owned && !processExists(proc_.pid)) {
        proc_ = platform::Process{};
        return false;
    }
    return true;
}
