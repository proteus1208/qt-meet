# QtMeet - Offline Communication Suite

A Qt 6 / QML client-server application for closed, offline networks (multiple routed subnets, no internet, no cloud services). Windows and Linux.

## Features

- **Users**: register / login, user search, presence (online, busy, in call)
- **Chat** supports direct and meeting messages, unread badges, image paste, a virtualized history and a searchable contact list. The Shared panel groups images, videos and web links.
- **Preferences** includes light and dark themes and message notifications. Notifications work while the signed-in client is running, including in the system tray.
- **Server administration** includes account approval and password resets. New accounts are automatically accepted by default.
- **Calls** support voice, video and screen sharing. Open the signal bars during a call to see receiver feedback, set a video bitrate limit or switch to a fixed target.
- **Meetings**: create a meeting, others join with a short code (5-20 participants)
- **Files** lets clients browse a shared directory tree, preview images, PDFs and videos, stream media and save downloads.
- **Media** uses FFmpeg with file, camera, microphone and RTSP sources. QtMeet benchmarks H.264 encoding and decoding separately and adjusts video resolution and frame rate for processing load and network congestion.

## Stack

| Layer | Choice |
|---|---|
| UI | QML (Qt Quick) with a C++ core |
| Framework | Qt 6.8 LTS: quick, qml, multimedia, network, sql, concurrent |
| Build | qmake (`.pro` / `.pri`) |
| Control protocol | Google protobuf over TLS (`QSslSocket`), length-prefixed frames |
| Real-time media | libdatachannel (WebRTC), server-side SFU, no STUN/TURN needed |
| Codecs / media | FFmpeg (LGPL build), Opus, H.264 |
| Audio processing | webrtc-audio-processing (echo cancellation, noise suppression, gain) |
| File streaming | Own HTTP server (`QTcpServer`) with HTTP Range requests |
| Storage | Server SQLite on a dedicated thread, per-account client SQLite media index and disk previews |

## Signing in

- **Save login** remembers the server, port, username and password after a successful sign-in. Clear it on the login screen to forget this profile. To replace the saved password, type the new one and sign in again.
- **Auto sign-in** enables Save login and signs in once when the app starts. It also reconnects after an unexpected disconnect. Signing out leaves the login screen open for the current launch.
- Windows stores one encrypted record per client configuration under the local data folder. Linux builds with libsecret use the desktop secret service. The client checks the saved server certificate before sending remembered credentials. If it changes, verify the server before entering the password again.
- Temporary connection failures and unsuccessful meeting joins retry after 5, 10, 15 seconds and so on up to 60 seconds between attempts. Use **Retry now** or **Cancel**. Editing the login details or meeting code stops a pending retry. Incorrect passwords and accounts awaiting approval require manual action.
- **Start with Windows** in Settings is a disabled preview for the installer release.

## Chat, transfers and playback

Click the smiley or press **Ctrl+.** in a direct chat, call or meeting. Browse a category or search by keyword. Select an emoji or press Enter to insert the first search result at the cursor. Press Escape to dismiss the picker. Recent choices are kept in memory while the chat panel is loaded.

Press **Ctrl+V** in the composer to preview a copied image. Press Enter to send it or use the remove button to discard it. The Shared panel indexes received messages and loaded history. Use **Load earlier items** for older pages. Select a file in **Files** for a preview, then use Play or Download. Click the player to pause or resume, double-click for full screen, and press Escape to return. The timeline shows buffered ranges when supplied by the media backend. Some backends report only buffer fullness or playback status.

- Each client account has a directory under the application’s local data folder, keyed by server address, port and user ID. Set `QTMEET_DATA_DIR` to override the base folder. The SQLite index stores attachment metadata and shared links. Derived PNG previews are cached separately with a 256 MiB budget. Image and first-page PDF previews accept sources up to 32 MiB.
- Pasted images use a temporary outgoing folder. Uploads are staged under the server blob directory in `.partial`. The server verifies size and SHA-256 before publishing the file and its database record. Cancelling a transfer or disconnecting releases its partial file.
- Downloads use a temporary file in the destination directory. The client publishes a completed download under a unique name. Saved downloads are independent of the preview cache. Use **Transfers** to track or cancel simultaneous transfers.

