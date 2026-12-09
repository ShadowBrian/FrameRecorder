#!/usr/bin/env bash
# FrameRecorder — single-command install for Steam Frame
# Usage: bash install.sh
#
# This script:
#   1. Unlocks the read-only root (temporarily)
#   2. Installs build dependencies via pacman
#   3. Builds the project (CMake + Ninja)
#   4. Installs the .desktop launcher
#   5. Re-locks the root filesystem
#
# Transfer to device and run:
#   scp -r FrameRecorder steamos@frame:~/
#   ssh steamos@frame "cd ~/FrameRecorder && bash install.sh"

set -euo pipefail

DIR="$(cd "$(dirname "$0")" && pwd)"
echo "=== FrameRecorder Install ==="
echo "Source: $DIR"
echo

# ── 1. Unlock read-only root ──────────────────────────────────────────────
echo "[1/5] Unlocking read-only filesystem..."
sudo steamos-readonly disable 2>/dev/null || true

# ── 2. Install build deps (idempotent) ────────────────────────────────────
echo "[2/5] Installing build dependencies..."
sudo pacman-key --init 2>/dev/null || true
sudo pacman-key --populate archlinux holo 2>/dev/null || true
sudo pacman -S --needed --noconfirm \
    cmake ninja \
    git \
    curl \
    vulkan-headers vulkan-icd-loader \
    openxr \
    2>&1 | tail -5

# ── 3. Build ──────────────────────────────────────────────────────────────
echo "[3/5] Configuring build..."
cmake -B "$DIR/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DGGML_NATIVE=OFF -DGGML_LLAMAFILE=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -Wno-dev 2>&1 | tail -5

echo "[4/5] Building (parakeet + ggml takes a while)..."
cmake --build "$DIR/build" -j$(nproc) 2>&1

# ── 4. Install desktop entry ──────────────────────────────────────────────
echo "[4/6] Installing desktop entry..."
mkdir -p ~/.local/share/applications
cp "$DIR/frame_recorder.desktop" ~/.local/share/applications/
chmod +x ~/.local/share/applications/frame_recorder.desktop

# Convert line endings just in case
tr -d '\r' < "$DIR/run.sh" > "$DIR/run_unix" && mv "$DIR/run_unix" "$DIR/run.sh"
chmod +x "$DIR/run.sh"

update-desktop-database ~/.local/share/applications/ 2>/dev/null || true
kbuildsycoca6 --noincremental 2>/dev/null || kbuildsycoca5 --noincremental 2>/dev/null || true

# ── 5. Verify model ─────────────────────────────────────────────────────────
echo "[5/6] Verifying ASR model..."
if [ -f "$DIR/models/parakeet-120m-f16.gguf" ]; then
    echo "  Model OK: $DIR/models/parakeet-120m-f16.gguf"
else
    echo "  WARNING: Model file not found at models/parakeet-120m-f16.gguf"
    echo "  Live captions won't work without it."
    echo "  Download from: https://huggingface.co/nvidia/parakeet-ctc-120m"
fi

# ── 6. Re-lock root ─────────────────────────────────────────────────────────
echo "[6/6] Re-locking read-only filesystem..."
sudo steamos-readonly enable 2>/dev/null || true

echo
echo "========================================="
echo " FrameRecorder installed successfully!"
echo " Launch from KDE app menu, or:"
echo "   cd ~/FrameRecorder && ./run.sh"
echo "========================================="
