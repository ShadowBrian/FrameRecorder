#!/usr/bin/env bash

SESSION="recorder"
OUTDIR="$HOME/video_captures"

START() {
    mkdir -p "$OUTDIR"

    tmux new-session -d -s "$SESSION" \
        "ffmpeg \
        -f v4l2 -framerate 30 -thread_queue_size 1024 -i /dev/video99 \
        -f pulse -thread_queue_size 1024 -i "\$(pactl get-default-sink).monitor" \
        -f pulse -thread_queue_size 1024 -i \"\$(pactl get-default-source)\" \
        -filter_complex '[1:a][2:a]amix=inputs=2:duration=longest:dropout_transition=0:normalize=0[a]' \
        -map 0:v -map '[a]' \
        -c:v libx264 -preset ultrafast -pix_fmt yuv420p -r 20 \
        -c:a aac -b:a 192k \
        -max_muxing_queue_size 4096 -max_interleave_delta 0 \
        -cluster_time_limit 1000 -cluster_size_limit 2097152 -flush_packets 1 \
        -loglevel error -hide_banner -y \
        \"$OUTDIR/screen-game-mic-\$(date +%Y-%m-%d-%H-%M-%S).mkv\""

    echo "Recording started in tmux session: $SESSION"
}

STOP() {
    tmux send-keys -t "$SESSION" C-c

    for i in {1..10}; do
        tmux has-session -t "$SESSION" 2>/dev/null || break
        sleep 1
    done

    tmux kill-session -t "$SESSION" 2>/dev/null

    # MP4 copy of the finished Matroska master, index first for uploading
    for f in "$OUTDIR"/screen-game-mic-*.mkv; do
        [ -e "$f" ] || continue
        [ -e "${f%.mkv}.mp4" ] && continue
        ffmpeg -v error -y -i "$f" -c copy -movflags +faststart "${f%.mkv}.mp4" \
            || rm -f "${f%.mkv}.mp4"
        echo "MP4 copy: ${f%.mkv}.mp4"
    done
}

STATUS() {
    if tmux has-session -t "$SESSION" 2>/dev/null; then
        echo "Recording is running."
    else
        echo "Recording is not running."
    fi
}

case "$1" in
    start) START ;;
    stop) STOP ;;
    status) STATUS ;;
    *) echo "Usage: $0 {start|stop|status}" ;;
esac