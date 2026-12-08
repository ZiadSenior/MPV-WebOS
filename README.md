# MPV for webOS (`org.webosbrew.mpv`)

A native C17 hardware-accelerated media player for **LG webOS 4.4.0+** TVs, built using the **hybrid Path 2 architecture**:

- **FFmpeg** (`libavformat`, `libavcodec`, `libswresample`) for container demuxing, HTTP/HTTPS/HLS network streaming, and audio/subtitle decoding
- **LG NDL DirectMedia** (`libNDL_directmedia2.so` / `libNDL_directmedia.so`) loaded dynamically via `dlopen` for hardware-accelerated video decoding (`H.264`, `HEVC`, `VP9`, `AV1`) and PCM audio playback
- **SDL2 + OpenGL ES 2.0** transparent punch-through overlay for the MPV-style On-Screen Controller (OSC), USB file browser, and **`libass`** subtitle rendering (`.ass`, `.ssa`, `.srt`, embedded text subtitles)
- **Built-in Web Remote** on port `8099` so you can paste any HTTP/HTTPS video URL from your phone or PC and play it directly on the TV

---

## Building the `.ipk`

### Option A: GitHub Actions (Zero Local Setup)
1. Push this repository to GitHub.
2. Open the **Actions** tab and run **Build webOS IPK** (or push to `main`).
3. Download the `mpv-webos-ipk` artifact containing `org.webosbrew.mpv_0.1.0_arm.ipk`.

### Option B: Local Docker Build
```bash
docker build -t mpv-webos .
CID=$(docker create mpv-webos)
docker cp "$CID:/workspace/dist/." ./dist/
docker rm "$CID"
```

---

## Installing & Running on a Rooted LG TV

Make sure SSH is enabled in the **webOS Homebrew Channel** on your TV, then run from PowerShell:

```powershell
.\scripts\deploy.ps1 -TvIp 192.168.1.50 -TailLog
```

Or pass a specific `.ipk` path:

```powershell
.\scripts\deploy.ps1 -TvIp 192.168.1.50 -IpkPath .\dist\org.webosbrew.mpv_0.1.0_arm.ipk -TailLog
```

Runtime logs on the TV are written to `/tmp/mpv-webos.log`.

---

## Playing Media

- **USB Drives:** Plug in a USB drive; partitions under `/tmp/usb` appear automatically in the **USB Drives** tab. Sidecar `.ass`, `.ssa`, and `.srt` files matching the video filename are loaded automatically.
- **Saved Network Streams:** Edit `webos/streams.m3u` before packaging (or edit `/media/developer/apps/usr/palm/applications/org.webosbrew.mpv/streams.m3u` on the TV) to add direct MP4/MKV/HLS links.
- **Web Remote (`:8099`):** Open `http://<TV-IP>:8099` in any phone or PC browser on the same Wi-Fi/LAN to paste a stream URL and control playback.

---

## LG Magic Remote Controls

| Key | Browser View | Playback View |
|---|---|---|
| **Up / Down** | Move selection | Seek `+60s` / `-60s` |
| **Left / Right** | Switch USB / Streams tab | Seek `-10s` / `+10s` |
| **OK / Enter / Play** | Open folder / Play file | Play / Pause |
| **Back** | Parent folder | Stop & return to browser |
| **Red (`F1` / `A`)** | — | Cycle audio track |
| **Green (`F2` / `S`)** | — | Cycle subtitle track |
| **Yellow (`F3` / `V`)** | — | Toggle subtitles ON/OFF |
| **Blue (`R`)** | Refresh USB & M3U lists | — |

---

## Known webOS Limitations

- **NDL Hardware Pipeline:** Because LG's NDL API decodes directly to a hardware display plane, `mpv`'s GPU shaders/tone-mapping (`libplacebo`) do not apply to the video plane, and the GLES2 subtitle/OSC overlay renders at the compositor's UI resolution (1080p).
- **Audio:** Decoded by FFmpeg and output as 48 kHz stereo PCM through NDL for broad webOS 4.4+ compatibility; raw bitstream passthrough is not enabled in v0.1.0.
- **API Variations:** LG's `libNDL_directmedia` library symbols/behaviors vary slightly across webOS 4.4, 5.x, 6.x, and 22+. Check `/tmp/mpv-webos.log` if playback fails to load on a specific firmware.
