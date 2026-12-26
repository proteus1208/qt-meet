# Windows x64 publishing

The Qt 6.11.1 kit and the packaged native libraries require 64-bit Windows. The [supported Qt Windows targets](https://doc.qt.io/qt-6.11/windows.html) start at Windows 10 version 1809 on x64. Windows 7 and 32-bit Windows cannot run this installer or binaries.

See the [Windows compatibility review](WindowsCompatibility.md) for the binary dependencies, hardware constraints and options for older PCs.

## Upgrade or reinstall 1.0.20

1. Stop the server, exit all three apps including their tray icons and take a restorable backup. Preserve the active `server.ini`, the entire configured data directory, any external TLS key and certificate, and files referenced by live channels. The normal profile is `%APPDATA%\QtMeet\QtMeetServer` with a `data` subfolder. Check for a custom `--config` path and `dataDir`. For PostgreSQL, take a database backup separately with the database administrator's usual tools. Keep the backup outside the installation and data folders.
2. If the combined QtMeet package is installed, uninstall it after taking the backup. Install the server first. Add the client and Streaming Server on the computers that need them. Each standalone installer uses its own folder, upgrade check and uninstall entry. Future upgrades of the same standalone app reuse its installation folder.
3. Confirm the original database and data directory. The current source applies pending migrations through schema 25. Use matching builds for all three apps. See [the storage guide](Storage.md) before upgrading a server with existing uploads. If the data itself was deleted, restore the matching database, attachments and configuration first. An empty database creates a blank installation. Changing SQLite to PostgreSQL selects another database and does not transfer existing records.
4. Start the service to apply pending migrations before it opens network listeners. To do this separately while stopped, use **Storage → Choose database → Set up or migrate** and check the reported version. Save any intended connection changes. Schema 14 adds a gift-sender index. A system upgrading from before version 13 also clears the legacy role label `Member` on ordinary accounts, including explicitly assigned labels with that exact text.
5. Verify that a known account, older messages, a file and channel settings are available. Update the clients before using separate presentation cards. Make a test call with both cameras active, share a window, turn the camera off and back on, then stop sharing. The screen should stay visible throughout the camera changes.

### Database safety and future changes

For an existing, older SQLite file, the server first writes a consistent database snapshot including committed WAL data to `backups/qtmeet.db.v<version>-<UTC>-<id>.sqlite` beside the database. Allow space for this copy and protect the backup folder like the database. The snapshot excludes attachments and settings. PostgreSQL requires your own backup. Migration runs under a SQLite write lock or a PostgreSQL transaction advisory lock. A failed SQL step rolls back the pending batch and prevents startup. Fix the logged cause, close and reopen the connection, and retry. A newer database or an unversioned nonempty database is rejected.

For the next schema change, append a numbered, named step to `migrations(bool pg)` in [StorageManager.cpp](../server/storage/StorageManager.cpp). Keep the earlier statements and version numbers unchanged. Use transactional SQL on both engines and include any dialect-specific work in that step. The runner reads SQLite `PRAGMA user_version` or PostgreSQL `qtmeet.schema_version` and records each newly applied step in `schema_migrations`. Databases from older releases retain their version baseline without invented historical timestamps. Exercise fresh creation, an older version with real rows, a forced failure, retry, a second startup and refusal of a newer version. See `AdminTests::upgradeSafety` in [the server tests](../tests/tst_admin.cpp).

### Previous release checks for 1.0.19

Both staged apps opened with isolated profiles using the Qt offscreen platform. The server also started on loopback and created a fresh schema 18 SQLite database. Both executables contain the project's offline emoji bundle and the crown frame. The build checked the PostgreSQL payload, 121 client binaries and 124 server binaries. The combined setup passed the SHA-256 check. Installation, in-place upgrade and uninstall still need testing on a disposable Windows system.

### Previous migration checks for 1.0.18

The packaged 1.0.17 server created a temporary schema 13 SQLite profile. Starting the 1.0.18 server against that profile twice produced one backup, applied step 14 once, preserved the test message, role, blob, settings and certificate identity, and passed SQLite integrity and foreign key checks. A separate test forced a late SQL failure and checked rollback. A disposable PostgreSQL 17 cluster passed fresh creation and an upgrade from a simulated schema 13 with an existing user. The setup compiler and binary checks ran locally. Test the installation wizard and uninstall sequence on a disposable Windows machine before a fleet rollout.

In **Users**, open **Permissions** to change the account’s role name and creation rights. The role name is a label. Renaming it does not change access for other users. **Groups & channels** includes ownership, membership and Admin news. **Messages** opens a private conversation between Admin and an approved user.

To roll back, restore the backup along with the older binaries. Use matching clients for group pictures, read-only permissions, unread counts and owner handover requests. On first start the upgraded server creates **Admin news** and subscribes approved users. See the [bot API guide](BotAPI.md) before provisioning integration keys. The API shares the media HTTP port but accepts only loopback clients.

Install the Qt 6.11.1 MinGW 64-bit **SDK** with Qt Quick, Quick Controls, Multimedia, Network, SQL (SQLite and PostgreSQL drivers), SVG, qmake and windeployqt. Select the MinGW 13.1.0 64-bit toolchain in the same Qt installation. A checkout of the Qt source code alone cannot run qmake or compile C++. The Windows build uses the bundled libraries in [vendor/win64](../vendor/win64/README.md). The publish step runs offline.

## Window and permission checks

- In both apps, drag the blank part of the title bar. Double-click it to maximize and restore. On Windows 11 with Snap enabled, hover over the maximize button and drag the title bar to the top of the screen to check the [system Snap layouts](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/ui/apply-snap-layout-menu). Check the window frame in light and dark mode.
- Under **Users → Permissions**, turn off one creation right for a test user. Open **Groups & channels** on the client and check which types appear in **Create**. Turning both off hides **Create**. Joining existing conversations still follows the owner approval process.
- Right-click an approved user and choose **Send message**. Reply from that account and check **Messages** on the server. A second test account should see neither message. For a public announcement, open **Messages**, select the **+** on the pinned **Admin news** row or **Post news** at the top right, enter the message and click **Publish**. This reaches all approved accounts through **Admin news**.
- Click the main window’s close button to hide it when the system tray is available. Hold **Ctrl** or **Shift** over the button to see a power icon and click to quit completely. Secondary media and call windows close independently.
- In **Meetings**, select the camera and microphone before entering a code or creating a room. Turn each device on to check the local picture and input meter. The preview stops when you leave this page or connect. If another call is active, the next meeting starts muted with video off.

## Quick checks after an update

- **Settings → Frame** appears for Premium accounts with frames enabled. The original laurel is the default. Choose one of 12 designs or upload a transparent PNG. Drag over the preview to move it, use the wheel or slider to scale it, then choose **Save frame**. **Center** resets the position. **My frame** restores the last upload.
- **Chat** supports emoji completion within a word. Type `hello:rocket`, select with the arrow keys and press Tab. Check that the prefix stays intact. A contact ID such as `@river` is underlined while typing. Click it in a sent message to open the profile.
- **Player** uses Space to pause or resume. Left and Right seek five seconds. Up and Down change volume by five percentage points. Check that the pause symbol fades away when playback resumes.
- **Live streams → Streaming servers** pairs another computer for publishing. See [the streaming guide](Streaming.md#publish-devices-from-another-computer) for startup and screen capture.

- **Server → Home** opens the four activity graphs. Select an interval or double-click a graph to expand it. Refresh forces a new calculation before the one-hour cache expires. Active users are the peak number of foreground chat users in each interval. The most active user is ranked by authenticated request count. Network usage measures application traffic and can differ from the Windows network adapter totals.
- **Server → Audit** has separate filters for message history, media, files and recorded call and meeting audio. See [retention and storage](Storage.md#upgrade-and-administration).
- **Client → Settings → Privacy** sets the inactivity timeout in minutes for this account on this device. Zero disables it. Press Ctrl+L to lock immediately. Enter the account password to unlock. This requires a connection to the server. Locked notifications hide the sender and text.
- **Client → Settings** lets you click your avatar to crop a picture with the wheel and pointer, or select an offline emoji. Profile changes are sent immediately. Use **Save** for the remaining preferences.
- **Chats** lets you right-click a person, group or channel and choose **Mark important**. A red counter remains above other windows for unread alerts. Click the counter to open the newest one. Clicking an underlined @username opens the contact card.
- **Huddle** in a group starts a voice meeting. The history card shows the participant count and activity. Leaving the meeting empty ends the huddle. The ended card stays in group history.
- **Transfers** shows progress and cancellation controls across conversations.

## Credit transfers and gift history

In **Chats**, open a contact and select **Send credits**. Confirm the amount the contact will receive. The sender pays the entered amount. The server deducts the fee, rounds it to the nearest hundredth of a credit and credits the remainder to the recipient in one database transaction. The default fee is 2%, so sending 1 credit delivers 0.98. Administrators can choose 0–99% under **Settings → Credit transfer fee**. A transfer needs to deliver at least 0.01 credit. Changing the fee invalidates an open quote. Both accounts receive a private confirmation. A blocked contact cannot send or receive transfers with you.

The contact sidebar shows owned editions, copy counts and the sender and date for gifts received since the upgrade. Other users who can open your contact information can see these gift details. Purchases and pre-upgrade copies have no sender record. The server tracks up to 500 recent receipts for display. When copies leave a collection, untracked copies leave first, followed by the oldest gifts. Reselling an item does not transfer your receipt history. The recipient of a gift sees the most recent sender.

## Credits, Premium and gifts

Back up the whole data directory, including **blobs/collectibles**, with the database. Schema 18 adds last activity times, pin ordering, a reminder marker for each paid Premium period, and the original gift price. For existing gifts, migration uses the server’s current listing price as the best available historical value. Schema 17 adds edits, profile photos, group IDs and invitations, and Free and Premium plan settings. It sets a previously unlimited default attachment folder to 100 GB. See [Storage](Storage.md) to adjust this after migration. Schema 16 also stores attachment folder limits and the user who pinned each message. Back up any additional **QtMeet-blobs** folders listed under **Storage** and restore them at the same paths. Older pins stay visible and do not count toward an individual’s limit because their original actor was not recorded. Upgrade the server first. The 1.0.18 release starts accounts with zero credits and a shared 5 GB allowance. The [schema 15 storage update](Storage.md) increases the network default to 10 GB and introduces separate attachment quotas. The schema 12 upgrade preserves existing 30-day usage periods. No external payment service, currency conversion, blockchain or public wallet is involved. Gift ownership is a count of copies recorded on this server. An edition has a fixed supply and a shared media file.

1. In **Server → Users → Account**, add whole credits after checking the username. Set or clear a public tag, grant extra Premium days, revoke Premium or restore the network allowance. Changes send a private message through Admin news. The server's Audit console can also read these messages.
2. In **Settings → Plans & limits**, set the default GB per 30 days and the early reset price (50 credits by default). Clear the GB field for unlimited data or enter zero to disable metered services. Click a cell to edit it, then press Enter. The same table contains the 30-day Premium price. Start the service before editing these settings. In **Network usage**, choose which chat, folder, channel, call and meeting categories should count and select **Save rules**.
3. In **Pricing & gifts → NFT gifts → Add gift**, choose a PNG, JPEG, GIF, MP4, WebM or MOV. Enter the title, supply and price per copy. Select a published edition to update the server's own listing. A listing of zero pauses sales. All signed-in users can preview the artwork.
4. In **Pricing & gifts → Custom emoji**, set a pattern and paste a supported emoji or choose an image. Pictures become small static PNGs. A repeated pattern replaces its prior definition. In the composer, type **:pattern** or search the picker. Image emoji use the current server definition. Removing that definition leaves its text token in old messages.
5. In the client's **Wallet**, review balances, the latest 30 credit entries and usage. Buy from **Marketplace**, then use **Collection → Sell on marketplace** to set a price and the number of owned copies to list. Use **Edit listing** to adjust the offer or select **Unlist** to withdraw it. A crossed-out price is the edition’s original price. The current offer determines what the buyer pays. A sale pays the listed price to the seller, with no fee. Credits for primary issues and Premium leave circulation. Purchases check price, funds and availability together.
6. Premium costs 100 credits for 30 days by default. In **Wallet → My plan**, select **Get Premium** or **Prepay more days**. Each additional period adds 30 days to the current expiry. New purchases show an auto-renewal checkbox, selected by default. Prepayment preserves your previous choice. **Turn off renewal** keeps prepaid days. **End Premium now** ends the plan immediately without a refund.
7. The server checks membership at startup and every 30 seconds. During the final 24 hours, Admin sends one direct message per paid-through date. When the period ends, renewal requires sufficient credits and a price within the amount the user authorized. An administrator grant or revocation disables renewal. Network usage continues to accrue according to the configured rules.
8. Notification effects are packaged in the client. Review the upstream GPLv3 license and attribution in **client/sounds** before distributing a build.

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

## Client and server checks for 1.0.17

1. Open **Live streams → Add endpoint** and analyze the source. Verify the video and audio selections on each channel. For a local video choose **Loop video** instead. See the [streaming guide](Streaming.md) for source lifetime and preview controls.
2. Open **Users → Permissions**. A blank role hides the role tag. Enter a label or insert an emoji. Right-click the tag beside a name in the client to copy it. Emoji text is portable, so copying 🚀 produces `:rocket:` and pasting that into a QtMeet composer restores the symbol. The picker and search run offline.
3. Open **Messages** on the server, choose an approved user and exchange a message. Right-click a bubble to reply, react, pin or copy. Use the paperclip to send a file and the download button to save a received file. When switching databases, stop the server and back up its blob folder too.
4. On the client, enable notifications, switch away from the conversation and send four messages from another account. Check that the three most recent alerts are visible, then click one to open that chat. Turning notifications off clears the stack.
5. Open an image and zoom twice with the pointer away from the center. Check that the point stays in place. In fullscreen the top-right close button closes the viewer.

## Screen sharing in 1.0.16

The updated Windows client adds tile previews, a three-position priority slider, and separate computer audio in calls and meetings. No extra drivers or settings are required. See [Screen and window sharing](Streaming.md#screen-and-window-sharing) for audio scope and version differences.

## Recording in 1.0.15

Update the server and clients together for per-channel recording permissions and visible recording notices. Enable **Allow recording** in **Server → Channels** for each broadcast you want viewers to record. Review the [recording and network guide](Streaming.md#record-a-session) for file location, captured content and limitations.

## Message delivery

The clock means the client is waiting for the server. One check means the server saved the message. Two checks mean another member opened the conversation. In a group, the first reader is enough to turn the indicator into two checks. Timestamps and day separators use the local time zone.

The client keeps pending text, reply IDs and completed attachment references in the account’s local SQLite database until the server confirms receipt. Protect that data directory like your chat history. An interrupted send resumes after the same account signs back in to the same server. The original message ID prevents duplicate delivery and repeat usage charges. If the server rejects a message, the client keeps it marked **Not sent**. Choose **Retry** after resolving the problem or use the trash icon to remove it locally. An unfinished file upload still uses the separate transfer controls.

## Chat search and audit history

- Use **Chats** to search by name, message text, attachment name or channel ID. For example, type `#42` and choose **Channels**. Selecting an unjoined channel opens its membership page. Its messages remain private until approval.
- Press **Ctrl+F** in a chat or select the magnifier in its header to search that conversation. Select a match to show it in context and highlight the row for two seconds. Use **Load earlier messages**, **Load newer messages** or **Back to latest** for a longer conversation. Pinning a message or selecting its pinned banner also jumps to the message. Results exclude deleted messages and history cleared for your account.
- In the running server's **Audit** page, select **All conversations** or find a conversation by title, participant name or ID. Search by message, author, username or attachment name. Chats appear in order of recent activity. Select a bubble to see the full text and timestamps. **Deleted or cleared only** includes one-sided and two-sided clears. Use **Refresh** to include new activity.

**Retention notice.** Inform users and restrict access to the local server console, database and backups before deploying this version. Administrators can read direct, group, channel and meeting messages. Clearing chat history changes its visibility for the selected users. Starting with schema 8, deleting messages or entire channels and groups preserves the original text, attachment names, author ID and timestamps in the server database. There is no automatic expiry. Audit does not keep a separate copy of file contents. Text and rooms erased before this upgrade cannot be recovered. Only the server console can query the audit archive.

### Message reactions

Right-click a message to see six quick reactions. Scroll over the strip for more, or use the chevron to expand the picker in place. Scroll horizontally through the category and face shortcuts with the wheel. Click the magnifier or type to search, then press Enter to send the first result. Selecting your current reaction again removes it. Recent choices stay in the current chat window until you sign out. All symbols and search terms come from the bundled offline catalog.

## Publish 1.0.20 on the development PC

From the folder containing `QtMeet.pro`, run the following in PowerShell. This uses the Qt kit at `D:\Background\Qt` and builds all three applications before packaging them. Change the version for the next release.

```powershell
.\packaging\Publish.ps1 -Version 1.0.20 -Jobs 6
Get-Content .\build\publish\SHA256SUMS.txt
```

For a quick check without installing, launch `build/release/stage/Server/QtMeetServer.exe` and `build/release/stage/Client/QtMeetClient.exe` from their respective directories. Close other running instances first. Do not distribute the development `bin` directory or copy existing data, configuration files or private keys into the release.

## Build with a different Qt kit

Open PowerShell in the project root. Use the paths to your own Qt kit and compiler.

```powershell
.\packaging\Publish.ps1 -QtRoot C:\Qt\6.11.1\mingw_64 -MinGW C:\Qt\Tools\mingw1310_64 -Version 1.0.20 -Jobs 6
```

With the original D drive kit, running `.\packaging\Publish.ps1` uses the local defaults. Use a short project path without spaces. Use a fresh build directory if changing Qt kits. The script runs qmake and MinGW in production mode, checks the PostgreSQL payload hash, deploys the Qt and native runtimes separately for each application, compiles independent Server, Client and Streaming Server installers and writes all three SHA-256 checksums to `build/publish/SHA256SUMS.txt`.

| Output | Purpose |
| --- | --- |
| `build/publish/QtMeetClient-Setup-1.0.20.exe` | Client only |
| `build/publish/QtMeetServer-Setup-1.0.20.exe` | Server with optional PostgreSQL |
| `build/publish/QtMeetStreamingServer-Setup-1.0.20.exe` | Streaming Server for paired device and desktop feeds |
| `build/release/stage/Client`, `Server` and `StreamingServer` | Self-contained application folders for pre-installation tests |

Use `-StageOnly` to skip the installer compiler or `-SkipBuild` to redeploy an existing production build. Each run archives previous deployment folders under `build/release/previous-*`. Those folders can be removed after verification. Keep test databases, development certificates and sign-in data outside staging. The setup files are unsigned. Before external distribution, review the included dependency notices, sign the executables and installers with your organization's code-signing certificate, and test installation on a clean Windows machine.

## Setup behavior

Run the offline wizard for the app you need with administrator privileges. Choose the location and optional shortcut. To run multiple apps on the same PC, use separate folders. Follow the [upgrade steps](#upgrade-or-reinstall-1020) for existing installations. Only the main server installer includes PostgreSQL.

- Install the main server first. Schema 23 adds Premium avatar frames. Update clients after migration so custom frames are supported on both ends.
- Open **Live streams → Streaming servers** to create a pairing code. On the publishing PC, connect with the server address, TCP port and pairing code. Select a camera or **Entire screen** for video and a microphone or **Computer audio — default output** for sound. Check the selections before publishing.
- In the Streaming Server startup settings, **Start with Windows** launches the installed app at sign-in. **Resume live channels on launch** is a separate opt-in for saved connections. It reconnects and publishes only the channels left running at exit. Use **Disconnect** to turn off automatic publishing.

- The client enables **Start with Windows** in Settings for the current account.
- The server uses SQLite by default. PostgreSQL is optional and initially unchecked. Setup checks the PostgreSQL registry keys, installed services and listeners on TCP 5432. Detection or an inconclusive check disables the optional install. Setup checks again before starting the included PostgreSQL wizard. The database wizard has its own location and password prompts.
- For PostgreSQL, create a database and login role, stop the QtMeet service and use **Storage → Choose database → Test → Set up or migrate → Save**. See [database configuration](../README.md) for password and migration details. Removing QtMeet leaves PostgreSQL installed.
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
git check-ignore build/publish/QtMeetClient-Setup-1.0.20.exe data/channels.json accounts/example/index.sqlite
```

The vendor check should print nothing. The last command should print all three paths. Retrieve the installers and checksum manifest from `build/publish/` separately from the source checkout.

## Release verification

Check all four sharing sources under **Share screen** in a call or meeting. Try a reverse drag, cancel with Esc and confirm the green outline disappears on stop. Check the layout with one display positioned to the left of the primary. The [sharing guide](../README.md#share-a-screen-in-a-call-or-meeting) explains the options.

Use both updated applications for the new audio selector. In **Server → Channels → Add endpoint**, analyze a test feed with multiple programs, check the pairings, preview one channel and choose **Listen**. Add a second audio track and save the group. Reopen it and confirm the order. Have two viewers select different audio tracks, then switch one while the other keeps listening. Check **Service → Host network** for one minute during playback. See the [input and network guide](Streaming.md).


Check the sign-in screen and database settings in a clean Windows profile. Try the duplicate installer with the first copy installed. Check server setup with 5432 free and occupied. Verify voice and computer audio on separate devices, native title-bar snapping, fullscreen restoration and concurrent sessions on a Windows desktop. The automated offscreen suites exercise the controllers and views, including a second call, independent players, chat gestures, reaction persistence, network inputs and PostgreSQL.

### Initial database selection

A fresh Windows server installation with no saved configuration or existing local database tries the PostgreSQL database `qtmeet` on `127.0.0.1:5432` as user `qtmeet`. Configure this account and its credentials before starting if PostgreSQL is required. If the initial connection fails, QtMeet selects SQLite and saves that selection on successful startup. Existing profiles and migration failures never trigger an automatic database switch. Use **Storage → Choose database** to check or change the connection.
