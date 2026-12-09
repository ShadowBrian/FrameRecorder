#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

// ── OpenVR overlay app for Frame Recorder ─────────────────────────────────────
// Runs as VRApplication_Overlay, floating over any VR content.
// Shows:
//   - Top-left: Red recording indicator dot + "REC" text while recording
//   - Bottom: Live captions panel with scrolling text (when captions enabled)

class OverlayApp {
public:
    static constexpr int CAPTION_W = 1024;
    static constexpr int CAPTION_H = 288;
    static constexpr int INDICATOR_W = 128;
    static constexpr int INDICATOR_H = 48;

    bool init();
    void shutdown();

    // Poll VR events. Returns false if we should quit.
    bool pollEvents();

    // Update the recording indicator (show/hide red dot + "REC")
    void setRecording(bool recording);

    // Enable/disable the overlay indicator entirely (user pref)
    void setOverlayEnabled(bool enabled);

    // Update the captions text (appends to bottom, scrolls up when full)
    void setCaptionText(const std::string& text);
    void appendCaptionText(const std::string& text);

    // Show/hide captions panel
    void setCaptionsVisible(bool visible);

private:
    // ── Recording indicator overlay (top-left of HMD) ──────────────────────
    uint64_t indicatorHandle_ = 0;
    std::vector<uint8_t> indicatorPixels_;
    bool indicatorDirty_ = false;
    bool isRecording_ = false;
    bool overlayEnabled_ = true;

    // ── Captions overlay (bottom-center of HMD) ────────────────────────────
    uint64_t captionHandle_ = 0;
    std::vector<uint8_t> captionPixels_;
    bool captionDirty_ = false;
    bool captionsVisible_ = false;
    std::string captionText_;
    std::vector<std::string> captionLines_; // scrolling buffer

    // ── Font ───────────────────────────────────────────────────────────────
    std::vector<uint8_t> fontData_;
    bool fontLoaded_ = false;

    std::mutex textMutex_;

    // ── Internal helpers ───────────────────────────────────────────────────
    bool loadFont();
    void renderIndicator();
    void renderCaptions();
    void uploadIndicator();
    void uploadCaptions();
};
