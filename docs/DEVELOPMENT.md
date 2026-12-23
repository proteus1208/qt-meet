# QtMeet — Development environment setup

How to install dependencies and build so **1:1 calls and screen share** work on one PC (2 clients + 1 server).

---

## 1. What you need

| Piece | Env var | Required for |
|---|---|---|
| Qt 6.8+ (Multimedia, Quick, Network, SQL, Widgets) | Qt kit in Creator | UI + networking |
| MinGW 13+ or MSVC 2022 / GCC 11+ | — | compile |
| **protobuf** (+ `protoc`) | `PROTOBUF_DIR` | control protocol |
| **FFmpeg** (LGPL, with `avdevice`) | `FFMPEG_DIR` | camera, mic, screen, encode/decode |
| **libdatachannel** | `DATACHANNEL_DIR` | **WebRTC media** (calls / screen share) |
| Opus | `OPUS_DIR` (optional on Linux: pkg-config) | audio codec prefer |
| webrtc-audio-processing 1.x | `APM_DIR` (optional on Linux: pkg-config) | AEC / NS |

When qmake cannot locate libdatachannel, the app logs the following warning during calls.

```text
RtcPeer built without libdatachannel (set DATACHANNEL_DIR)
```

Remote audio, video and screen sharing require libdatachannel on both the client and the server.

Each `*_DIR` must be an **install prefix** that contains:

```text
PREFIX/
  include/     # headers
  lib/         # .lib / .a / import libs
  bin/         # .dll / .so / tools (protoc, ffmpeg DLLs…)
```

---

## 2. Choose app mode (multi-instance)

Edit **`config/common.pri`**:

```qmake
QM_APP_MODE = development   # allow 2 clients on 1 PC
# QM_APP_MODE = production  # single-instance only
```

Or run without rebuild:

```bat
QtMeetClient.exe --dev
QtMeetServer.exe --dev
```

---

## 3. Windows (MinGW) — recommended path for this project

Defaults already in `.pri` if you use the same folders:

| Var | Default in repo (if env empty) |
|---|---|
| `FFMPEG_DIR` | `D:/Apps/FFmpeg_9_Mingw/install_mingw` |
| `PROTOBUF_DIR` | `D:/Apps/protobuf_21_mingw` |

Change those paths or set env vars to match your machine.

### 3.1 Qt

