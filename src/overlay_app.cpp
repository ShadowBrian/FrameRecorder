#include "overlay_app.h"
#include "platform_compat.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include <openvr.h>

#include <cstdio>
#include <cstring>
#include <algorithm>

// ── Font paths ────────────────────────────────────────────────────────────────
static const char* kFontPaths[] = {
    "/usr/share/fonts/TTF/Hack-Regular.ttf",
    "/usr/share/fonts/TTF/DejaVuSans.ttf",
    "/usr/share/fonts/noto/NotoSans-Regular.ttf",
    "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
    nullptr
};

bool OverlayApp::loadFont() {
    for (int i = 0; kFontPaths[i]; i++) {
        FILE* f = fopen(kFontPaths[i], "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END); long sz = ftell(f); rewind(f);
        fontData_.resize(sz);
        if (fread(fontData_.data(), 1, sz, f) == (size_t)sz) {
            fclose(f);
            fprintf(stdout, "[Overlay] Font: %s\n", kFontPaths[i]);
            return true;
        }
        fclose(f);
    }
    fprintf(stderr, "[Overlay] No font found.\n");
    return false;
}

// ── Recording indicator: red circle + "REC" ───────────────────────────────────
void OverlayApp::renderIndicator() {
    const int W = INDICATOR_W, H = INDICATOR_H;
    indicatorPixels_.resize(W * H * 4, 0);

    if (!isRecording_) {
        // Transparent when not recording
        return;
    }

    // Semi-transparent dark background pill
    for (int y = 4; y < H - 4; y++) {
        for (int x = 4; x < W - 4; x++) {
            int idx = (y*W + x)*4;
            indicatorPixels_[idx+0] = 8;
            indicatorPixels_[idx+1] = 8;
            indicatorPixels_[idx+2] = 16;
            indicatorPixels_[idx+3] = 180;
        }
    }

    // Red recording dot (small circle)
    const int cx = 22, cy = H / 2, r = 8;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            int dx = x - cx, dy = y - cy;
            if (dx*dx + dy*dy <= r*r) {
                int idx = (y*W + x)*4;
                indicatorPixels_[idx+0] = 255;
                indicatorPixels_[idx+1] = 40;
                indicatorPixels_[idx+2] = 40;
                indicatorPixels_[idx+3] = 255;
            }
        }
    }

    // "REC" text using stb_truetype
    if (!fontLoaded_ || fontData_.empty()) return;

    stbtt_fontinfo font;
    if (!stbtt_InitFont(&font, fontData_.data(),
                        stbtt_GetFontOffsetForIndex(fontData_.data(), 0))) return;

    const float fontSize = 18.0f;
    const float scale = stbtt_ScaleForPixelHeight(&font, fontSize);
    int ascent, descent, lineGap;
    stbtt_GetFontVMetrics(&font, &ascent, &descent, &lineGap);

    const char* text = "REC";
    int curX = 38;
    int baseY = H/2 + (int)(ascent * scale * 0.35f);

    for (const char* c = text; *c; c++) {
        int x0, y0, x1, y1;
        stbtt_GetCodepointBitmapBox(&font, *c, scale, scale, &x0, &y0, &x1, &y1);
        int bw = x1-x0, bh = y1-y0;
        if (bw <= 0 || bh <= 0) {
            int adv, lsb;
            stbtt_GetCodepointHMetrics(&font, *c, &adv, &lsb);
            curX += (int)(adv*scale);
            continue;
        }
        std::vector<uint8_t> bmp(bw*bh, 0);
        stbtt_MakeCodepointBitmap(&font, bmp.data(), bw, bh, bw, scale, scale, *c);
        for (int gy = 0; gy < bh; gy++) {
            int dY = baseY + y0 + gy;
            if (dY < 0 || dY >= H) continue;
            for (int gx = 0; gx < bw; gx++) {
                int dX = curX + x0 + gx;
                if (dX < 0 || dX >= W) continue;
                uint8_t a = bmp[gy*bw+gx];
                if (!a) continue;
                int idx = (dY*W + dX)*4;
                float fa = a/255.f;
                indicatorPixels_[idx+0] = (uint8_t)(indicatorPixels_[idx+0]*(1-fa) + 255*fa);
                indicatorPixels_[idx+1] = (uint8_t)(indicatorPixels_[idx+1]*(1-fa) + 255*fa);
                indicatorPixels_[idx+2] = (uint8_t)(indicatorPixels_[idx+2]*(1-fa) + 255*fa);
                indicatorPixels_[idx+3] = 255;
            }
        }
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&font, *c, &adv, &lsb);
        curX += (int)(adv*scale);
    }
}

