# Windows x64 publishing

The Qt 6.11.1 kit and the packaged native libraries require 64-bit Windows. The [supported Qt Windows targets](https://doc.qt.io/qt-6.11/windows.html) start at Windows 10 version 1809 on x64. Windows 7 and 32-bit Windows cannot run this installer or binaries.

For 1.0.7, back up the database and attachment directory together. Update the server before the clients. The server migrates SQLite and PostgreSQL to schema version 7 on startup. To roll back, restore the backup along with the older binaries. Use matching clients for group pictures, read-only permissions, unread counts and owner handover requests. On first start the upgraded server creates **Admin news** and subscribes approved users. See the [bot API guide](BotAPI.md) before provisioning integration keys. The API shares the media HTTP port but accepts only loopback clients.

Install the Qt 6.11.1 MinGW 64-bit **SDK** with Qt Quick, Quick Controls, Multimedia, Network, SQL (SQLite and PostgreSQL drivers), SVG, qmake and windeployqt. Select the MinGW 13.1.0 64-bit toolchain in the same Qt installation. A checkout of the Qt source code alone cannot run qmake or compile C++. The Windows build uses the bundled libraries in [vendor/win64](../vendor/win64/README.md). The publish step runs offline.

## Publish 1.0.7 on the development PC

From the folder containing `QtMeet.pro`, run the following in PowerShell. This uses the Qt kit at `D:\Background\Qt` and builds both applications before packaging them. Change the version for the next release.

```powershell
.\packaging\Publish.ps1 -Version 1.0.7 -Jobs 6
Get-Content .\build\publish\SHA256SUMS.txt
```

For a quick check without installing, launch `build/release/stage/Server/QtMeetServer.exe` and `build/release/stage/Client/QtMeetClient.exe` from their respective directories. Close other running instances first. Do not distribute the development `bin` directory or copy existing data, configuration files or private keys into the release.

## Build with a different Qt kit

Open PowerShell in the project root. Use the paths to your own Qt kit and compiler.

```powershell
.\packaging\Publish.ps1 -QtRoot C:\Qt\6.11.1\mingw_64 -MinGW C:\Qt\Tools\mingw1310_64 -Version 1.0.7 -Jobs 6
```

With the original D drive kit, running `.\packaging\Publish.ps1` uses the local defaults. Use a short project path without spaces. Use a fresh build directory if changing Qt kits. The script runs qmake and MinGW in production mode, checks the PostgreSQL payload hash, deploys the Qt and native runtimes separately for each application, compiles the installers and prints SHA-256 hashes.

| Output | Purpose |
| --- | --- |
| `build/publish/QtMeet-Setup-1.0.7.exe` | Offline installation of Client, Server or both, including optional PostgreSQL |
| `build/release/stage/Client` and `Server` | Self-contained application folders for pre-installation tests |

Use `-StageOnly` to skip the installer compiler or `-SkipBuild` to redeploy an existing production build. Each run archives previous deployment folders under `build/release/previous-*`. Those folders can be removed after verification. Keep test databases, development certificates and sign-in data outside staging. The setup files are unsigned. Before external distribution, review the included dependency notices, sign the executables and installers with your organization's code-signing certificate, and test installation on a clean Windows machine.

## Setup behavior

The single offline wizard requires administrator privileges. Select **Client only**, **Server only** or **Client and server**, a location and optional desktop shortcuts. Setup installs the apps in separate subfolders. It checks for the combined package and for previous standalone copies of the selected apps. Close running copies and use Windows Installed apps to uninstall the existing product before reinstalling. Back up the server data and database first.

- The client enables **Start with Windows** in Settings for the current account.
- The server uses SQLite by default. PostgreSQL is optional and initially unchecked. Setup checks the PostgreSQL registry keys, installed services and listeners on TCP 5432. Detection or an inconclusive check disables the optional install. Setup checks again before starting the included PostgreSQL wizard. The database wizard has its own location and password prompts.
- For PostgreSQL, create a database and login role, stop the QtMeet service and use **Settings → Database settings → Test → Initialize → Save**. See [database configuration](../README.md) for password and migration details. Removing QtMeet leaves PostgreSQL installed.
- An installed server without configured certificate paths creates a local self-signed identity under its data directory on first launch. Preserve that directory across restarts. For managed deployment configure a trusted certificate for the server's LAN name and address. Each installed server needs its own private key.

## Server recovery and activity

In production, the first `QtMeetServer.exe` monitors a worker process. An unexpected exit restarts the worker after 2, 4 and 8 seconds. Five minutes of uptime resets the retry count. The service resumes only if it was running. Normal Quit, a stopped service and `--dev` do not trigger automatic startup. This covers worker exits while the monitor is running. It does not start the server after Windows restarts.

Open **Service → Server activity** for hourly totals today or daily totals for the past week or month. Requests include incoming protocol messages and parsed HTTP requests, including the bot API. They exclude media packets. The server stores hourly counts and unexpected exits in `activity.ini` under its data directory. An abrupt exit can lose the last second of buffered requests. To edit the TCP signaling, HTTP media and UDP media ports, stop the service, use **Settings → Server ports** and restart the service.

## Chat data

Client contacts, notes and pinned order are local to an account and server on this device. Enter a birthday in **Settings** as `MM-DD` or leave it blank. The server sends eligible chat partners a reminder on the day without sending them the date field. The reminder follows message notification settings. Clear history keeps the chat in the list. Delete removes it until a new message arrives. Both apply to your account unless you explicitly choose both sides. These actions hide history and revoke access through the chat. They do not erase server backups, previously downloaded copies or stored blobs.

Emoji artwork, search data and reaction validation are packaged offline. Keep `client/emoji/`, `client/qml/components/EmojiData.js` and `server/reactions.txt` in version control. See [emoji credits and licenses](../client/emoji/LICENSE.txt).

## Git and local files

Keep `packaging/`, `config/`, `docs/`, `.gitattributes` and the complete `vendor/win64/` tree in version control. This includes executable build tools, import libraries, runtime DLLs and five PostgreSQL installer parts. The vendor exception in `.gitignore` keeps the offline kit available on fresh checkouts. Avoid adding locally generated keys, runtime channel URLs, user databases or installers. The existing tracked development certificates in `server/certs/` are for tests only.

```powershell
git status --short
git ls-files --others --ignored --exclude-standard vendor/win64
git check-ignore build/publish/QtMeet-Setup-1.0.7.exe data/channels.json accounts/example/index.sqlite
```

The vendor check should print nothing. The last command should print all three paths. Retrieve the installers and checksum manifest from `build/publish/` separately from the source checkout.

## Release verification

Check all four sharing sources under **Share screen** in a call or meeting. Try a reverse drag, cancel with Esc and confirm the green outline disappears on stop. Check the layout with one display positioned to the left of the primary. The [sharing guide](../README.md#share-a-screen-in-a-call-or-meeting) explains the options.

Use both updated applications for the new audio selector. In **Server → Channels → Add endpoint**, analyze a test feed with multiple programs, check the pairings, preview one channel and choose **Listen**. Add a second audio track and save the group. Reopen it and confirm the order. Have two viewers select different audio tracks, then switch one while the other keeps listening. Check **Service → Host network** for one minute during playback. See the [input and network guide](Streaming.md).


Check the sign-in screen and database settings in a clean Windows profile. Try the duplicate installer with the first copy installed. Check server setup with 5432 free and occupied. Verify voice and computer audio on separate devices, native title-bar snapping, fullscreen restoration and concurrent sessions on a Windows desktop. The automated offscreen suites exercise the controllers and views, including a second call, independent players, chat gestures, reaction persistence, network inputs and PostgreSQL.
