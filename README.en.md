[简体中文](README.md) | **English** | [日本語](README.ja.md)

# GakuAudio

A native GakuLoader audio plugin built on `miniaudio` and Windows Media Foundation, providing multi-format local audio playback, tag/cover art parsing, real-time spatial audio effects, and offline mixing/rendering services (`gakuaudio.core/v1`) for `GakuMotion` and `VideoExporter`.

## Core Capabilities

- **Mainstream Local Audio Decoding**: Natively supports `.wav` (PCM / IEEE Float / `WAVE_FORMAT_EXTENSIBLE`), `.mp3`, `.flac`, and `.ogg` / `.oga`, and extends support via Windows Media Foundation to `.m4a`, `.mp4`, `.aac`, `.opus`, and `.wma` (strictly local files only).
- **Metadata & Embedded Cover Art Parsing**: Parses ID3v2.2/2.3/2.4 (`TIT2`/`TPE1`/`TALB`/`APIC`), ID3v1, FLAC (`STREAMINFO`/`VORBIS_COMMENT`/`PICTURE`), OGG/Opus (`METADATA_BLOCK_PICTURE`), MP4/M4A (`ilst` / `covr`), and WAV `LIST/INFO`.
- **Real-Time Audio Effect Nodes (`AudioDspGraph`)**: A multi-band parametric EQ, crossover stereo field widening, early reflections + multi-tap stereo reverb, and soft-limiter pipeline built on `miniaudio` `ma_node_base`, supporting **35 ms seamless crossfade switching**:
  - `off` (Original / Bypass)
  - `live` (Concert Live)
  - `livehouse` (Live House)
  - `bass` (Deep Bass)
  - `vocal` (Clear Vocal)
  - `concert_hall` (Concert Hall)
- **Offline Render Output (`renderOfflineWav`)**: Enables `VideoExporter` to bake track time mapping (playback speed, audio offset, volume) and the selected stage DSP effect into a 48 kHz stereo WAV before muxing with the video stream.

## In-Game Audio Clock

`gakuaudio.live-music-clock/v1` provides read-only sampling; see [GakuLiveMusicClock.h](include/GakuLiveMusicClock.h) for the interface. Callers populate `abiVersion` and `structSize` before invoking on the Unity main thread.

- `observe` returns the current 3D Live BGM clip time and master Timeline time. The BGM time comes from the game-bound audio Timeline clip, including clip start offset and playback speed.
- `observeCriPlayback` accepts the current CRI playback ID obtained by the caller from game bindings and reads the audio sync time for that playback instance. When starting from an in-track offset, use the caller-stored offset to convert elapsed playback time to the track position.
- Only `GAKU_OK` indicates a valid sample. If no clip is active, CRI playback is not yet ready or has ended, or required metadata is missing in the current version, the API returns `GAKU_E_UNAVAILABLE`.

## Build & Test

```powershell
powershell -NoProfile -File build.ps1 -Target All
```