// ── Captions panel: bottom-of-view text with word wrap + scrolling ────────────
void OverlayApp::renderCaptions() {
    const int W = CAPTION_W, H = CAPTION_H;
    captionPixels_.resize(W * H * 4, 0);

    if (!captionsVisible_ || captionText_.empty()) {
        // Fully transparent when hidden or no text
        return;
    }

    // Semi-transparent dark background panel
    for (int i = 0; i < W * H; i++) {
        captionPixels_[i*4+0] = 8;
        captionPixels_[i*4+1] = 8;
        captionPixels_[i*4+2] = 16;
        captionPixels_[i*4+3] = 200;
    }

    if (!fontLoaded_ || fontData_.empty()) return;

    stbtt_fontinfo font;
    if (!stbtt_InitFont(&font, fontData_.data(),
                        stbtt_GetFontOffsetForIndex(fontData_.data(), 0))) return;

    const float fontSize = 22.0f;
    const float scale = stbtt_ScaleForPixelHeight(&font, fontSize);
    int ascent, descent, lineGapFont;
    stbtt_GetFontVMetrics(&font, &ascent, &descent, &lineGapFont);
    int lineH = (int)((ascent - descent + lineGapFont) * scale) + 4;
    const int padX = 16, padY = 12;

    // Word-wrap the full caption text into display lines
    auto measureStr = [&](const std::string& s) {
        int w = 0;
        for (char ch : s) {
            int adv, lsb;
            stbtt_GetCodepointHMetrics(&font, ch, &adv, &lsb);
            w += (int)(adv*scale);
        }
        return w;
    };

    std::vector<std::string> displayLines;
    std::string word, line;
    const int maxW = W - padX * 2;

    for (size_t i = 0; i <= captionText_.size(); i++) {
        char ch = (i < captionText_.size()) ? captionText_[i] : '\0';
        if (ch == '\n' || ch == '\0') {
            if (!word.empty()) {
                if (!line.empty()) line += ' ';
                line += word;
                word.clear();
            }
            if (!line.empty()) {
                displayLines.push_back(line);
                line.clear();
            }
            if (ch == '\0') break;
        } else if (ch == ' ') {
            if (!word.empty()) {
                std::string cand = line.empty() ? word : line + ' ' + word;
                if (measureStr(cand) <= maxW) line = cand;
                else {
                    if (!line.empty()) displayLines.push_back(line);
                    line = word;
                }
                word.clear();
            }
        } else {
            word += ch;
        }
    }
    if (!line.empty()) displayLines.push_back(line);

    // Append to the scrolling buffer, capped at reasonable size
    for (const auto& dl : displayLines) {
        captionLines_.push_back(dl);
    }
    // Keep only the last N lines that fit on screen (keep more for scrolling)
    const int maxVisible = (H - padY*2) / lineH;
    while ((int)captionLines_.size() > maxVisible * 3)
        captionLines_.erase(captionLines_.begin());

    // Render newest lines at top, oldest scroll off bottom
    int startLine = (int)captionLines_.size() - maxVisible;
    if (startLine < 0) startLine = 0;

    int curY = padY + (int)(ascent * scale);
    for (int li = (int)captionLines_.size() - 1; li >= startLine && curY < H - padY; li--) {
        int curX = padX;
        for (char ch : captionLines_[li]) {
            if (ch < 32 || ch > 126) continue;
            int x0, y0, x1, y1;
            stbtt_GetCodepointBitmapBox(&font, ch, scale, scale, &x0, &y0, &x1, &y1);
            int bw = x1-x0, bh = y1-y0;
            if (bw <= 0 || bh <= 0) {
                int adv, lsb;
                stbtt_GetCodepointHMetrics(&font, ch, &adv, &lsb);
                curX += (int)(adv*scale);
                continue;
            }
            std::vector<uint8_t> bmp(bw*bh, 0);
            stbtt_MakeCodepointBitmap(&font, bmp.data(), bw, bh, bw, scale, scale, ch);
            for (int gy = 0; gy < bh; gy++) {
                int dY = curY + y0 + gy;
                if (dY < 0 || dY >= H) continue;
                for (int gx = 0; gx < bw; gx++) {
                    int dX = curX + x0 + gx;
                    if (dX < 0 || dX >= W) continue;
                    uint8_t a = bmp[gy*bw+gx];
                    if (!a) continue;
                    int idx = (dY*W + dX)*4;
                    float fa = a/255.f;
                    captionPixels_[idx+0] = (uint8_t)(captionPixels_[idx+0]*(1-fa) + 255*fa);
                    captionPixels_[idx+1] = (uint8_t)(captionPixels_[idx+1]*(1-fa) + 255*fa);
                    captionPixels_[idx+2] = (uint8_t)(captionPixels_[idx+2]*(1-fa) + 255*fa);
                    captionPixels_[idx+3] = 255;
                }
            }
            int adv, lsb;
            stbtt_GetCodepointHMetrics(&font, ch, &adv, &lsb);
            curX += (int)(adv*scale);
            if (curX >= W - padX) break;
        }
        curY += lineH;
    }
}

