// ── FrameRecorder Linux GUI — X11 control panel ──────────────────────────────
//
// A simple X11 window with:
//   - [Start Recording] / [Stop Recording] button
//   - Live captions toggle checkbox
//   - Status display
//   - Recording time counter
//
// Communicates with the overlay app via ~/.frame_recorder_state shared file
// and pipes caption text over stdout to the overlay process.

#include "recorder.h"
#include "platform_compat.h"

#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

// ── Forward declarations ─────────────────────────────────────────────────────

namespace {

constexpr int kWinW    = 680;
constexpr int kWinH    = 876;
constexpr int kFontH   = 19;
constexpr int kPadX    = 22;
constexpr int kBtnW    = 260;
constexpr int kBtnH    = 50;
constexpr int kCheckBox = 22;
constexpr int kOptionH  = 22;
constexpr int kLabelGap = 10;

// ── Parakeet captions pipe ───────────────────────────────────────────────────
struct CaptionsState {
    std::atomic<bool> enabled{false};
    platform::Process proc;
    std::mutex textMutex;
    std::string captionText;
};

// ── X11 helpers ──────────────────────────────────────────────────────────────
void XDrawS(Display* d, Window w, GC g, int x, int y, const char* s) {
    XDrawString(d, w, g, x, y, s, (int)strlen(s));
}

void XFillR(Display* d, Window w, GC g, int x, int y, int w_, int h) {
    XFillRectangle(d, w, g, x, y, (unsigned)w_, (unsigned)h);
}

void XDrawR(Display* d, Window w, GC g, int x, int y, int w_, int h) {
    XDrawRectangle(d, w, g, x, y, (unsigned)w_, (unsigned)h);
}

unsigned long allocHex(Display* d, Colormap cm, const char* hex) {
    int r, g, b;
    sscanf(hex + 1, "%2x%2x%2x", &r, &g, &b);
    XColor xc{};
    xc.red = (unsigned short)(r * 257);
    xc.green = (unsigned short)(g * 257);
    xc.blue  = (unsigned short)(b * 257);
    XAllocColor(d, cm, &xc);
    return xc.pixel;
}

std::string shellQuote(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    out += "'";
    return out;
}

} // namespace

// ── Main GUI ─────────────────────────────────────────────────────────────────

