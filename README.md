# FrameRecorder

Screen & audio recorder for the Valve Steam Frame VR headset, with live Parakeet ASR captions displayed as a VR overlay.

## Quick Start

1. **Extract** the package anywhere

2. **Run setup once** to add a KDE app menu entry:
   ```
   bash ~/FrameRecorder/setup.sh
   ```

3. **Launch** from the KDE app menu ("Frame Recorder") or via terminal:
   ```
   bash ~/FrameRecorder/run.sh
   ```

No compilation or internet connection needed — everything is bundled.

## What's Included

| Component | Description |
|-----------|-------------|
| **VR recording indicator** | Red REC dot in headset while recording |
| **Live captions** | Real-time speech transcription via NVIDIA Parakeet, displayed as a VR overlay |
| **Recording** | v4l2 screen capture + mixed speaker/mic audio, hardware H.264 encode |
| **Desktop GUI** | X11 control panel with Start/Stop, settings, and live captions preview |

## Settings

| Setting | Options |
|---------|---------|
| Resolution | 1080p, 720p |
| FPS | 60, 30, 24, 20 |
| Encoder | Software (x264) or Hardware (V4L2) |
| Quality | High, Mid, Low, Min |
| Keyframes | 1s, 2s, 4s intervals |
| CPU | Game-friendly (cores 4-7) or Maximum (all cores) |
| Audio | Microphone toggle (system audio is always recorded) |
| Live Captions | Parakeet ASR real-time transcription |

## Requirements

- Valve Steam Frame running SteamOS (ARM64)
- SteamVR running

## Recordings

Saved to `~/video_captures/`. Each session is recorded as Matroska (`.mkv`) — so
an interrupted or crashed recording is still playable — and an `.mp4` copy with
its index at the front (ready to upload) is written automatically once you stop
recording.

## Support

If something goes wrong, check that SteamVR is running and that `/dev/video99` is available for screen capture. The captions feature requires the ASR model (`models/parakeet-120m-f16.gguf`) — if missing, download it from [Hugging Face](https://huggingface.co/nvidia/parakeet-ctc-120m).