### PDF previews on Windows x64

Run the following command from the repository root after building. It copies the PDFium DLL and license notices alongside the executable. The first run requires uv and network access to obtain the pinned runtime. Later runs reuse the local build cache. Python is unnecessary on deployed machines.

~~~powershell
.\config\Install-PdfPreview.ps1 -Destination build\check\bin
~~~

When distributing the app include the PDFium DLL, its license folder, Qt SQL and the SQLite driver. When PDFium is absent other file types and PDF downloads still work.

## Architecture

```mermaid
flowchart LR
  subgraph clientApp [Client]
    Qml[QML UI] --> Controllers[C++ controllers and models]
    Controllers --> NetClient[NetworkClient]
    Controllers --> CallEngine
    Controllers --> Player[MediaPlayer]
  end
  subgraph serverApp [Server]
    ConnMgr["ConnectionManager (N network threads)"] --> Dispatcher["Dispatcher (handler pool)"]
    Dispatcher --> Services
    Services --> Storage["StorageManager (SQLite thread)"]
    Services --> Sfu["SFU"]
    HttpMedia["HttpMediaServer"]
  end
  NetClient -->|"TLS + protobuf"| ConnMgr
  CallEngine -->|"WebRTC UDP"| Sfu
  Player -->|"HTTP range"| HttpMedia
```

All media goes through the server, so clients never connect to each other directly. Between subnets only these server ports need to be reachable:

| Port | Purpose |
|---|---|
| TCP 7400 | control channel (login, chat, signaling, file upload) |
| TCP 7401 | HTTP media (hosted folder, attachments) |
| UDP 40000-40100 | WebRTC media |

## Project layout

```
QtMeet.pro              root project (subdirs)
config/                 shared .pri files and third-party library settings
proto/                  messages.proto -> qmproto (static lib)
common/                 qmcommon: framing, config, logging, ids, resource monitor
media/                  qmmedia: FFmpeg helpers (source, decoder, encoder, scaler,
                        resampler, muxer, HW detection, clock, player, capture)
rtc/                    qmrtc: WebRTC peer, RTP (de)packetizers, jitter buffer, AEC
server/                 QtMeetServer
  net/                  ConnectionManager, NetWorker, Connection, SessionRegistry
  dispatch/             Dispatcher, IHandler, RequestContext
  services/             Auth, User, Chat, File, Meeting, Folder services
  storage/              StorageManager (single SQLite owner)
  streaming/            Sfu, HttpMediaServer
  admin/, qml/          admin window (hosted folder, online users)
client/                 QtMeetClient
  core/                 NetworkClient, FileTransfer, CallEngine
  controllers/          Session, Chat, Call, Explorer (QML singletons)
  models/               list models for QML
  qml/                  pages and components
Reference/              design plan (local only, git-ignored)
```

## Building