int main() {
    // ── Init X11 ───────────────────────────────────────────────────────────
    Display* dpy = XOpenDisplay(":0");
    if (!dpy) {
        fprintf(stderr, "[GUI] XOpenDisplay(:0) failed. Is DISPLAY set?\n");
        return 1;
    }

    int scr = DefaultScreen(dpy);
    Window root = RootWindow(dpy, scr);
    Colormap cm = DefaultColormap(dpy, scr);

    auto cBg      = allocHex(dpy, cm, "#1a1a2e");
    auto cPanel   = allocHex(dpy, cm, "#16213e");
    auto cTxt     = allocHex(dpy, cm, "#e0e0e0");
    auto cAcc     = allocHex(dpy, cm, "#e94560");  // red accent
    auto cGrn     = allocHex(dpy, cm, "#10b981");  // green for start
    auto cRed     = allocHex(dpy, cm, "#ef4444");  // red for stop
    auto cChk     = allocHex(dpy, cm, "#3b82f6");  // blue for captions toggle

    Window win = XCreateSimpleWindow(dpy, root, 100, 100, kWinW, kWinH, 1, cAcc, cBg);
    XStoreName(dpy, win, "Frame Recorder");
    XSelectInput(dpy, win, ExposureMask | ButtonPressMask | StructureNotifyMask);

    // Handle window close button via WM_DELETE_WINDOW
    Atom wmDeleteMessage = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &wmDeleteMessage, 1);

    XGCValues gv{};
    GC gcT = XCreateGC(dpy, win, 0, &gv);  // text
    GC gcB = XCreateGC(dpy, win, 0, &gv);  // background
    GC gcG = XCreateGC(dpy, win, 0, &gv);  // green (start)
    GC gcR = XCreateGC(dpy, win, 0, &gv);  // red (stop/recording)
    GC gcC = XCreateGC(dpy, win, 0, &gv);  // checkbox blue
    GC gcP = XCreateGC(dpy, win, 0, &gv);  // panel
    GC gcA = XCreateGC(dpy, win, 0, &gv);  // accent

    XSetForeground(dpy, gcT, cTxt);
    XSetForeground(dpy, gcB, cBg);
    XSetForeground(dpy, gcG, cGrn);
    XSetForeground(dpy, gcR, cRed);
    XSetForeground(dpy, gcC, cChk);
    XSetForeground(dpy, gcP, cPanel);
    XSetForeground(dpy, gcA, cAcc);

    Font font = XLoadFont(dpy, "-*-*-medium-r-*-*-19-*-*-*-*-*-*-*");
    if (font) {
        XSetFont(dpy, gcT, font);
        XSetFont(dpy, gcG, font);
        XSetFont(dpy, gcR, font);
    }

    XMapWindow(dpy, win);

    // ── State ──────────────────────────────────────────────────────────────
    Recorder recorder;
    CaptionsState captions;
    // Check if the ASR model exists (hide captions option if not)
    std::string modelPath = std::string(getenv("HOME")) + "/FrameRecorder/models/parakeet-120m-f16.gguf";
    bool showCaptionsOption = std::filesystem::exists(modelPath);
    std::string statusText = "Ready";
    bool dirty = true;
    auto recStartTime = std::chrono::steady_clock::now();
    bool showRecordingTimer = false;

    // ── Layout constants ───────────────────────────────────────────────────
    const int btnX = (kWinW - kBtnW) / 2;
    const int btnY = 120;
    const int settingsY = 188;
    const int fpsY      = settingsY + 56;
    const int encoderY  = fpsY + 56;
    const int crfY      = encoderY + 56;
    const int keyY      = crfY + 56;
    const int cpuY      = keyY + 56;
    const int discordY  = cpuY + 56;
    const int micY      = discordY + 60;
    const int overlayY  = micY + 48;
    const int captY     = overlayY + 50;
    const int captLX     = kPadX + kCheckBox + 12;
    const int statusY    = captY + 56;
    const int captionsTextY = statusY + 26;
    std::string captionDisplay = "";

    std::string attachStatus;
    if (recorder.attachToRunning(attachStatus)) {
        statusText = attachStatus;
    }

    // Resolution options (clickable)
    struct { int w; int h; const char* label; int x; } resOpts[] = {
        {1920, 1080, "1080p", 0},
        {1280,  720, "720p",  0},
    };
    const int resOptCount = 2;
    for (int i = 0; i < resOptCount; i++)
        resOpts[i].x = kPadX + i * 100;

    // FPS options (clickable)
    struct { int fps; const char* label; int x; } fpsOpts[] = {
        {60, "60 fps", 0},
        {30, "30 fps", 0},
        {24, "24 fps", 0},
        {20, "20 fps", 0},
    };
    const int fpsOptCount = 4;
    const int fpsRowX = kPadX;
    for (int i = 0; i < fpsOptCount; i++)
        fpsOpts[i].x = fpsRowX + i * 100;

    // CRF / Quality options (clickable — lower = better quality)
    struct { int crf; const char* label; int x; } crfOpts[] = {
        {18, "High",  0},
        {23, "Mid",   0},
        {28, "Low",   0},
        {32, "Min",   0},
    };
    const int crfOptCount = 4;
    for (int i = 0; i < crfOptCount; i++)
        crfOpts[i].x = kPadX + i * 100;

    // Keyframe interval options (clickable)
    struct { int gop; const char* label; int x; } keyOpts[] = {
        {30,  "1s", 0},
        {60,  "2s", 0},
        {120, "4s", 0},
    };
    const int keyOptCount = 3;
    for (int i = 0; i < keyOptCount; i++)
        keyOpts[i].x = kPadX + i * 100;

    // CPU affinity options (clickable)
    struct { int mode; const char* label; int x; } cpuOpts[] = {
        {0, "Game-friendly",  0},
        {1, "Maximum",        0},
    };
    const int cpuOptCount = 2;
    for (int i = 0; i < cpuOptCount; i++)
        cpuOpts[i].x = kPadX + i * 168;

    // Discord export size limit options (clickable — 0 = off)
    struct { int mb; const char* label; int x; } discordOpts[] = {
        {  0, "Off",    0},
        { 20, "20 MB",  0},
        { 50, "50 MB",  0},
        {100, "100 MB", 0},
        {200, "200 MB", 0},
    };
    const int discordOptCount = 5;
    for (int i = 0; i < discordOptCount; i++)
        discordOpts[i].x = kPadX + i * 84;

    // ── Redraw function ────────────────────────────────────────────────────
    auto redraw = [&]() {
        XClearWindow(dpy, win);

        // Title
        XSetForeground(dpy, gcA, cAcc);
        XDrawS(dpy, win, gcA, kPadX, 34, "Frame Recorder");
        XSetForeground(dpy, gcT, cTxt);
        XDrawS(dpy, win, gcT, kPadX, 58, "Steam Frame screen + audio recorder");

        // Recording button
        if (recorder.isRecording()) {
            XFillR(dpy, win, gcR, btnX, btnY, kBtnW, kBtnH);
            XSetForeground(dpy, gcT, cBg);
            XDrawS(dpy, win, gcT, btnX + 62, btnY + 32, "Stop Recording");
            XSetForeground(dpy, gcT, cTxt);
        } else {
            XFillR(dpy, win, gcG, btnX, btnY, kBtnW, kBtnH);
            XSetForeground(dpy, gcT, cBg);
            XDrawS(dpy, win, gcT, btnX + 60, btnY + 32, "Start Recording");
            XSetForeground(dpy, gcT, cTxt);
        }

        // Recording time
        if (recorder.isRecording()) {
            char tbuf[64];
            if (showRecordingTimer) {
                auto now = std::chrono::steady_clock::now();
                auto secs = std::chrono::duration_cast<std::chrono::seconds>(now - recStartTime).count();
                snprintf(tbuf, sizeof(tbuf), "Recording: %02ld:%02ld:%02ld",
                         secs/3600, (secs%3600)/60, secs%60);
            } else {
                snprintf(tbuf, sizeof(tbuf), "Recording: active (reattached)");
            }
            XDrawS(dpy, win, gcR, kPadX, btnY - 6, tbuf);
        }

        // ── Resolution row ────────────────────────────────────────────
        XSetForeground(dpy, gcT, cTxt);
        XDrawS(dpy, win, gcT, kPadX, settingsY, "Resolution:");
        for (int i = 0; i < resOptCount; i++) {
            bool sel = (recorder.videoWidth() == resOpts[i].w &&
                        recorder.videoHeight() == resOpts[i].h);
            if (sel) { XSetForeground(dpy, gcA, cAcc); XFillR(dpy, win, gcA, resOpts[i].x - 2, settingsY + kLabelGap, 72, kOptionH); }
            else { XSetForeground(dpy, gcT, cTxt); XDrawR(dpy, win, gcT, resOpts[i].x - 2, settingsY + kLabelGap, 72, kOptionH); }
            XSetForeground(dpy, gcT, sel ? cBg : cTxt);
            XDrawS(dpy, win, gcT, resOpts[i].x + 4, settingsY + kLabelGap + 17, resOpts[i].label);
        }

        // ── FPS row ────────────────────────────────────────────────────
        XSetForeground(dpy, gcT, cTxt);
        XDrawS(dpy, win, gcT, kPadX, fpsY, "FPS:");
        for (int i = 0; i < fpsOptCount; i++) {
            bool sel = (recorder.fps() == fpsOpts[i].fps);
            if (sel) { XSetForeground(dpy, gcA, cAcc); XFillR(dpy, win, gcA, fpsOpts[i].x - 2, fpsY + kLabelGap, 72, kOptionH); }
            else { XSetForeground(dpy, gcT, cTxt); XDrawR(dpy, win, gcT, fpsOpts[i].x - 2, fpsY + kLabelGap, 72, kOptionH); }
            XSetForeground(dpy, gcT, sel ? cBg : cTxt);
            XDrawS(dpy, win, gcT, fpsOpts[i].x + 4, fpsY + kLabelGap + 17, fpsOpts[i].label);
        }

        // ── Encoder row ─────────────────────────────────────────────────
        XSetForeground(dpy, gcT, cTxt);
        XDrawS(dpy, win, gcT, kPadX, encoderY, "Encoder:");
        for (int i = 0; i < 2; i++) {
            bool sel = (i == 0) ? !recorder.encoderHw() : recorder.encoderHw();
            int ex = kPadX + i * 168;
            const char* label = (i == 0) ? "Software (x264)" : "Hardware (V4L2)";
            if (sel) { XSetForeground(dpy, gcA, cAcc); XFillR(dpy, win, gcA, ex - 2, encoderY + kLabelGap, 155, kOptionH); }
            else { XSetForeground(dpy, gcT, cTxt); XDrawR(dpy, win, gcT, ex - 2, encoderY + kLabelGap, 155, kOptionH); }
            XSetForeground(dpy, gcT, sel ? cBg : cTxt);
            XDrawS(dpy, win, gcT, ex + 6, encoderY + kLabelGap + 17, label);
        }

        // ── Quality/CRF row ──────────────────────────────────────────
        XSetForeground(dpy, gcT, cTxt);
        XDrawS(dpy, win, gcT, kPadX, crfY, "Quality:");
        for (int i = 0; i < crfOptCount; i++) {
            bool sel = (recorder.crf() == crfOpts[i].crf);
            if (sel) { XSetForeground(dpy, gcA, cAcc); XFillR(dpy, win, gcA, crfOpts[i].x - 2, crfY + kLabelGap, 66, kOptionH); }
            else { XSetForeground(dpy, gcT, cTxt); XDrawR(dpy, win, gcT, crfOpts[i].x - 2, crfY + kLabelGap, 66, kOptionH); }
            XSetForeground(dpy, gcT, sel ? cBg : cTxt);
            XDrawS(dpy, win, gcT, crfOpts[i].x + 4, crfY + kLabelGap + 17, crfOpts[i].label);
        }

        // ── Keyframe interval row ────────────────────────────────────
        XSetForeground(dpy, gcT, cTxt);
        XDrawS(dpy, win, gcT, kPadX, keyY, "Keyframes:");
        for (int i = 0; i < keyOptCount; i++) {
            bool sel = (recorder.keyframeInterval() == keyOpts[i].gop);
            if (sel) { XSetForeground(dpy, gcA, cAcc); XFillR(dpy, win, gcA, keyOpts[i].x - 2, keyY + kLabelGap, 66, kOptionH); }
            else { XSetForeground(dpy, gcT, cTxt); XDrawR(dpy, win, gcT, keyOpts[i].x - 2, keyY + kLabelGap, 66, kOptionH); }
            XSetForeground(dpy, gcT, sel ? cBg : cTxt);
            XDrawS(dpy, win, gcT, keyOpts[i].x + 4, keyY + kLabelGap + 17, keyOpts[i].label);
        }

        // ── CPU affinity row ────────────────────────────────────────
        XSetForeground(dpy, gcT, cTxt);
        XDrawS(dpy, win, gcT, kPadX, cpuY, "CPU:");
        for (int i = 0; i < cpuOptCount; i++) {
            bool sel = (recorder.cpuMode() == cpuOpts[i].mode);
            if (sel) { XSetForeground(dpy, gcA, cAcc); XFillR(dpy, win, gcA, cpuOpts[i].x - 2, cpuY + kLabelGap, 155, kOptionH); }
            else { XSetForeground(dpy, gcT, cTxt); XDrawR(dpy, win, gcT, cpuOpts[i].x - 2, cpuY + kLabelGap, 155, kOptionH); }
            XSetForeground(dpy, gcT, sel ? cBg : cTxt);
            XDrawS(dpy, win, gcT, cpuOpts[i].x + 6, cpuY + kLabelGap + 17, cpuOpts[i].label);
        }

        // ── Discord export row ──────────────────────────────────────
        XSetForeground(dpy, gcT, cTxt);
        XDrawS(dpy, win, gcT, kPadX, discordY, "Discord Export (auto-compress copy if over cap):");
        for (int i = 0; i < discordOptCount; i++) {
            bool sel = (recorder.discordLimitMb() == discordOpts[i].mb);
            if (sel) { XSetForeground(dpy, gcA, cAcc); XFillR(dpy, win, gcA, discordOpts[i].x - 2, discordY + kLabelGap, 76, kOptionH); }
            else { XSetForeground(dpy, gcT, cTxt); XDrawR(dpy, win, gcT, discordOpts[i].x - 2, discordY + kLabelGap, 76, kOptionH); }
            XSetForeground(dpy, gcT, sel ? cBg : cTxt);
            XDrawS(dpy, win, gcT, discordOpts[i].x + 4, discordY + kLabelGap + 17, discordOpts[i].label);
        }

        // ── Microphone checkbox ──────────────────────────────────
        {
            int mxD = kPadX, myD = micY;
            XSetForeground(dpy, gcT, cTxt);
            XDrawS(dpy, win, gcT, mxD, micY - kLabelGap, "Audio:");
            XDrawR(dpy, win, (recorder.micEnabled() ? gcC : gcT), mxD, myD, kCheckBox, kCheckBox);
            if (recorder.micEnabled()) {
                XFillR(dpy, win, gcC, mxD+4, myD+4, kCheckBox-8, kCheckBox-8);
            }
            XSetForeground(dpy, gcT, cTxt);
            XDrawS(dpy, win, gcT, mxD + kCheckBox + 12, myD + kFontH - 3, "Microphone");
        }

        // ── Overlay indicator checkbox ─────────────────────────────
        {
            int ox = kPadX, oy = overlayY;
            XSetForeground(dpy, gcT, cTxt);
            XDrawS(dpy, win, gcT, ox, overlayY - kLabelGap, "VR Overlay:");
            XDrawR(dpy, win, (recorder.overlayEnabled() ? gcC : gcT), ox, oy, kCheckBox, kCheckBox);
            if (recorder.overlayEnabled()) {
                XFillR(dpy, win, gcC, ox+4, oy+4, kCheckBox-8, kCheckBox-8);
            }
            XSetForeground(dpy, gcT, cTxt);
            XDrawS(dpy, win, gcT, ox + kCheckBox + 12, oy + kFontH - 3, "Recording indicator dot");
        }

        // Captions checkbox
        if (showCaptionsOption) {
        {
            int cx = kPadX, cy = captY;
            XDrawS(dpy, win, gcT, cx, captY - kLabelGap, "Captions:");
            XDrawR(dpy, win, (captions.enabled ? gcC : gcT), cx, cy, kCheckBox, kCheckBox);
            if (captions.enabled) {
                XFillR(dpy, win, gcC, cx+4, cy+4, kCheckBox-8, kCheckBox-8);
            }
            XSetForeground(dpy, gcT, cTxt);  // reset
            XDrawS(dpy, win, gcT, captLX, captY + kFontH - 3, "Live Captions (Parakeet ASR)");
        }
        }

        // Status text
        XDrawS(dpy, win, gcT, kPadX, statusY, statusText.c_str());

        // Captions text display
        if (showCaptionsOption && captions.enabled && !captionDisplay.empty()) {
            // Draw a subtle separator line
            XSetForeground(dpy, gcP, cPanel);
            XDrawLine(dpy, win, gcP, kPadX, captionsTextY - 4, kWinW - kPadX, captionsTextY - 4);
            XSetForeground(dpy, gcT, cTxt);
            XDrawS(dpy, win, gcT, kPadX, captionsTextY + kFontH, "Live Captions:");
            // Show last ~8 lines of caption text
            XSetForeground(dpy, gcC, cChk);
            int lineY = captionsTextY + kFontH + 20;
            int linesShown = 0;
            size_t pos = captionDisplay.length();
            while (linesShown < 8 && pos > 0) {
                size_t nl = captionDisplay.rfind('\n', pos - 1);
                std::string line = (nl == std::string::npos)
                    ? captionDisplay.substr(0, pos)
                    : captionDisplay.substr(nl + 1, pos - nl - 1);
                if (!line.empty()) {
                    XDrawS(dpy, win, gcC, kPadX + 4, lineY, line.c_str());
                    lineY += kFontH + 3;
                    linesShown++;
                }
                if (nl == std::string::npos) break;
                pos = nl;
            }
        }

        // Output directory hint
        std::string dirHint = "Saves to: " + recorder.outputDir();
        XDrawS(dpy, win, gcT, kPadX, kWinH - 18, dirHint.c_str());
    };

    // ── Event loop ─────────────────────────────────────────────────────────
    bool running = true;
    XEvent ev;

    while (running) {
        // Process X11 events
        while (XPending(dpy)) {
            XNextEvent(dpy, &ev);
            if (ev.type == Expose) {
                dirty = true;
            } else if (ev.type == ButtonPress) {
                int mx = ev.xbutton.x, my = ev.xbutton.y;

                // Record button click
                if (mx >= btnX && mx <= btnX + kBtnW &&
                    my >= btnY && my <= btnY + kBtnH) {
                    if (recorder.isRecording()) {
                        std::string err;
                        if (recorder.stop(err)) {
                            statusText = "Recording stopped. Writing MP4 copy...";
                            showRecordingTimer = false;
                        } else {
                            statusText = "Error: " + err;
                        }
                        // Stop captions if running (captions runner clears text on exit)
                        if (captions.enabled) {
                            captions.enabled = false;
                            if (captions.proc.valid())
                                platform::stopProcess(captions.proc);
                            captions.proc = platform::Process{};
                            captionDisplay = "";
                        }
                        recorder.updateStateFile(false, false);
                    } else {
                        std::string err;
                        if (recorder.start(err)) {
                            recStartTime = std::chrono::steady_clock::now();
                            showRecordingTimer = true;
                            statusText = "Recording started...";
                        } else {
                            statusText = "Error: " + err;
                        }
                    }
                    dirty = true;
                }

        // ── Resolution selector clicks ────────────────────────
        for (int i = 0; i < resOptCount; i++) {
            if (mx >= resOpts[i].x - 2 && mx <= resOpts[i].x + 70 &&
                my >= settingsY + kLabelGap && my <= settingsY + kLabelGap + kOptionH) {
                if (!recorder.isRecording()) {
                    recorder.setResolution(resOpts[i].w, resOpts[i].h);
                    dirty = true;
                }
                break;
            }
        }

        // ── FPS selector clicks ────────────────────────────────
        for (int i = 0; i < fpsOptCount; i++) {
            if (mx >= fpsOpts[i].x - 2 && mx <= fpsOpts[i].x + 70 &&
                my >= fpsY + kLabelGap && my <= fpsY + kLabelGap + kOptionH) {
                if (!recorder.isRecording()) {
                    recorder.setFps(fpsOpts[i].fps);
                    dirty = true;
                }
                break;
            }
        }

        // ── Encoder selector clicks ────────────────────────────
        for (int i = 0; i < 2; i++) {
            int ex = kPadX + i * 168;
            if (mx >= ex - 2 && mx <= ex + 153 &&
                my >= encoderY + kLabelGap && my <= encoderY + kLabelGap + kOptionH) {
                if (!recorder.isRecording()) {
                    recorder.setEncoderHw(i == 1);
                    dirty = true;
                }
                break;
            }
        }

        // ── CRF selector clicks ─────────────────────────────────
        for (int i = 0; i < crfOptCount; i++) {
            if (mx >= crfOpts[i].x - 2 && mx <= crfOpts[i].x + 64 &&
                my >= crfY + kLabelGap && my <= crfY + kLabelGap + kOptionH) {
                if (!recorder.isRecording()) {
                    recorder.setCrf(crfOpts[i].crf);
                    dirty = true;
                }
                break;
            }
        }

        // ── Keyframe interval selector clicks ────────────────────
        for (int i = 0; i < keyOptCount; i++) {
            if (mx >= keyOpts[i].x - 2 && mx <= keyOpts[i].x + 64 &&
                my >= keyY + kLabelGap && my <= keyY + kLabelGap + kOptionH) {
                if (!recorder.isRecording()) {
                    recorder.setKeyframeInterval(keyOpts[i].gop);
                    dirty = true;
                }
                break;
            }
        }

        // ── CPU affinity selector clicks ────────────────────────────
        for (int i = 0; i < cpuOptCount; i++) {
            if (mx >= cpuOpts[i].x - 2 && mx <= cpuOpts[i].x + 153 &&
                my >= cpuY + kLabelGap && my <= cpuY + kLabelGap + kOptionH) {
                if (!recorder.isRecording()) {
                    recorder.setCpuMode(cpuOpts[i].mode);
                    dirty = true;
                }
                break;
            }
        }

        // ── Discord export selector clicks ──────────────────────────
        for (int i = 0; i < discordOptCount; i++) {
            if (mx >= discordOpts[i].x - 2 && mx <= discordOpts[i].x + 74 &&
                my >= discordY + kLabelGap && my <= discordY + kLabelGap + kOptionH) {
                recorder.setDiscordLimitMb(discordOpts[i].mb);
                dirty = true;
                break;
            }
        }

        // ── Microphone checkbox click ──────────────────────────
        if (mx >= kPadX && mx <= kPadX + kCheckBox &&
            my >= micY && my <= micY + kCheckBox) {
            if (!recorder.isRecording()) {
                recorder.setMicEnabled(!recorder.micEnabled());
                dirty = true;
            }
        }

        // ── Overlay indicator checkbox click ───────────────────
        if (mx >= kPadX && mx <= kPadX + kCheckBox &&
            my >= overlayY && my <= overlayY + kCheckBox) {
            recorder.setOverlayEnabled(!recorder.overlayEnabled());
            recorder.updateStateFile(recorder.isRecording(), captions.enabled);
            dirty = true;
        }

        // Captions checkbox click
        if (showCaptionsOption) {
                        if (mx >= kPadX && mx <= kPadX + kCheckBox &&
                            my >= captY && my <= captY + kCheckBox) {
                            captions.enabled = !captions.enabled;
                            recorder.updateStateFile(recorder.isRecording(), captions.enabled);
                            if (captions.enabled) {
                                // Spawn captions runner
                                std::string modelPath = std::string(getenv("HOME")) + "/FrameRecorder/models/parakeet-120m-f16.gguf";
                                std::string captionsExe =
                                    (std::filesystem::path(platform::getExePath()).parent_path() / "frame_recorder_captions").string();
                                // Spawn captions runner pinned to efficiency cores 4-7 with low priority
                                std::string cmd = "exec taskset -c 4-7 nice -n 19 " + shellQuote(captionsExe) + " " + shellQuote(modelPath);
                                fprintf(stderr, "[GUI] Spawning captions: %s\n", cmd.c_str());
                                if (!platform::spawnProcess(cmd.c_str(), captions.proc)) {
                                    statusText = "Failed to start captions runner";
                                    captions.enabled = false;
                                    recorder.updateStateFile(recorder.isRecording(), false);
                                } else {
                                    statusText = "Captions enabled (loading model...)";
                                    captionDisplay = "";
                                }
                            } else {
                                // Stop captions runner
                                if (captions.proc.valid()) {
                                    platform::stopProcess(captions.proc);
                                    captions.proc = platform::Process{};
                                }
                                statusText = "Captions disabled";
                                captionDisplay = "";
                            }
                            dirty = true;
                        }
        } // showCaptionsOption
            } else if (ev.type == DestroyNotify) {
                running = false;
            } else if (ev.type == ClientMessage) {
                if ((Atom)ev.xclient.data.l[0] == wmDeleteMessage)
                    running = false;
            }
        }

        if (dirty) {
            redraw();
            dirty = false;
        }

        // Update recording time display while recording
        if (recorder.isRecording()) {
            static auto lastTimeUpdate = std::chrono::steady_clock::now();
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastTimeUpdate).count() > 1000) {
                lastTimeUpdate = now;
                dirty = true;
            }
            // Check for encoder crash — isRecording() reaps zombies
            if (!recorder.isRecording()) {
                statusText = "Recording stopped (encoder may have crashed)";
                showRecordingTimer = false;
                recorder.updateStateFile(false, false);
                if (captions.enabled) {
                    captions.enabled = false;
                    if (captions.proc.valid())
                        platform::stopProcess(captions.proc);
                    captions.proc = platform::Process{};
                    captionDisplay = "";
                }
                dirty = true;
            }
        }

        // Poll background MP4 remux / Discord compression status when idle
        if (!recorder.isRecording()) {
            static auto lastExportCheck = std::chrono::steady_clock::now();
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastExportCheck).count() > 500) {
                lastExportCheck = now;
                std::ifstream sf(Recorder::exportStatusFilePath());
                if (sf.is_open()) {
                    std::string line;
                    std::getline(sf, line);
                    if (!line.empty() && line != statusText) {
                        statusText = line;
                        dirty = true;
                    }
                }
            }
        }

        // Read captions text from file (when enabled)
        if (showCaptionsOption && captions.enabled) {
            static auto lastCaptionCheck = std::chrono::steady_clock::now();
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastCaptionCheck).count() > 200) {
                lastCaptionCheck = now;
                std::ifstream cf(std::string(getenv("HOME")) + "/.frame_recorder_captions");
                if (cf.is_open()) {
                    std::ostringstream oss;
                    oss << cf.rdbuf();
                    std::string newCaption = oss.str();
                    if (newCaption != captionDisplay) {
                        captionDisplay = newCaption;
                        dirty = true;
                    }
                }
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    // Cleanup
    {
        std::string err;
        if (recorder.isRecording()) recorder.stop(err);
    }
    if (captions.proc.valid()) {
        platform::stopProcess(captions.proc);
    }
    recorder.updateStateFile(false, false);

    if (font) XUnloadFont(dpy, font);
    XFreeGC(dpy, gcT); XFreeGC(dpy, gcB); XFreeGC(dpy, gcG);
    XFreeGC(dpy, gcR); XFreeGC(dpy, gcC); XFreeGC(dpy, gcP); XFreeGC(dpy, gcA);
    XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);

    return 0;
}