// ── Texture uploads ───────────────────────────────────────────────────────────
void OverlayApp::uploadIndicator() {
    if (!indicatorHandle_) return;
    vr::VROverlay()->SetOverlayRaw(indicatorHandle_, indicatorPixels_.data(),
                                    INDICATOR_W, INDICATOR_H, 4);
}

void OverlayApp::uploadCaptions() {
    if (!captionHandle_) return;
    vr::VROverlay()->SetOverlayRaw(captionHandle_, captionPixels_.data(),
                                    CAPTION_W, CAPTION_H, 4);
}

// ── Init / shutdown ───────────────────────────────────────────────────────────
bool OverlayApp::init() {
    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Overlay);
    if (err != vr::VRInitError_None) {
        fprintf(stderr, "[Overlay] VR_Init failed: %s\n",
                vr::VR_GetVRInitErrorAsEnglishDescription(err));
        return false;
    }

    // ── Recording indicator overlay (top-left of HMD view) ─────────────────
    std::string indicatorKey = "framerecorder.indicator." + std::to_string(platform::getPid());
    vr::EVROverlayError oErr = vr::VROverlay()->CreateOverlay(
        indicatorKey.c_str(), "FrameRecorder Indicator", &indicatorHandle_);
    if (oErr != vr::VROverlayError_None) {
        fprintf(stderr, "[Overlay] CreateOverlay(indicator) failed: %d\n", (int)oErr);
        vr::VR_Shutdown(); return false;
    }

    vr::VROverlay()->SetOverlayWidthInMeters(indicatorHandle_, 0.08f);
    vr::VROverlay()->SetOverlayAlpha(indicatorHandle_, 1.0f);

    // Position: top-left corner of HMD view
    vr::HmdMatrix34_t indicatorTransform = {{
        {1, 0, 0, -0.32f},  // X: left side
        {0, 1, 0,  0.26f},  // Y: top
        {0, 0, 1, -0.55f}   // Z: nearer
    }};
    vr::VROverlay()->SetOverlayTransformTrackedDeviceRelative(
        indicatorHandle_, vr::k_unTrackedDeviceIndex_Hmd, &indicatorTransform);
    // Start hidden — only show when recording
    vr::VROverlay()->HideOverlay(indicatorHandle_);

    // ── Captions overlay (bottom-center of HMD view) ───────────────────────
    std::string captionKey = "framerecorder.captions." + std::to_string(platform::getPid());
    oErr = vr::VROverlay()->CreateOverlay(
        captionKey.c_str(), "FrameRecorder Captions", &captionHandle_);
    if (oErr != vr::VROverlayError_None) {
        fprintf(stderr, "[Overlay] CreateOverlay(captions) failed: %d\n", (int)oErr);
        vr::VROverlay()->DestroyOverlay(indicatorHandle_);
        vr::VR_Shutdown(); return false;
    }

    vr::VROverlay()->SetOverlayWidthInMeters(captionHandle_, 1.20f);
    vr::VROverlay()->SetOverlayAlpha(captionHandle_, 1.0f);

    // Position: bottom-center of HMD view
    vr::HmdMatrix34_t captionTransform = {{
        {1, 0, 0,  0.0f},   // X: center
        {0, 1, 0, -0.38f},  // Y: bottom
        {0, 0, 1, -0.70f}   // Z: in front
    }};
    vr::VROverlay()->SetOverlayTransformTrackedDeviceRelative(
        captionHandle_, vr::k_unTrackedDeviceIndex_Hmd, &captionTransform);
    // Start hidden — only show when captions enabled
    vr::VROverlay()->HideOverlay(captionHandle_);

    // ── Load font and prep buffers ─────────────────────────────────────────
    fontLoaded_ = loadFont();
    renderIndicator();
    uploadIndicator();

    fprintf(stdout, "[Overlay] Overlay app ready.\n");
    return true;
}

