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

## Recordings

Saved to `~/video_captures/`. For stability and redundancy, FrameRecorder intentionally saves **both** an `.mkv` and an `.mp4` for every session:

- **`.mkv` (live recording):** Written continuously while you record. Matroska clusters are self-contained on disk, so even if the headset crashes, loses power, or the recorder is force-killed mid-session, your footage is still playable.
- **`.mp4` (post-recording copy):** Automatically remuxed from the `.mkv` as soon as you stop recording (with `faststart` metadata at the front, ready to share or upload).

You can safely delete the `.mkv` once you've verified the `.mp4` if you want to save space.

## Support

If something goes wrong, check that SteamVR is running and that `/dev/video99` is available for screen capture. The captions feature requires the ASR model (`models/parakeet-120m-f16.gguf`) — if missing, download it from [Hugging Face](https://huggingface.co/nvidia/parakeet-ctc-120m).

## Development Note

This project was built with the help of an AI coding assistant (used to write, debug, and package the code while directed and tested on real Steam Frame hardware). All source code is included here so anyone can inspect it, build it themselves, or contribute improvements.
