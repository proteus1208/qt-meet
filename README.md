# QtMeet - Offline Communication Suite

A Qt 6 / QML client-server application for closed, offline networks (multiple routed subnets, no internet, no cloud services). Windows and Linux.

## Features

- **Users**: register / login, user search, presence (online, busy, in call)
- **Chat** supports direct messages, meeting chats, groups and announcement channels, unread badges, image paste, a virtualized history and a searchable contact list. The Shared panel groups images, videos and web links.
- **Preferences** includes light and dark themes and message notifications. Notifications work while the signed-in client is running, including in the system tray.
- **Channel groups** let admins analyze a network endpoint, check program pairings, edit the channel order and preview one selection at a time. Viewers choose between the available audio tracks in the channel window. See the [channel editor guide](docs/Streaming.md#edit-a-channel-group).
- **Server administration** includes a 60-second host network graph, account approval and password resets. New accounts are automatically accepted by default.
- **Calls and meetings** show the camera and shared screen on separate cards that move as participants or presentations change. Open the signal bars during a call to see receiver feedback, set a video bitrate limit or switch to a fixed target.
- **Meetings** use a short join code. Capacity depends on the available links and the client and server hardware.
- **Files** lets clients browse a shared directory tree, preview images, PDFs and videos, stream media and save downloads.
- **Media** uses FFmpeg with file, camera, microphone and RTSP sources. QtMeet benchmarks H.264 encoding and decoding separately and adjusts video resolution and frame rate for processing load and network congestion.

## Stack

| Layer | Choice |
|---|---|
| UI | QML (Qt Quick) with a C++ core |
| Framework | Qt 6.11.1 in the Windows release, with Quick, QML, Multimedia, Network, SQL and Concurrent |
| Build | qmake (`.pro` / `.pri`) |
| Control protocol | Google protobuf over TLS (`QSslSocket`), length-prefixed frames |
| Real-time media | libdatachannel (WebRTC), server-side SFU, no STUN/TURN needed |
| Codecs / media | FFmpeg (LGPL build), Opus, H.264 |
| Audio processing | Audio processing hooks are inactive in this build. Use a headset to reduce echo. |
| File streaming | Own HTTP server (`QTcpServer`) with HTTP Range requests |
| Storage | Server SQLite or PostgreSQL on a dedicated thread, per-account client SQLite media index and disk previews |

## Storage and network limits

Standard accounts receive 3 GB of attachment storage and 10 GB of network usage every 30 days. Premium accounts receive 15 GB of storage and unlimited network usage. The server removes older attachments as new uploads need space. Use **Storage → Folders** to allocate attachment space across server disks. Read the [storage and retention guide](docs/Storage.md) before upgrading.

## Server setup

In **Server → Settings**, enable **Multicast video on this LAN** for networks that carry IPv4 multicast. It is off by default. Eligible meeting and live channel video switches to one encrypted group stream when two or more receivers confirm the route. Voice, direct calls, unconfirmed receivers and older clients keep WebRTC. The independent **Channel processing** setting controls whether idle channels run.

See [Network inputs and LAN capacity](docs/Streaming.md) for adding a provider feed, configuring delivery across subnets, checking packet loss and estimating concurrent meetings.

SQLite is the default. For PostgreSQL, provision an existing database and a role that can create the qtmeet schema. In **Server → Settings → Database settings**, stop the service before saving or initializing. Select PostgreSQL, enter the connection details and use **Test** to check connectivity. **Set up or migrate** creates or upgrades the tables in that database. **Save** selects the backend for the next start. Switching backends leaves existing users, messages and attachment records in the original database. Server startup automatically applies schema migrations within the selected database. See the [backup and upgrade guide](docs/Publishing.md#upgrade-or-reinstall-1018) and [Windows compatibility review](docs/WindowsCompatibility.md). Keep the server data directory with its blobs and channels.json when moving a deployment.

On Windows, Save protects the PostgreSQL password with DPAPI for the current Windows account and exact connection settings. Leave the field blank to reuse it, or select Forget saved password to remove it. Test and Set up or migrate do not save credentials. Other platforms keep typed passwords only for the current process. For an alternative, use libpq's password file at `%APPDATA%\postgresql\pgpass.conf` under the server account. The verification switch enables libpq verify-full. The default prefer mode allows an unencrypted fallback. The Windows runtime needs the matching Qt SQL driver, libpq and its dependencies.

## Signing in

- **Save login** remembers the server, port, username and password after a successful sign-in. Clear it on the login screen to forget this profile. To replace the saved password, type the new one and sign in again.
- **Auto sign-in** enables Save login and signs in once when the app starts. It also reconnects after an unexpected disconnect. Signing out leaves the login screen open for the current launch.
- Windows stores one encrypted record per client configuration under the local data folder. Linux builds with libsecret use the desktop secret service. The client checks the saved server certificate before sending remembered credentials. If it changes, verify the server before entering the password again.
- Temporary connection failures and unsuccessful meeting joins retry after 5, 10, 15 seconds and so on up to 60 seconds between attempts. Use **Retry now** or **Cancel**. Editing the login details or meeting code stops a pending retry. Incorrect passwords and accounts awaiting approval require manual action.
- **Start with Windows** is available in Settings for installed Windows clients. The development build keeps this control disabled.

For a local Windows x64 development build with PostgreSQL 17 installed, run the following with the matching Qt kit on PATH. The normal Qt, MinGW and OpenSSL runtime files must also be available.

~~~powershell
.\config\Install-PostgresRuntime.ps1 -Destination build\check\bin
~~~

## Administration and automations

- Open **Messages → Admin news** at the top of the conversation list. Write directly in the channel or use **+** or **Post news** to compose and publish an announcement. The server automatically subscribes all approved human accounts. Subscribers cannot post, leave or take ownership of this system channel. The administrator can change its picture in **Groups & channels**.
- Open **Settings → Pricing & usage** or **Pricing & gifts → Shop → Edit Premium price** to set the 30-day Premium price, early reset price and free data allowance.
- Choose **Network usage** from the server sidebar, **Users** or **Settings**. Switch on each service that should count toward the allowance and choose **Save rules**. Text, pictures, chat videos, other chat files and voice messages, folder videos, other folder downloads, live channels, calls and meetings have independent switches. Direct admin chat, sign-in and presence are always free. Use **Settings → Storage limits** for file retention and storage quotas.
- **Audit** opens each conversation at its first matching message and keeps deleted records marked. Choose **Load newer messages** to continue reading. The chat directory lists recently updated conversations first.
- **Users** and **Automations** show the last 60 seconds of requests per account. The human count excludes media transport, media feedback, chat actions such as typing, and individual file chunks. This measures request volume, not time spent working. Choose **Access** to block, restrict for six hours or restore. Restrictions persist across restarts. Blocking disconnects active clients and revokes media tokens.
- **Automations** issues and rotates bot keys. The [developer guide](docs/BotAPI.md) includes the approval flow and PowerShell examples for messages, history and binary file transfers.

## Compact calls and meetings

Use the small window icon in an active call or meeting title bar. The window stays on top and keeps the microphone, camera or stop-sharing control and leave button. Use the restore icon to return to the previous size. Double-click a participant for fullscreen. On Windows, the apps extend the client area into the native title bar and use system window movement, caption buttons and snapping.

Speaking rings derive from captured and decoded audio frames, with a noise gate, twelve display levels and a maximum of ten updates per second per active source. They use existing streams and do not transmit additional audio or level telemetry.

## Chat, transfers and playback

In **Chats → Groups & channels**, choose **Create** or search by name or owner. Everyone signed in can discover names, owners and counts. A join request stays **Pending** until the owner approves it under **Requests**. An applicant can cancel, and a declined user can apply again. Approved members get the conversation history and attachments.

- In a group, all members can post. In a channel, the owner can grant or revoke writing permission under **Members**. Other subscribers can read, copy and download. Read receipts still work.
- Use the people icon in a conversation to manage membership or leave. Use **Add picture** or **Change picture** as the owner. An 80 × 80 crop is visible in the directory, chat header and conversation list. The small speaker or group glyph identifies the type independently of its picture. Owners can transfer the chat directly or choose **Step down**. With a pending departure, transferring to another approved human member also removes the previous owner. Otherwise the previous owner remains a regular member.
- In the server app, open **Users → Groups & channels** while the service is running. Admins can inspect owners, members and applications, rename, remove members, transfer ownership, archive or restore. Only the owner approves join requests and grants writing access. Archiving hides a conversation and blocks further access until restored. Admins can also permanently delete ordinary groups and channels after confirmation. This removes their membership, history and attachment references. Files still referenced elsewhere, local copies and backups remain. A locked file can remain on disk if cleanup fails.
- These chat channels are separate from live media channels. Send a video with the attachment button. Visible clips start muted. Click a video to open its own player. The controls under the video let you pause, seek or unmute it inline.

Type a colon and part of an emoji name or @ and part of a username. Choose with the arrow keys and Enter or Tab, or dismiss with Escape. Mentions insert text. Right-click a message to reply, copy or pin it. The pin bar opens the first message in your pin order, even outside the loaded history. Use the three lines on the bar to drag messages into order. Drag the pin beside a chat to reorder pinned chats. Standard accounts can pin three chats and three messages per conversation. Premium removes both limits. Ordering stays on this device. Authors can delete their own messages. One check indicates server confirmation. Two indicate that at least one other participant viewed the conversation through that message.

Right-click to pick a reaction or double-click to react with a heart. Pick the same reaction to remove it. Drag vertically across messages to select a range, then start a drag on a selected message to deselect a range. Ctrl-click toggles one message. Ctrl+C copies the selection in conversation order. Escape clears it. Use the draggable scrollbar or Page Up and Page Down to read older messages. Adjust **Settings → Chat scroll speed** from 25% to 250%. Choose **Latest** to return to new messages.

Click the smiley or press **Ctrl+.** in a direct chat, call or meeting. Browse a category or search by keyword. Select an emoji or press Enter to insert the first search result at the cursor. Press Escape to dismiss the picker. Recent choices are kept in memory while the chat panel is loaded. Standard emoji are sent as Unicode text. Custom picture emoji use their text codes. Both the chat and its last-message preview use the same [offline artwork](client/emoji/README.md). Sending an emoji does not create an attachment.

Press **Ctrl+V** in the composer to preview a copied image. Press Enter to send it or use the remove button to discard it. The Shared panel indexes received messages and loaded history. Use **Load earlier items** for older pages. In **Files**, click a tile to select it. Double-click or press Enter to open the folder, media player, image or PDF viewer. PDFs up to 32 MiB support page navigation. Larger PDFs and unsupported formats download. Use the tile’s download button to save any file.

Click the player to pause or resume, double-click for full screen, and press Escape to return. The pale track shows cached ranges. The purple track shows playback progress. Each server media player keeps up to 16 MiB of recently read blocks. When the playback backend supplies no time ranges, the player uses the cached MP4/MOV sample table if available and estimates positions from resident byte ranges for other seekable server files.

**Live channels** shows small stills for visible tiles. The server shares JPEG previews for 12 seconds, limits image conversions to two at a time and probes at most one idle file or network feed at once. Idle cameras and screen captures stay off. Preview traffic follows the channel allowance setting.

- Each client account has a directory under the application’s local data folder, keyed by server address, port and user ID. Set `QTMEET_DATA_DIR` to override the base folder. The SQLite index stores attachment metadata and shared links. Derived PNG previews are cached separately with a 256 MiB budget. Image and first-page PDF previews accept sources up to 32 MiB.
- Pasted images use a temporary outgoing folder. Uploads are staged under the server blob directory in `.partial`. The server verifies size and SHA-256 before publishing the file and its database record. Cancelling a transfer or disconnecting releases its partial file.
- Downloads use a temporary file in the destination directory. The client publishes a completed download under a unique name. Saved downloads are independent of the preview cache. Use **Transfers** to track or cancel simultaneous transfers.

### Concurrent calls and media windows

Calls, meetings, channels, videos and images open in separate windows. Pin a window to keep it on top, drag its title bar to snap it, or use F11 for full screen. Closing a call or meeting window leaves that session. Additional live calls and meetings start with the camera and microphone off. Check the media controls in each window before unmuting.

Double-click the video in a call for fullscreen. Double-click a participant in a meeting to focus that tile in fullscreen. Double-click again or press Escape to return to the grid.

### Share a screen in a call or meeting

Select **Share screen**. Pick a source, review it, then confirm **Start sharing**. The picker itself sends no video.

| Source | What gets shared |
| --- | --- |
| **Area** | Choose **Draw area** and drag on the desktop. Release to review the rectangle and its pixel size. Press Esc or right-click to cancel drawing. **Draw again** replaces the selection. A green click-through border marks the fixed area during sharing. Anything moved into the area can be seen. |
| **Window** | Select an open window to see a local preview. Refresh to find newly opened windows. Closing the shared window ends sharing. |
| **Display** | Choose one display in the layout or list. Its resolution and primary status help identify it. |
| **All displays** | Send the entire desktop as one video, including visible notifications on all connected displays. |

Use the arrow beside **Stop sharing** to change priority without changing the selected source. **Balanced** is the default, **Quality** favors legible documents and code, and **Responsive** favors scrolling and interactive work. Changing the display layout stops desktop sharing. Select a new source to resume. The Windows build uses the bundled gdigrab device for rectangular screen capture. See [FFmpeg screen capture options](https://ffmpeg.org/ffmpeg-devices.html#gdigrab).

On Windows, use **Media settings → Audio input → Computer audio** to capture the default playback output or choose a specific device. Unmute that input to share it. This replaces the microphone and shares everything playing on the selected output, including notifications and other participants. Route meeting audio to another output to prevent echo. Computer audio selection resets when the call ends. Server channels can also use computer audio.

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
    Services --> Storage["StorageManager (SQLite or PostgreSQL)"]
    Services --> Sfu["SFU"]
    HttpMedia["HttpMediaServer"]
  end
  NetClient -->|"TLS + protobuf"| ConnMgr
  CallEngine -->|"WebRTC UDP"| Sfu
  Sfu -->|"Optional SRTP multicast video"| CallEngine
  Player -->|"HTTP range"| HttpMedia
```

All media goes through the server, so clients never connect to each other directly. Clients use the following server ports across subnets. Provider feeds require separate reachability from the server.

| Port | Purpose |
|---|---|
| TCP 7400 | control channel (login, chat, signaling, file upload) |
| TCP 7401 | HTTP media (hosted folder, attachments) |
| UDP 40000-40100 | WebRTC media |
| UDP 40101 | Optional server-to-client multicast video and path checks |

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
  storage/              StorageManager (dedicated database thread)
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

For the Windows x64 kits, use the [offline publish guide](docs/Publishing.md). The project contains the non-Qt libraries and setup tools in `vendor/win64`. A matching Qt SDK and MinGW toolchain are required.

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

By default users are stored in SQLite at `<dataDir>/qtmeet.db` (default on Windows: `%APPDATA%/QtMeet/QtMeetServer/data/qtmeet.db`). Passwords are PBKDF2-SHA256 hashed.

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