1. Install [Qt Online Installer](https://www.qt.io/download).
2. Select **Qt 6.8+** with **MinGW 64-bit**, modules: Qt Multimedia, Qt Quick, Qt Quick Controls, Qt Network, Qt SQL, Qt Widgets.
3. In Qt Creator: open `QtMeet.pro`, pick the MinGW kit.

### 3.2 FFmpeg — build DLL + import libs (MinGW)

Need a **shared** build with **libavdevice** (dshow / gdigrab).

```bat
set PATH=C:\Qt\Tools\mingw1310_64\bin;%PATH%
git clone https://git.ffmpeg.org/ffmpeg.git ffmpeg && cd ffmpeg

REM MSYS2 or Git Bash recommended for ./configure
./configure --prefix=/d/Apps/FFmpeg_9_Mingw/install_mingw ^
  --enable-shared --disable-static ^
  --enable-avdevice --enable-dxva2 --enable-d3d11va ^
  --disable-doc --disable-debug
mingw32-make -j%NUMBER_OF_PROCESSORS%
mingw32-make install
```

Result:

```text
install_mingw\
  include\libavcodec\...
  lib\avcodec.dll.a   (and friends)   ← link libs
  bin\avcodec-*.dll                   ← runtime DLLs
```

```bat
set FFMPEG_DIR=D:\Apps\FFmpeg_9_Mingw\install_mingw
```

QtMeet post-link copies `bin\*.dll` next to the exe when `FFMPEG_DIR` is set.

**Easier:** download a MinGW shared FFmpeg build that already has `include/`, `lib/`, `bin/` and only set `FFMPEG_DIR`.

### 3.3 protobuf

```text
D:\Apps\protobuf_21_mingw\
  bin\protoc.exe
  include\google\protobuf\...
  lib\libprotobuf.a   (or .lib)
```

```bat
set PROTOBUF_DIR=D:\Apps\protobuf_21_mingw
```

Protobuf ≥ 22 also needs Abseil; either use 21.x or set `PROTOBUF_LIBS` to the full link line.

### 3.4 libdatachannel (required for calls)

For the Qt MinGW kit use the matching compiler from Qt and the **MINGW64** OpenSSL import libraries. Mixing UCRT64 DLLs into this build can prevent the applications from starting. The following PowerShell commands assume Qt's MinGW, CMake and Git are on PATH and MSYS2 has `mingw-w64-x86_64-openssl` installed.

Run these commands from the repository root for a fresh checkout. The included libjuice patch applies to libdatachannel v0.23.2. It sends a one-byte wakeup and limits the Windows polling delay to 100 ms so a lost loopback notification cannot stall ICE negotiation for a minute.

```powershell
git clone --branch v0.23.2 --depth 1 --recurse-submodules https://github.com/paullouisageneau/libdatachannel.git build/libdatachannel-src
git -C build/libdatachannel-src/deps/libjuice apply "$PWD/config/libjuice-windows-poll.patch"
$prefix = "$PWD/build/rtc-deps".Replace('\','/')
$ssl = "C:/msys64/mingw64"
New-Item -ItemType Directory -Force "$prefix/openssl-headers" | Out-Null
Copy-Item "$ssl/include/openssl" "$prefix/openssl-headers/" -Recurse -Force
cmake -S build/libdatachannel-src -B build/dc-build -G "MinGW Makefiles" `
    -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=$prefix" `
    "-DOPENSSL_INCLUDE_DIR=$prefix/openssl-headers" "-DOPENSSL_ROOT_DIR=$ssl" `
    "-DOPENSSL_SSL_LIBRARY=$ssl/lib/libssl.dll.a" "-DOPENSSL_CRYPTO_LIBRARY=$ssl/lib/libcrypto.dll.a" `
    -DBUILD_SHARED_LIBS=ON -DNO_EXAMPLES=ON -DNO_TESTS=ON -DNO_WEBSOCKET=ON `
    -DWARNINGS_AS_ERRORS=OFF -DENABLE_WARNINGS_AS_ERRORS=OFF -Dsctp_werror=OFF
cmake --build build/dc-build --parallel 6 --target install
$env:DATACHANNEL_DIR = $prefix
```

The isolated include directory keeps the Qt compiler's own system headers first. Re-run qmake and rebuild the libraries and both applications after changing the dependency. The Windows build also checks `build/rtc-deps` when no other prefix is configured. For a standalone deployment, pass `--force-openssl` and the client and server QML directories to `windeployqt`. Keep the FFmpeg, libdatachannel and OpenSSL runtime DLLs and the development certificates alongside the binaries.

### 3.5 Opus (optional but recommended)

```bat
set OPUS_DIR=C:\libs\opus
```

If unset, FFmpeg’s Opus may still be used for some paths; native Opus helps the RTC encoder.

### 3.6 webrtc-audio-processing (optional)

```bat
set APM_DIR=C:\libs\webrtc-audio-processing
```

If unset on Windows you get a qmake warning; calls still run without AEC.

### 3.7 Qt Creator — Build Environment

**Projects → Build → Build Environment → Add:**

| Name | Example value |
|---|---|
| `FFMPEG_DIR` | `D:\Apps\FFmpeg_9_Mingw\install_mingw` |
| `PROTOBUF_DIR` | `D:\Apps\protobuf_21_mingw` |
| `DATACHANNEL_DIR` | `C:\libs\libdatachannel-mingw64` or the local `build/rtc-deps` prefix |
| `OPUS_DIR` | `C:\libs\opus` |
| `APM_DIR` | `C:\libs\webrtc-audio-processing` |

Then **Run qmake** and **Rebuild All**.

### 3.8 Verify

Start client; log should **not** contain:

```text
RtcPeer built without libdatachannel
```

You should see something like:

```text
QtMeetClient mode: development (multi-instance)
```

---

## 4. Linux

```bash
# Qt via distro or online installer
sudo apt install build-essential qt6-base-dev qt6-declarative-dev \
  qt6-multimedia-dev libprotobuf-dev protobuf-compiler \
  libavformat-dev libavcodec-dev libavdevice-dev libavfilter-dev \
  libswscale-dev libswresample-dev libavutil-dev \
  libopus-dev libwebrtc-audio-processing-1-dev

# libdatachannel — build & install, then:
export DATACHANNEL_DIR=/usr/local   # or your prefix
# FFmpeg/Opus/APM can use pkg-config if *_DIR unset
```

```bash
cd qt-meet
mkdir -p build && cd build
qmake ../QtMeet.pro
make -j$(nproc)
```

Binaries: `build/bin/QtMeetServer`, `build/bin/QtMeetClient`.

---

## 5. Build (any OS)

```bat
cd qt-meet
mkdir build
cd build
qmake ..\QtMeet.pro
mingw32-make
```

Outputs:

- `build/bin/QtMeetServer.exe` (or `QtMeetServer`)
- `build/bin/QtMeetClient.exe` (or `QtMeetClient`)

TLS certs are copied next to the server from `server/certs/`.

---

### Automated tests on Windows

After building both applications, run these commands from the root of the same shadow build. Set `$source` to the repository root if the build directory is elsewhere. Use the same Qt kit and build configuration as the applications.

```powershell
$source = (Resolve-Path ..).Path
New-Item -ItemType Directory -Force tests | Out-Null
Push-Location tests
qmake -o Makefile.client "$source/tests/client.pro"
mingw32-make -f Makefile.client -j5
qmake -o Makefile.admin "$source/tests/admin.pro"
mingw32-make -f Makefile.admin -j5
Pop-Location
$env:QT_QPA_PLATFORM = "offscreen"
$env:QT_QUICK_BACKEND = "software"
$env:QT_QPA_FONTDIR = "$env:WINDIR/Fonts"
.\bin\ClientTests.exe
.\bin\AdminTests.exe
```

The tests run local services with temporary data and exercise the QML views. Set `QTMEET_SNAPSHOTS=1` to save PNG previews in the working directory. Tests cover seeking over HTTP, cancelling transfers, Opus, H.264 encoding and decoding, and receiver feedback. With libdatachannel enabled, the client test exchanges RTP through the server, injects gaps at the receiver and checks automatic recovery. The admin test checks viewer feedback for a local channel. Test physical microphones, cameras and screen sharing separately.

### Automatic video quality

Deploy the updated server and clients together. Open the signal bars during a call or meeting to see the current video target and the recent packet loss, jitter and received video rate. **Automatic quality** is on by default. The slider sets the video ceiling in kbps. Turning the switch off uses the selected fixed target. Audio, protocol overhead and file transfers use additional bandwidth.

Receivers report unique RTP packets, outstanding gaps after reordering, jitter, delay growth and delivered bytes once per second. The server maps the stream identifier to the publisher. A publisher uses a single encode, so the worst active path can lower quality for everyone watching it. Live channels also honor the lowest requested viewer limit and the server limit.

| Video target in kbps | Encoded size | Maximum fps |
|---|---|---|
| 200–399 | 426 × 240 | 8 |
| 400–799 | 640 × 360 | 10 |
| 800–1799 | 854 × 480 | 15 |
| 1800–3199 | 1280 × 720 | 24 |
| 3200 and up | 1280 × 720 | 30 |

The sender cuts its target by 45% at 10% loss or 180 ms of added delay. It cuts by 22% at 3% loss or after two intervals with at least 35 ms of jitter or 60 ms of added delay. Reductions are spaced at least two ticks apart. Four clean reports allow an increase of 20% or 100 kbps, whichever is greater, up to the selected ceiling. Missing feedback holds the network estimate. A reported video gap also requests a fresh keyframe.

### Renderer and H.264 performance

QtMeet selects the Qt Quick renderer once, before the first window. On Windows it checks whether a hardware Direct3D 11 device can be created. On Linux it checks an offscreen OpenGL context. Failed checks select software rendering. Explicit Qt backend variables take precedence. Set `QT_QUICK_BACKEND=software` before launch to test the CPU renderer.

The client runs an in-memory 720p H.264 benchmark on a background thread. The server runs its own check when it starts a local video broadcast. Ordinary calls only need forwarding. It uses generated frames and never accesses a camera or microphone. It checks that a candidate can encode a live bitstream and decode it successfully. The decoder timing includes transferring hardware frames to system memory and preparing Qt video frames. The fastest measured working encoder and decoder can be on different devices. The call still uses H.264 on the wire. Check the application log for timings in microseconds per frame.

The quality panel shows the active renderer, system CPU load and recent processing times in milliseconds per frame. The receive time is the highest active stream average. With automatic quality enabled, two busy intervals can lower the processing ceiling. The limits account for frame processing time, system CPU usage of at least 90%, or less than 384 MiB of available memory. Ten light intervals allow a step up. Each receiver can request a lower ceiling even with zero packet loss. A receiver's cap expires after three reporting intervals without renewal. A decoder keeps at most three access units in flight and requests a keyframe after overflow.

For a manual check, watch the signal bars on the sending client while varying the available capacity on a test network. Verify that loss or rising delay lowers the target, that the receiving video continues across a resolution change, and that quality recovers after the load subsides. Repeat while sharing a screen.

## 6. Run a 1-PC test (2 clients)

1. Ensure `QM_APP_MODE = development` in `config/common.pri` (or use `--dev`).
2. Start **one** server → Library → pick hosted folder → Service → Start.
3. Start **client A** → register/login.
4. Start **client B** → register/login.
5. Call A ↔ B; try **Share screen**.

Ports used:

| Port | Role |
|---|---|
| TCP 7400 | control (TLS + protobuf) |
| TCP 7401 | HTTP media |
| UDP 40000–40100 | WebRTC |

---

## 7. Common problems

| Symptom | Fix |
|---|---|
| `RtcPeer built without libdatachannel` | Set `DATACHANNEL_DIR`, re-run qmake, rebuild `qmrtc` + apps |
| Missing `avcodec-*.dll` | Set `FFMPEG_DIR`; DLLs should copy to `bin/`, or copy manually |
| `protoc` not found | Set `PROTOBUF_DIR` so `bin/protoc` exists |
| Second client exits immediately | Use `development` mode or `--dev` |
| Opus / h264_mf warnings | Encoder/path issues; WebRTC still needs libdatachannel first |
| Screen share UI OK, remote black | Almost always missing libdatachannel |

---

## 8. Quick checklist

- [ ] Qt 6 MinGW kit selected  
- [ ] `FFMPEG_DIR` points at FFmpeg with `include/` + `lib/` + `bin/`  
- [ ] `PROTOBUF_DIR` has `bin/protoc`  
- [ ] `DATACHANNEL_DIR` set and DLLs next to exe  
- [ ] `QM_APP_MODE = development` for two clients  
- [ ] qmake + full rebuild  
- [ ] Log has no “without libdatachannel”  