void OverlayApp::shutdown() {
    if (indicatorHandle_) {
        vr::VROverlay()->DestroyOverlay(indicatorHandle_);
        indicatorHandle_ = 0;
    }
    if (captionHandle_) {
        vr::VROverlay()->DestroyOverlay(captionHandle_);
        captionHandle_ = 0;
    }
    vr::VR_Shutdown();
    fprintf(stdout, "[Overlay] Shutdown complete.\n");
}

// ── Event loop ────────────────────────────────────────────────────────────────
bool OverlayApp::pollEvents() {
    vr::VREvent_t event;
    while (vr::VRSystem()->PollNextEvent(&event, sizeof(event))) {
        if (event.eventType == vr::VREvent_Quit) {
            vr::VRSystem()->AcknowledgeQuit_Exiting();
            return false;
        }
    }

    std::lock_guard<std::mutex> lock(textMutex_);

    if (indicatorDirty_) {
        renderIndicator();
        uploadIndicator();
        indicatorDirty_ = false;
    }

    if (captionDirty_) {
        renderCaptions();
        uploadCaptions();
        captionDirty_ = false;
    }

    return true;
}

// ── Public setters ────────────────────────────────────────────────────────────
void OverlayApp::setRecording(bool recording) {
    std::lock_guard<std::mutex> lock(textMutex_);
    if (isRecording_ == recording) return;
    isRecording_ = recording;
    if (indicatorHandle_) {
        if (recording && overlayEnabled_) {
            vr::VROverlay()->ShowOverlay(indicatorHandle_);
        } else {
            vr::VROverlay()->HideOverlay(indicatorHandle_);
        }
    }
    indicatorDirty_ = true;
}

void OverlayApp::setOverlayEnabled(bool enabled) {
    std::lock_guard<std::mutex> lock(textMutex_);
    if (overlayEnabled_ == enabled) return;
    overlayEnabled_ = enabled;
    if (indicatorHandle_) {
        if (enabled && isRecording_) {
            vr::VROverlay()->ShowOverlay(indicatorHandle_);
        } else {
            vr::VROverlay()->HideOverlay(indicatorHandle_);
        }
    }
    indicatorDirty_ = true;
}

void OverlayApp::setCaptionText(const std::string& text) {
    std::lock_guard<std::mutex> lock(textMutex_);
    captionText_ = text;
    captionLines_.clear();
    captionDirty_ = true;
}

void OverlayApp::appendCaptionText(const std::string& text) {
    std::lock_guard<std::mutex> lock(textMutex_);
    captionText_ += text;
    captionDirty_ = true;
}

void OverlayApp::setCaptionsVisible(bool visible) {
    if (!captionHandle_) return;
    std::lock_guard<std::mutex> lock(textMutex_);
    if (visible && !captionsVisible_) {
        vr::VROverlay()->ShowOverlay(captionHandle_);
        captionsVisible_ = true;
        captionDirty_ = true;
    } else if (!visible && captionsVisible_) {
        vr::VROverlay()->HideOverlay(captionHandle_);
        captionsVisible_ = false;
    }
}