**Full install guide (FFmpeg, libdatachannel, env vars, 1-PC test):** see [`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md).

### Requirements

- Qt 6.8+ with Qt Multimedia, Qt Quick Controls, Qt Network
- C++17 compiler (MSVC 2022, MinGW 13, GCC 11+)
- protobuf (protoc + library)
- FFmpeg (LGPL build), libdatachannel, Opus, webrtc-audio-processing 1.x

### Library locations

Set install prefixes (each containing `include/` and `lib/`) as environment variables. On Linux, FFmpeg, Opus and webrtc-audio-processing fall back to pkg-config when unset.

| Variable | Library |
|---|---|
| `PROTOBUF_DIR` | protobuf (also `bin/protoc`) |
| `PROTOBUF_LIBS` | optional link override (protobuf >= 22 also needs abseil libs) |
| `FFMPEG_DIR` | FFmpeg |
| `DATACHANNEL_DIR` | libdatachannel |
| `OPUS_DIR` | Opus |
| `APM_DIR` | webrtc-audio-processing |

### Build

```
mkdir build && cd build
qmake ../QtMeet.pro
nmake            # MSVC
# mingw32-make   # MinGW
# make -j        # Linux
```

Output: `build/bin/QtMeetServer` and `build/bin/QtMeetClient`.

## Running

```
QtMeetServer [--config server.ini] [--headless]
QtMeetClient [--config client.ini]
```

The server opens an admin window to choose the hosted folder and start / stop the service; `--headless` runs it as a console service.

## Status

| Step | Content | State |
|---|---|---|
| 0 | Module structure, protocol, class prototypes, QML skeleton | done |
| Prep | Dev TLS certs (`server/certs`), FFmpeg + protobuf defaults | done |
| 1 | TLS framing, login/register, online presence, admin user list | done |
| 2 | SQLite storage, persistent users, full user search with live presence | done |
| 3 | Chat and file sharing | done |
| 4 | FFmpeg helpers and media player | done |
| 5 | Hosted folder streaming | done |
| 6 | 1:1 calls via SFU | done |
| 7 | Group meetings | done |

See [Reference/COMPLETION_PLAN.md](Reference/COMPLETION_PLAN.md) for the full completion roadmap.

### Phase 1 quick test

1. Run `QtMeetServer` and click **Start server**. For a local test, leave the client address at `127.0.0.1` and the port at `7400`.
2. Open two instances of `QtMeetClient --dev`.
3. Choose **Create account** in each window and register different usernames.
4. In the server window, open **Users** and check that both people appear.

See [automated tests](docs/DEVELOPMENT.md#automated-tests-on-windows) for the headless client and admin suites.

### Phase 2 quick test

Users are stored in SQLite at `<dataDir>/qtmeet.db` (default on Windows: `%APPDATA%/QtMeet/QtMeetServer/data/qtmeet.db`). Passwords are PBKDF2-SHA256 hashed. Delete the file to reset all accounts.

1. Register users A and B, then stop and restart the server.
2. Sign in as A. On the main page, open **People** (or type in **Search people...**): every registered user is listed; typing `b` filters to B, shown with a grey (offline) dot.
3. Sign in as B in a second client. B's dot in A's list turns green without refreshing.
4. Registering an existing username (any letter case) fails with a conflict error (code 5).
5. Clicking a user shows them in the conversation header with live presence.

### Phase 3 quick test

Chat and attachments use the control TLS channel; downloads use HTTP on port 7401 (`/files/<fileId>?t=<session_token>`).

1. Sign in as A and B. On A open **People**, select B, send a text message — B sees it live; **Chats** lists the conversation.
2. Restart the server, sign in as A again, open the chat — history reloads from SQLite.
3. Attach a small file (paperclip). A shows upload progress; B gets a file bubble and can download it (saves to the system Downloads folder).
4. Sending the same file again is deduplicated by sha256 (instant FileDone).

### Phase 4 quick test

Requires FFmpeg shared libs (`FFMPEG_DIR` or pkg-config).

1. Sign in → open **Files** → **Open local media** and pick a local video or audio file.
2. PlayerPage: Play / Pause / Stop / seek / volume; video appears in `VideoOutput`, audio through the default output device.
3. Go back to **Files** and verify that playback stops.

### Phase 5 quick test

1. On `QtMeetServer`, choose a folder containing media under **Library**, then select **Start server**.
2. Client: Sign in → **Files** — listing loads from `DirListReq`.
3. Enter a folder, open a video/audio file — playback uses `http://<server>:7401/hosted?path=…&t=<session_token>` with HTTP Range seek.
4. Paths with `..` are rejected; empty hosted folder yields a clear error.

### Phase 6 quick test

Requires libdatachannel (`DATACHANNEL_DIR`) and UDP 40000–40100 reachable to the server.

1. Sign in as A and B on two clients.
2. A: **People** → select B → **Voice call** or **Video call**.
3. B: incoming CallView → **Accept** (or **Decline**).
4. Both sides: mute / camera / hang up; media flows client ↔ server SFU (not peer-to-peer).

### Phase 7 quick test

1. Open **Meetings**, enter a meeting name and choose **New meeting**. Use **Copy code** to share the code.
2. On the second client, open **Meetings**, enter the code and select **Join meeting**. Both participants should appear in the grid.
3. The microphone and camera start off unless selected before entry. Check that microphone and camera changes reach the other client and that **Leave** removes the participant.

## Licensing notes

Use an LGPL build of FFmpeg (no `--enable-gpl`; prefer hardware encoders or OpenH264 over libx264) and link Qt dynamically under LGPL, or use commercial licenses.
