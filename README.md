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
| Discord Export | Off, 20 MB, 50 MB, 100 MB, 200 MB (auto-compresses a `*_discord_<N>MB.mp4` copy in the background if the `.mp4` exceeds the cap) |
| Audio | Microphone toggle (system audio is always recorded) |
| Live Captions | Parakeet ASR real-time transcription |

## Requirements

- Valve Steam Frame running SteamOS (ARM64)
- SteamVR running

## Performance & Resource Usage

- **GPU & Hardware Encoder:** In the default **Software (x264)** mode, FrameRecorder uses **~0% GPU** and **does not lock the hardware video encoder (`h264_v4l2m2m`)**, so wireless PCVR streaming and other hardware-encoded pipelines stay completely untouched.
- **CPU Isolation:** In **Game-friendly** CPU mode (default), `ffmpeg` is pinned to cores `4–7` (`taskset -c 4-7`, `nice -n 10`), leaving the remaining cores free for VR games.

Measured on Valve Steam Frame (8-core ARM64, Game-friendly mode):

| Settings | Load | CPU (`ffmpeg` / Total 8-Core) | GPU / HW Encoder | RAM | Best For |
|----------|------|-------------------------------|------------------|-----|----------|
| **720p @ 30 fps** (x264, Mid/Low) | Very Light | ~40–50% (~5–6% total) | ~0% (unlocked) | ~120 MB | Demanding VR games, minimal overhead |
| **1080p @ 30 fps** (x264, Mid / CRF 23) | Light | ~72–79% (~9–10% total) | ~0% (unlocked) | ~160 MB | Everyday recording (recommended default) |
| **1080p @ 60 fps** (x264, High / CRF 18) | Moderate | ~124–128% (~15–16% total) | ~0% (unlocked) | ~120 MB | High-motion / 60 fps gameplay |
| **Hardware (V4L2)** *(optional)* | Minimal CPU | Low CPU | Uses `h264_v4l2m2m` (works alongside Steam Link, which only decodes) | ~100 MB | Lowest CPU overhead (standalone or Steam Link); auto-falls back to x264 if unavailable |
| **Live Captions** *(optional)* | Extra CPU | Additional CPU on cores `4–7` (`nice -n 19`) | ~0% | +model RAM | Only when Parakeet ASR is enabled |

*(Post-recording `.mp4` remuxing is a fast stream copy with no re-encode. Optional **Discord Export** runs in the background at low priority only if the `.mp4` exceeds your chosen size cap.)*

## Recordings

Saved to `~/video_captures/`. For stability and redundancy, FrameRecorder intentionally saves **both** an `.mkv` and an `.mp4` for every session:

- **`.mkv` (live recording):** Written continuously while you record. Matroska clusters are self-contained on disk, so even if the headset crashes, loses power, or the recorder is force-killed mid-session, your footage is still playable.
- **`.mp4` (post-recording copy):** Automatically remuxed from the `.mkv` as soon as you stop recording (with `faststart` metadata at the front, ready to share or upload).

You can safely delete the `.mkv` once you've verified the `.mp4` if you want to save space.

## Support

If something goes wrong, check that SteamVR is running and that `/dev/video99` is available for screen capture. The captions feature requires the ASR model (`models/parakeet-120m-f16.gguf`) — if missing, download it from [Hugging Face](https://huggingface.co/nvidia/parakeet-ctc-120m).

## Development Note

This project was built with the help of an AI coding assistant (used to write, debug, and package the code while directed and tested on real Steam Frame hardware). All source code is included here so anyone can inspect it, build it themselves, or contribute improvements.
