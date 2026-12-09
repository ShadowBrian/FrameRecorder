#!/bin/bash

DIR="$(cd "$(dirname "$0")" && pwd)"

export DISPLAY=:0
export LD_LIBRARY_PATH="$DIR/build/third_party/parakeet.cpp/third_party/ggml/src:/opt/steamvr/bin/linuxarm64"

# Kill any running instances
pkill -f frame_recorder_overlay 2>/dev/null
pkill -f frame_recorder_gui 2>/dev/null
pkill -f frame_recorder_captions 2>/dev/null
sleep 0.5

# Clean up stale state
rm -f ~/.frame_recorder_state

# Cleanup trap — kill overlay+captions, clear state on exit
cleanup() {
    kill $OVERLAY_PID 2>/dev/null
    pkill -f frame_recorder_captions 2>/dev/null
    rm -f ~/.frame_recorder_state ~/.frame_recorder_captions
}
trap cleanup EXIT

# Start the VR overlay in the background
( "$DIR/build/frame_recorder_overlay" &>/dev/null ) &
OVERLAY_PID=$!

# Start the GUI on the desktop (block until closed)
"$DIR/build/frame_recorder_gui" "$@"
