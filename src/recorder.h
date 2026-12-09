#pragma once

#include "platform_compat.h"
#include <atomic>
#include <mutex>
#include <string>

// ── Manages ffmpeg-based screen + audio recording ─────────────────────────────
// On Steam Frame: captures /dev/video99 (v4l2) for screen + pulse audio.
// Recording state is shared between the overlay (VR) and GUI (desktop) apps
// via an atomic flag file.

class Recorder {
public:
    Recorder();
    ~Recorder();

    // Configuration (persisted to ~/.frame_recorder_config)
    void setResolution(int w, int h);
    void setFps(int fps);
    void setEncoderHw(bool hw);
    void setCrf(int crf);
    void setKeyframeInterval(int gop);
    void setCpuMode(int mode);
    void setMicEnabled(bool on);
    bool micEnabled()      const { return micEnabled_; }
    void setOverlayEnabled(bool on);
    bool overlayEnabled()  const { return overlayEnabled_; }
    void setDiscordLimitMb(int mb);
    int  discordLimitMb()  const { return discordLimitMb_; }
    int  videoWidth()       const { return videoW_; }
    int  videoHeight()      const { return videoH_; }
    int  fps()              const { return fps_; }
    bool encoderHw()        const { return encoderHw_; }
    int  crf()              const { return crf_; }
    int  keyframeInterval() const { return keyframeInterval_; }
    int  cpuMode()          const { return cpuMode_; }
    void loadConfig();
    void saveConfig() const;

    // Start recording to OUTDIR/frame_recording_<timestamp>.mkv
    bool start(std::string& error);
    // Stop the recording process gracefully
    bool stop(std::string& error);
    // Check if currently recording (also detects crashed ffmpeg)
    bool isRecording();
    // Reattach to an already-running FrameRecorder ffmpeg process
    bool attachToRunning(std::string& status);

    // Path to shared state file (used for cross-process communication)
    static std::string stateFilePath();
    // Path to background export status file (MP4 remux / Discord compression)
    static std::string exportStatusFilePath();
    // Update shared state
    void updateStateFile(bool recording, bool captions);

    const std::string& outputDir() const { return outDir_; }

private:
    // Write a detached, stream-copied MP4 alongside the finished .mkv master
    // (no re-encode, so it costs seconds). No-op when nothing was recorded.
    void exportMp4Copy();

    platform::Process proc_;
    std::recursive_mutex mutex_;
    std::string outDir_;
    int videoW_    = 1920;
    int videoH_    = 1080;
    int fps_       = 30;
    bool encoderHw_ = false;
    bool encoderHwCrashed_ = false; // remember if hw encoder segfaulted
    int crf_       = 23;            // CRF quality (lower=better, 15-35)
    int keyframeInterval_ = 60;     // GOP size (frames between keyframes)
    int cpuMode_   = 0;             // 0=game-friendly (cores 4-7), 1=max (0-7)
    bool micEnabled_ = true;        // record microphone audio
    bool overlayEnabled_ = true;    // show VR recording indicator overlay
    int  discordLimitMb_ = 0;       // 0=off, else target MB (20, 50, 100, 200)
    std::string currentFile_;       // output file of the in-progress recording
};
