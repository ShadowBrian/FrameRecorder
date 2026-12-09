// ── FrameRecorder VR Overlay main loop ───────────────────────────────────────
//
// Runs on the Steam Frame headset as a VR overlay. Shows:
//   - Top-left recording indicator (red dot + "REC") when recording
//   - Bottom captions panel with live transcription text
//
// Communicates with the GUI app via a shared state file
// (~/.frame_recorder_state) and stdin/stdout pipe.

#include "overlay_app.h"
#include "platform_compat.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

static constexpr int kTickMs = 33; // ~30 fps overlay updates

// ── Read shared state from the GUI ───────────────────────────────────────────
struct SharedState {
    bool recording = false;
    bool captions = false;
    bool showOverlay = true;
    std::string captionText;
};

static SharedState readSharedState() {
    SharedState s;
    {
        std::ifstream f(std::string(getenv("HOME")) + "/.frame_recorder_state");
        if (f.is_open()) {
            std::string line;
            while (std::getline(f, line)) {
                if (line.rfind("recording=", 0) == 0)
                    s.recording = (line.substr(10) == "1");
                else if (line.rfind("captions=", 0) == 0)
                    s.captions = (line.substr(9) == "1");
                else if (line.rfind("show_overlay=", 0) == 0)
                    s.showOverlay = (line.substr(13) == "1");
            }
        }
    }
    // Read captions text from separate flat file (no key=value format)
    {
        std::ifstream cf(std::string(getenv("HOME")) + "/.frame_recorder_captions");
        if (cf.is_open()) {
            std::ostringstream oss;
            oss << cf.rdbuf();
            s.captionText = oss.str();
        }
    }
    return s;
}

int main() {
    fprintf(stdout, "=== FrameRecorder Overlay ===\n");

    OverlayApp overlay;
    if (!overlay.init()) {
        fprintf(stderr, "Failed to initialize VR overlay. Is SteamVR running?\n");
        return 1;
    }

    SharedState lastState;
    std::string lastCaptionText;
    bool running = true;

    fprintf(stdout, "[Main] Entering event loop...\n");

    while (running) {
        auto frameStart = std::chrono::steady_clock::now();

        // Poll VR events (Quit, etc.)
        if (!overlay.pollEvents()) {
            running = false;
            break;
        }

        // Read shared state from GUI
        SharedState state = readSharedState();

        // Update recording indicator
        if (state.recording != lastState.recording ||
            state.showOverlay != lastState.showOverlay) {
            overlay.setOverlayEnabled(state.showOverlay);
            overlay.setRecording(state.recording);
            fprintf(stdout, "[Main] Recording: %s\n", state.recording ? "ON" : "OFF");
        }

        // Update captions visibility
        if (state.captions != lastState.captions) {
            overlay.setCaptionsVisible(state.captions);
            fprintf(stdout, "[Main] Captions: %s\n", state.captions ? "ON" : "OFF");
        }

        // Update captions text (only when changed to reduce GPU uploads)
        if (state.captionText != lastCaptionText) {
            overlay.setCaptionText(state.captionText);
            lastCaptionText = state.captionText;
        }

        lastState = state;

        // Maintain ~30fps tick rate
        auto frameEnd = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(frameEnd - frameStart).count();
        if (elapsed < kTickMs)
            std::this_thread::sleep_for(std::chrono::milliseconds(kTickMs - elapsed));
    }

    overlay.shutdown();
    fprintf(stdout, "[Main] Overlay exited cleanly.\n");
    return 0;
}
