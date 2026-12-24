# Windows x64 publishing

The Qt 6.11.1 kit and the packaged native libraries require 64-bit Windows. The [supported Qt Windows targets](https://doc.qt.io/qt-6.11/windows.html) start at Windows 10 version 1809 on x64. Windows 7 and 32-bit Windows cannot run this installer or binaries.

For 1.0.12, back up the database and attachment directory together. Update the server before the clients. The server migrates SQLite and PostgreSQL to schema version 12 on startup.

Existing accounts keep permission to create both groups and channels. In **Users**, open **Permissions** to change the account’s role name and creation rights. The role name is a label. Renaming it does not change access for other users. **Groups & channels** includes ownership, membership and Admin news. **Messages** opens a private conversation between Admin and an approved user.

To roll back, restore the backup along with the older binaries. Use matching clients for group pictures, read-only permissions, unread counts and owner handover requests. On first start the upgraded server creates **Admin news** and subscribes approved users. See the [bot API guide](BotAPI.md) before provisioning integration keys. The API shares the media HTTP port but accepts only loopback clients.

Install the Qt 6.11.1 MinGW 64-bit **SDK** with Qt Quick, Quick Controls, Multimedia, Network, SQL (SQLite and PostgreSQL drivers), SVG, qmake and windeployqt. Select the MinGW 13.1.0 64-bit toolchain in the same Qt installation. A checkout of the Qt source code alone cannot run qmake or compile C++. The Windows build uses the bundled libraries in [vendor/win64](../vendor/win64/README.md). The publish step runs offline.

## Window and permission checks

- In both apps, drag the blank part of the title bar. Double-click it to maximize and restore. On Windows 11 with Snap enabled, hover over the maximize button and drag the title bar to the top of the screen to check the [system Snap layouts](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/ui/apply-snap-layout-menu). Check the window frame in light and dark mode.
- Under **Users → Permissions**, turn off one creation right for a test user. Open **Groups & channels** on the client and check which types appear in **Create**. Turning both off hides **Create**. Joining existing conversations still follows the owner approval process.
- Right-click an approved user and choose **Send message**. Reply from that account and check **Messages** on the server. A second test account should see neither message. For a public announcement, click **Post news** at the top right of any server page, enter the message and click **Publish**. This reaches all approved accounts through **Admin news**.
- Click the main window’s close button to hide it when the system tray is available. Hold **Ctrl** or **Shift** over the button to see a power icon and click to quit completely. Secondary media and call windows close independently.
- In **Meetings**, select the camera and microphone before entering a code or creating a room. Turn each device on to check the local picture and input meter. The preview stops when you leave this page or connect. If another call is active, the next meeting starts muted with video off.

## Credit transfers and gift history

In the client, select a person in **People** and choose **Send credits** in the chat header or their profile. Check the recipient and amount before sending. A transfer subtracts and adds the same number of whole credits in a single database transaction. Both accounts receive a private confirmation. A blocked contact cannot send or receive transfers with you.

The contact sidebar shows owned editions, copy counts and the sender and date for gifts received since the upgrade. Other users who can open your contact information can see these gift details. Purchases and pre-upgrade copies have no sender record. The server tracks up to 500 recent receipts for display. When copies leave a collection, untracked copies leave first, followed by the oldest gifts. Reselling an item does not transfer your receipt history. The recipient of a gift sees the most recent sender.

## Credits, Premium and gifts

Back up the whole data directory, including **blobs/collectibles**, with the database. Upgrade the server first. Accounts start with zero credits and a shared 5 GB allowance. The schema 12 upgrade preserves existing 30-day usage periods. No external payment service, currency conversion, blockchain or public wallet is involved. Gift ownership is a count of copies recorded on this server. An edition has a fixed supply and a shared media file.

1. In **Server → Users → Account**, add whole credits after checking the username. Set or clear a public tag, grant extra Premium days, revoke Premium or restore the network allowance. Changes send a private message through Admin news. The server's Audit console can also read these messages.
2. In **Settings → Network allowance**, set the default GB per 30 days, the early reset price (50 credits by default) and any free services. Clear the GB field for unlimited data or enter zero to disable metered services. Set the Premium price in **Plans & gifts → Plans & limits**. Start the service before editing these settings.
3. In **Plans & gifts → NFT gifts → Add gift**, choose a PNG, JPEG, GIF, MP4, WebM or MOV. Enter the title, supply and price per copy. Select a published edition to update the server's own listing. A listing of zero pauses sales. All signed-in users can preview the artwork.
4. In **Plans & gifts → Custom emoji**, set a pattern and paste a supported emoji or choose an image. Pictures become small static PNGs. A repeated pattern replaces its prior definition. In the composer, type **:pattern** or search the picker. Image emoji use the current server definition. Removing that definition leaves its text token in old messages.
5. In the client's **Wallet**, review balances, the latest 30 credit entries and usage. Buy from **NFT market**, then use **Collection** to set a price and the number of owned copies to list. A sale pays the listed price to the seller, with no fee. Credits for primary issues and Premium leave circulation. Purchases check price, funds and availability together.
6. Premium costs 100 credits for 30 days by default. A purchase is one-time. The user can enable or cancel renewal and choose a name emoji under **My plan**. A higher price than authorized or insufficient funds ends renewal. An administrator grant or revocation also disables renewal. Premium bypasses monthly caps while active. Its use still appears in monthly totals.

### How usage is counted

**Wallet → My plan** shows the remaining data and local refresh date. It refreshes every 15 seconds while open. The next cycle starts automatically after 30 days. **Reset now** spends credits, discards unused data and starts a new cycle immediately. Admin resets are free. Users who run out can still sign in, receive status updates, use free categories and message Admin directly using the wallet shortcut.

| Category | Metered data |
| --- | --- |
| Chat | UTF-8 text plus completed uploads and attachment downloads, including voice, images and video. Each image or video counts once as an upload. |
| Folder service | File and stream data queued for delivery, including preview requests and seeks. |
| Live channels | Delivered audio and video for each subscriber, including multicast viewers. |
| Calls and meetings | Media sent and received at the server per participant, with no separate call or meeting count limit. |

GB uses 1,000,000,000 bytes. The counter measures application traffic and excludes transport overhead, marketplace artwork, sign-in and control events. Repeated downloads can count again. Free categories stop adding usage while enabled. A live stream may cross the limit by a final half-second batch before disconnection.

### Manage multiple users

Search **Users**, then use **Select all** to select the matching accounts or check individual rows. **Activate** approves accounts and clears restrictions. **Reset usage** starts a fresh cycle today. **Delete** shows affected groups and channels before any changes. **Skip owners** keeps owners and their conversations. **Delete users and conversations** removes the selected accounts and the groups and channels they own. All copies held by deleted users return to server inventory unlisted, including copies previously offered for sale. The server keeps an inactive author ID and the audit records. Back up the data before deleting accounts.

### Navigation and media

Drag a divider to resize the main menu, people or chat list, folder tree and Shared panel. Double-click a divider to reset its width. Use **+** to start a conversation or create a group or channel with permission. The people icon opens the directory. Visible chat videos loop muted, and leaving the viewport releases the player. Open an image in its own window from chat or Files. The video player marks buffered time ranges when the backend reports them. A separate indicator shows buffer fill when only that value is available.

## Chat search and audit history

- Use **Chats** to search by name, message text, attachment name or channel ID. For example, type `#42` and choose **Channels**. Selecting an unjoined channel opens its membership page. Its messages remain private until approval.
- Press **Ctrl+F** in a chat or select the magnifier in its header to search that conversation. Select a match to show it in context and highlight the row for two seconds. Use **Load earlier messages**, **Load newer messages** or **Back to latest** for a longer conversation. Pinning a message or selecting its pinned banner also jumps to the message. Results exclude deleted messages and history cleared for your account.
- In the running server's **Audit** page, select **All conversations** or find a conversation by title, participant name or ID. Search by message, author, username or attachment name. Chats appear in order of recent activity. Select a bubble to see the full text and timestamps. **Deleted or cleared only** includes one-sided and two-sided clears. Use **Refresh** to include new activity.

**Retention notice.** Inform users and restrict access to the local server console, database and backups before deploying this version. Administrators can read direct, group, channel and meeting messages. Clearing chat history changes its visibility for the selected users. Starting with schema 8, deleting messages or entire channels and groups preserves the original text, attachment names, author ID and timestamps in the server database. There is no automatic expiry. Audit does not keep a separate copy of file contents. Text and rooms erased before this upgrade cannot be recovered. Only the server console can query the audit archive.

## Publish 1.0.12 on the development PC

From the folder containing `QtMeet.pro`, run the following in PowerShell. This uses the Qt kit at `D:\Background\Qt` and builds both applications before packaging them. Change the version for the next release.

```powershell
.\packaging\Publish.ps1 -Version 1.0.12 -Jobs 6
Get-Content .\build\publish\SHA256SUMS.txt
```

For a quick check without installing, launch `build/release/stage/Server/QtMeetServer.exe` and `build/release/stage/Client/QtMeetClient.exe` from their respective directories. Close other running instances first. Do not distribute the development `bin` directory or copy existing data, configuration files or private keys into the release.

## Build with a different Qt kit

Open PowerShell in the project root. Use the paths to your own Qt kit and compiler.

```powershell
.\packaging\Publish.ps1 -QtRoot C:\Qt\6.11.1\mingw_64 -MinGW C:\Qt\Tools\mingw1310_64 -Version 1.0.12 -Jobs 6
```

With the original D drive kit, running `.\packaging\Publish.ps1` uses the local defaults. Use a short project path without spaces. Use a fresh build directory if changing Qt kits. The script runs qmake and MinGW in production mode, checks the PostgreSQL payload hash, deploys the Qt and native runtimes separately for each application, compiles the installers and prints SHA-256 hashes.

| Output | Purpose |
| --- | --- |
| `build/publish/QtMeet-Setup-1.0.12.exe` | Offline installation of Client, Server or both, including optional PostgreSQL |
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

## Chat controls

- Right-click a direct chat to add a contact, edit its local name and notes, block the person, clear history or delete the conversation. **People** puts recent conversations first and keeps saved contacts without messages. Search by name or saved address. Click the avatar for the profile and **Send gift** to send unlisted copies from your collection.
- Right-click a chat to pin it, then use **Move pin up** or **Move pin down**. New messages leave the pinned order intact.
- Right-click a message for quick reactions, the full offline reaction picker and message actions. Approved channel subscribers can react. Only writers can reply or post. Reactions show initials for up to three people and a total for larger groups. Right-click a reaction for the list of names.
- Hold the microphone to record through the default input. Release to review the waveform. Click a position to listen, then use Send or Discard. Recording stops at five minutes. Switching chats discards an unsent recording. Voice messages use mono Opus in Ogg with inline play, pause, seek and download controls. On first play the client buffers voice notes up to 4 MiB in the account’s temporary directory for the current session.

## Chat data

Client contacts, notes and pinned order are local to an account and server on this device. Enter a birthday in **Settings** as `MM-DD` or leave it blank. The server sends eligible chat partners a reminder on the day without sending them the date field. The reminder follows message notification settings. Clear history keeps the chat in the list. Delete removes it until a new message arrives. Both apply to your account unless you explicitly choose both sides. These actions hide history and revoke access through the chat. They do not erase server backups, previously downloaded copies or stored blobs.

Emoji artwork, search data and reaction validation are packaged offline. Keep `client/emoji/`, `client/qml/components/EmojiData.js` and `server/reactions.txt` in version control. See [emoji credits and licenses](../client/emoji/LICENSE.txt).

## Git and local files

Keep `packaging/`, `config/`, `docs/`, `.gitattributes` and the complete `vendor/win64/` tree in version control. This includes executable build tools, import libraries, runtime DLLs and five PostgreSQL installer parts. The vendor exception in `.gitignore` keeps the offline kit available on fresh checkouts. Avoid adding locally generated keys, runtime channel URLs, user databases or installers. The existing tracked development certificates in `server/certs/` are for tests only.

```powershell
git status --short
git ls-files --others --ignored --exclude-standard vendor/win64
git check-ignore build/publish/QtMeet-Setup-1.0.12.exe data/channels.json accounts/example/index.sqlite
```

The vendor check should print nothing. The last command should print all three paths. Retrieve the installers and checksum manifest from `build/publish/` separately from the source checkout.

## Release verification

Check all four sharing sources under **Share screen** in a call or meeting. Try a reverse drag, cancel with Esc and confirm the green outline disappears on stop. Check the layout with one display positioned to the left of the primary. The [sharing guide](../README.md#share-a-screen-in-a-call-or-meeting) explains the options.

Use both updated applications for the new audio selector. In **Server → Channels → Add endpoint**, analyze a test feed with multiple programs, check the pairings, preview one channel and choose **Listen**. Add a second audio track and save the group. Reopen it and confirm the order. Have two viewers select different audio tracks, then switch one while the other keeps listening. Check **Service → Host network** for one minute during playback. See the [input and network guide](Streaming.md).


Check the sign-in screen and database settings in a clean Windows profile. Try the duplicate installer with the first copy installed. Check server setup with 5432 free and occupied. Verify voice and computer audio on separate devices, native title-bar snapping, fullscreen restoration and concurrent sessions on a Windows desktop. The automated offscreen suites exercise the controllers and views, including a second call, independent players, chat gestures, reaction persistence, network inputs and PostgreSQL.
