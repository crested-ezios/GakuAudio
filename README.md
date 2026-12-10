**简体中文** | [English](README.en.md) | [日本語](README.ja.md)

# GakuAudio

基于 `miniaudio` 与 Windows Media Foundation 的 GakuLoader 原生音频能力插件，为 `GakuMotion` 与 `VideoExporter` 提供多格式本地音频播放、标签/封面解析、实时空间音效与离线混音渲染服务（`gakuaudio.core/v1`）。

## 核心能力

- **主流本地音频解码**：原生支持 `.wav`（PCM / IEEE Float / `WAVE_FORMAT_EXTENSIBLE`）、`.mp3`、`.flac`、`.ogg` / `.oga`，并通过 Windows Media Foundation 扩展支持 `.m4a`、`.mp4`、`.aac`、`.opus`、`.wma`（严格限定本地文件）。
- **元数据与内嵌封面读取**：支持解析 ID3v2.2/2.3/2.4 (`TIT2`/`TPE1`/`TALB`/`APIC`)、ID3v1、FLAC (`STREAMINFO`/`VORBIS_COMMENT`/`PICTURE`)、OGG/Opus (`METADATA_BLOCK_PICTURE`)、MP4/M4A (`ilst` / `covr`) 及 WAV `LIST/INFO`。
- **实时音频效果节点 (`AudioDspGraph`)**：基于 `miniaudio` `ma_node_base` 构建的多段参数均衡、分频声场扩展、早反射 + 多抽头立体声混响与柔限幅管线，支持 **35 ms 无缝淡入淡出切换**：
  - `off`（原声）
  - `live`（演唱会现场）
  - `livehouse`（LiveHouse现场）
  - `bass`（极重低音）
  - `vocal`（清澈人声）
  - `concert_hall`（音乐厅）
- **离线渲染输出 (`renderOfflineWav`)**：供 `VideoExporter` 将曲目时间映射（倍速、音轨偏移、音量）与选定舞台音效烘焙至 48 kHz 立体声 WAV 后与视频流合流。

## 游戏内音频时钟

`gakuaudio.live-music-clock/v1` 提供只读采样，接口见 [GakuLiveMusicClock.h](include/GakuLiveMusicClock.h)。调用方在 Unity 主线程填好 `abiVersion` 和 `structSize` 后调用。

- `observe` 返回当前 3D Live 的 BGM 片段时间和主 Timeline 时间。BGM 时间来自游戏绑定的音频 Timeline 片段，包含片段起点和变速。
- `observeCriPlayback` 接收调用方从游戏绑定取得的当前 CRI 播放 ID，并读取该次播放的音频同步时间。若从曲内偏移启动，请使用调用方保存的偏移将已播放时间换算到曲目位置。
- 仅 `GAKU_OK` 表示本次采样有效。没有活动片段、CRI 播放尚未准备好或已结束、当前版本缺少相应元数据时，接口返回 `GAKU_E_UNAVAILABLE`。

## 源码构建与测试

```powershell
powershell -NoProfile -File build.ps1 -Target All
```
