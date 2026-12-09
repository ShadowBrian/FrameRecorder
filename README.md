# FrameRecorder

Screen & audio recorder for the Valve Steam Frame VR headset, with a VR recording indicator overlay and **optional** live Parakeet ASR captions.

> **Live transcription / captions is completely optional.** You do not need to install or download any ASR model to use FrameRecorder — screen recording, audio mixing, and the VR recording indicator all work out of the box without it. The prebuilt release under [Releases](https://github.com/ShadowBrian/FrameRecorder/releases) ships without transcription to keep the download small; if you want live captions, you can build from source and download the Parakeet model separately.

## Quick Start (Prebuilt Release — No Transcription)

1. **Download & extract** the latest `FrameRecorder-portable-nocaptions.tar.gz` (or `.zip`) from [Releases](https://github.com/ShadowBrian/FrameRecorder/releases) anywhere on your Steam Frame.

2. **Run setup once** to add a KDE app menu entry:
   ```bash
   bash ~/FrameRecorder/setup.sh
   ```

3. **Launch** from the KDE app menu (**Frame Recorder**) or via terminal:
   ```bash
   bash ~/FrameRecorder/run.sh
   ```

No compilation or internet connection needed — everything required for recording is bundled.

## Building from Source

```bash
git clone --recurse-submodules https://github.com/ShadowBrian/FrameRecorder.git
cd FrameRecorder
bash install.sh
```

## What's Included

| Component | Description |
|-----------|-------------|
| **VR recording indicator** | Red REC dot in headset while recording |
| **Recording** | v4l2 screen capture + mixed speaker/mic audio, software (x264) or hardware H.264 encode |
| **Desktop GUI** | X11 control panel with Start/Stop and settings |
| **Live captions *(optional)*** | Real-time speech transcription via NVIDIA Parakeet, displayed as a VR overlay (not included in the prebuilt release; requires downloading the model separately) |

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
