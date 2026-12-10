[简体中文](README.md) | [English](README.en.md) | **日本語**

# GakuAudio

`miniaudio` と Windows Media Foundation をベースにした GakuLoader 向けネイティブオーディオプラグインです。`GakuMotion` および `VideoExporter` に対し、マルチ形式のローカル音声再生、タグ／ジャケット画像解析、リアルタイム空間音響エフェクト、およびオフラインミキシング・レンダリングサービス（`gakuaudio.core/v1`）を提供します。

## 主な機能

- **主要なローカル音声形式のデコード**：`.wav`（PCM / IEEE Float / `WAVE_FORMAT_EXTENSIBLE`）、`.mp3`、`.flac`、`.ogg` / `.oga` をネイティブサポートし、Windows Media Foundation 経由で `.m4a`、`.mp4`、`.aac`、`.opus`、`.wma` にも対応します（ローカルファイル限定）。
- **メタデータ・埋め込みジャケット画像の読み込み**：ID3v2.2/2.3/2.4（`TIT2`/`TPE1`/`TALB`/`APIC`）、ID3v1、FLAC（`STREAMINFO`/`VORBIS_COMMENT`/`PICTURE`）、OGG/Opus（`METADATA_BLOCK_PICTURE`）、MP4/M4A（`ilst` / `covr`）、および WAV `LIST/INFO` の解析に対応します。
- **リアルタイムオーディオエフェクトノード（`AudioDspGraph`）**：`miniaudio` の `ma_node_base` を基盤に構築されたマルチバンドパラメトリック EQ、クロスオーバー音場拡張、初期反射＋マルチタップステレオリバーブ、ソフトリミッターのパイプラインを備え、**35 ms のシームレスなクロスフェード切り替え**に対応します：
  - `off`（原音）
  - `live`（ライブ会場）
  - `livehouse`（ライブハウス）
  - `bass`（重低音）
  - `vocal`（クリアボーカル）
  - `concert_hall`（コンサートホール）
- **オフラインレンダリング出力（`renderOfflineWav`）**：`VideoExporter` が楽曲の時間マッピング（倍速、トラックオフセット、音量）および選択したステージ音響エフェクトを 48 kHz ステレオ WAV にベイクし、映像ストリームとマルチプレクスできるようにします。

## ゲーム内オーディオクロック

`gakuaudio.live-music-clock/v1` は読み取り専用のサンプリングを提供します。インターフェースは [GakuLiveMusicClock.h](include/GakuLiveMusicClock.h) を参照してください。呼び出し側は Unity メインスレッド上で `abiVersion` と `structSize` を設定したうえで呼び出します。

- `observe` は現在の 3D ライブにおける BGM クリップ時間とマスター Timeline 時間を返します。BGM 時間はゲーム側でバインドされたオーディオ Timeline クリップに由来し、クリップ開始位置および再生速度を含みます。
- `observeCriPlayback` は呼び出し側がゲームバインディングから取得した現在の CRI 再生 ID を受け取り、その再生インスタンスの音声同期時間を読み取ります。曲途中からのオフセット再生時は、呼び出し側で保持しているオフセットを用いて再生済み時間をトラック位置へ換算してください。
- `GAKU_OK` のみが有効なサンプルを示します。アクティブなクリップが存在しない場合、CRI 再生が未準備または終了済みの場合、あるいは現バージョンで該当メタデータが欠落している場合は `GAKU_E_UNAVAILABLE` を返します。

## ビルドとテスト

```powershell
powershell -NoProfile -File build.ps1 -Target All
```
