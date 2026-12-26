# Attachment storage and network limits

## Account defaults

| Account | Attachment storage | Maximum single upload | Network allowance |
| --- | ---: | ---: | ---: |
| Standard | 3 GB | 3 GB | 10 GB every 30 days |
| Premium | 15 GB | 15 GB | Unlimited |

These are decimal units. One GB is 1,000,000,000 bytes. Open **Settings → Plans & limits** to edit both tiers side by side, including prices, network allowances, storage, pins, name emoji and the Premium frame. Leave network or pin fields empty for unlimited use. Zero disables that allowance. **Storage → Storage limits** also controls the cleanup policy. Uploads still count toward the sender’s storage limit even when the traffic is free.

### Choose what counts

Open **Network usage** in the server sidebar. Switch a category on for **Counted** or off for **Free**, then select **Save rules**. Changes apply to future transfers and leave the current cycle’s usage intact. Existing grouped exemptions carry over. Changing the price or the allowance preserves the switches.

| Control | Traffic covered |
|---|---|
| Text messages | Message text sent in ordinary chats |
| Pictures / Chat videos / Files & voice messages | Three separate controls for attachment uploads and downloads, including playback |
| Folder videos / Other folder files | Two separate controls for hosted video and all other hosted files |
| Live channels | Live channel media and channel previews |
| Calls / Meetings | Independent controls for direct calls and meeting media |

Direct admin chat and its attachments, sign-in and presence updates stay free. Premium starts with unlimited network usage. An account at its limit can still use free services.

Clients can open **Wallet → My plan** to check both balances. A network reset does not delete files. Removing files does not refund transferred bytes. Usage is tracked on both plans. The active plan determines the cutoff.

## Attachment folders

The default attachment directory starts at 100 GB. Schema 17 applies this to previously unlimited default directories and keeps any explicit numeric quotas. You can select **Use all available disk space** to remove the limit again.

Open **Storage → Folders → Add folder** on the running server. Select a writable directory and choose a limit in decimal GB. QtMeet creates a dedicated **QtMeet-blobs** subfolder for attachments and temporary uploads. Each row shows the folder’s committed usage and quota along with the host disk’s free space and capacity. Folders on one disk share that disk’s free space. A quota does not reserve disk space.

- **Edit limit** changes capacity without moving or deleting existing attachments. Set **0 GB** to stop new allocations in a folder. Select **Use all available disk space** to remove the folder cap.
- New attachments go to the most recently added available folder with enough room for the entire file. The original **blobs** folder is the last fallback and starts uncapped. Set its limit to zero to use only custom storage.
- Identical content reuses its stored copy. The server rechecks the folder cap before saving a new record. A simultaneous upload or a reduced limit can cause the transfer to fail at completion.
- Back up every configured folder alongside the database. Keep the same paths and grant the server account access after reinstalling. The Library and shop artwork are managed separately.

## What happens on upload

- The server rejects a file larger than the whole account limit before accepting its contents. Free disk space must also accommodate the temporary upload. If the user is over the limit after a downgrade or settings change, the next accepted upload brings their account back within the limit.
- Identical content counts once per owner. Each message keeps its attachment name. Replacing a local file and sending it again creates a separate attachment. A new version consumes additional space when its content differs.
- The server checks the quota again on completion. It first removes unreferenced content, then the oldest uploads, until the new file fits. Resending identical content makes that content recent. A limit of 3 GB with 2.6 GB used and an incoming 1 GB file requires freeing at least 600 MB. The server removes whole files.
- Quota removal is immediate, even when scheduled cleanup is off. Every affected message keeps its caption and a notice with the filename, removal reason and UTC time. A file already downloaded to another device remains on that device.
- The file record, quota evictions and transfer charge commit together. Another owner’s copy is preserved. Physical removal runs after commit only when the same content has no remaining file record. The server queues retries if an open download prevents removal.

## Scheduled and manual cleanup

The default schedule checks once shortly after server start and every 15 minutes. Select **Storage → Review cleanup** to inspect the estimate and confirm manual cleanup. Manual cleanup uses the same time periods and rechecks current references. The amount freed can differ from the preview if files are shared, in use, or changed since preview.

| Situation | Default behavior |
| --- | --- |
| Last participant leaves a new meeting | The room closes immediately. Its chat, reactions, read markers, audit records and meeting-only files are removed. The server rejects late uploads. This runs even with scheduled cleanup disabled. |
| A meeting file also appears in another conversation | The other conversation keeps its attachment. Files already saved by users and recordings on their devices remain available. |
| A message is deleted or both parties clear a direct chat | The last unused attachment enters a 24-hour grace period. Clearing one side leaves the other person's access intact. |
| An upload completes but no message uses it | Its file record is eligible after 24 hours. |
| Transfer cancelled or disconnected | Temporary files normally disappear immediately. A later server process can remove stale partial uploads after the grace period. |
| Administrator permanently deletes a group or channel | The existing whole-space deletion process removes unique attachments immediately. |
| Server library, gifts, emoji and backups | Outside the attachment cleanup policy. |

The Storage page groups attachment bytes by media type. Each distinct content hash appears once in the chart. Owner totals can therefore add up to more than the chart. The disk-space figure covers the entire volume. The page flags less than 10% free. Keep a separate backup. The unused-file grace period provides no user-facing restore operation.

## Upgrade and administration

Schema 21 adds the peer transfer fee. It applies to new transfers only.

Schema 24 adds multi-group handles and a parent relationship for new groups and channels. A new parent owns its child conversations. Members join and leave them together. Legacy folder links keep their original permissions. If a legacy room handle collides with a login, migration keeps the login and clears only that room’s optional handle. Its owner can set a new one. Account names, group, channel and multi-group handles are checked together. Live channels use the reserved `live-` prefix and newly paired streaming servers use `station-`.

Schema 23 adds the avatar frame selection and the last custom frame to the user profile. The server validates incoming PNG dimensions and stores the frame separately from the avatar photo. Clients cache the portrait by account and revision. Selecting another design keeps the custom frame for the account holder. Other users receive only the active selection when requesting a portrait. Premium expiry hides the frame without deleting its settings.

Schema 22 converts existing wallet balances and ledger entries to integer hundredths in one migration. Plan and marketplace prices remain whole credits. Home shows current circulation and period totals. Transfers and secondary sales move coins between accounts, so only their fees count as spending. Primary gifts, Premium and paid quota resets also remove coins from circulation.

The migration adds organization and admin fields, a reply index, and multi-group folders. Folder membership never grants access to individual chats. Private chats stay hidden from nonmembers. Update the client and server together before using fractional transfers or chat navigation.

The server keeps call and meeting audio in the data directory under `audio-audit`. Keep this folder outside any shared library and limit filesystem access to server administrators. **Audit → Call & meeting audio** reads the local files. Choose a user ID and session ID to locate the speaker. Each inbound Opus stream has its own Ogg file. Files become playable on disconnect or rotation after 30 minutes of streaming. An hour-by-hour cleanup and a startup sweep remove recordings older than 30 days. This audio sits outside attachment quotas. A continuous 32 kb/s stream needs approximately 346 MB per day before container overhead. Allow space for simultaneous speakers. Ending a temporary meeting removes its chat independently.

Schema 20 makes new meeting chats temporary. After a crash the server removes abandoned temporary rooms when it starts on the same TCP port. Previously stored meeting history keeps its old retention policy. Meeting chats stay out of the client's regular chat history and searches. Each meeting panel uses a temporary cache for image thumbnails, video posters and voice notes. Closing the meeting window removes this cache, clears its transfer list entries and cancels any incomplete transfers for that meeting.

The **Notice board** page lets administrators publish and revise notices. The previous header announcement becomes a notice on upgrade. Back up the database with the notice assets in `blobs/notices`. Deleting a notice removes its attachments. Client access requires a signed-in session.

**Statistics** shows requests, peak active chat users and unexpected exits. The server keeps hourly aggregates and caches each chart for an hour. Older installations may have already discarded records beyond their previous 31-day window.

Schema 15 migrates SQLite and PostgreSQL. An existing 5 GB network setting changes to 10 GB, including an explicitly chosen value of exactly 5 GB. Other configured values are preserved. Existing closed meetings and unlinked uploads receive a fresh retention window at migration. Open chats keep their attachments. Existing over-limit accounts are trimmed on their next accepted upload.

Follow the [backup procedure](Publishing.md#upgrade-or-reinstall-1018) before updating the server. Deploy the matching client to receive live removal notices. Keep the database, data directory and blob store together. Use a dedicated data directory per database. The server checks references in the active database only. It does not scan arbitrary untracked files for deletion. Audit history for permanent chats keeps text and filenames. Restore the matching database and files from a backup if the contents are needed later.

## Returning to the free plan

At expiry, cancellation or revocation, the free network and attachment limits take effect. Downgrading alone does not delete files. Subsequent uploads and scheduled cleanup follow the usual retention rules. Existing network usage in the current 30-day cycle still counts.

The server removes excess message pins for the account in each conversation, preserving the user’s saved order. Each client also keeps the top pinned chats in its own local order. The free limit defaults to three. Administrators can change it in **Settings → Plans & limits**. The Premium frame disappears and the plan’s name emoji setting applies.

## Presence

The server records the last time a user entered or left an active chat window. A focused Chats or People page, or a visible chat panel in the focused call or meeting, counts. Signing in and background connections alone leave the user offline. A heartbeat keeps each active window session current. A missing heartbeat expires after 75 seconds on the next 10-second check. Blocking hides last activity in both directions. Typing indicators expire independently for each sender and conversation and are never stored in history.

## Using the new chat and account controls

- Choose **Users → Permissions** to grant or revoke Admin news publishing. The Admin tag follows this permission. A free-form role name cannot grant publication rights. The server account carries the Super Admin tag.
- In **Chats → + → New multi-group**, enter a unique name, choose visibility, and search for initial members. Open the multi-group to create its groups and channels. The owner manages membership in one place. Private multi-groups are invitation only. Public ones appear in **Find multi-groups**. Deleting the parent leaves its children private with their current memberships.
- Choose a month and day in Settings for birthday reminders. Other approved users receive the reminder on that date. Blocked accounts are excluded. Clear the date to opt out.
- **Wallet → Marketplace** groups offers by gift and lets you sort sellers by price within each edition. **Collection** displays each owned copy, with a price tag on listed copies. The server stores a price and listed quantity per seller and edition.
- Right-click a message and choose **View thread**. Replies stay in the original chat. Click a date in that chat to jump to the first visible message on another day. The calendar uses the device time zone.
- Under **Live streams**, select the ID beneath a channel name to change it. In the client, click the ID in **Live channels** to copy it and paste it in a chat. IDs use the **@live-** prefix. Renaming a channel ID invalidates previous links. The viewer shows the audience count.
- In **Audit**, the **All** tab combines messages, attachments and available call and meeting audio. **Chat** shows the conversation. **Media & files** filters to attachments. **Meetings & calls** plays the individual audio tracks.
- In **Home**, **Total coins** is the current wallet balance across all accounts. Added and spent cover the chosen period. Select **Refresh** to recalculate before the one-hour cache expires.

## Member profiles and activity in schema 25

- In **Users → Account → Badges**, add a title, text, photos and files to an award. Only the server administrator can edit awards. Signed-in members can read them on profiles. The recipient sees their own badges under **Wallet → My plan**. Back up the shared `blobs/notices` folder with the database. These attachments use server storage and are exempt from member storage and transfer limits.
- **Settings → Activity levels** sets the XP weights for the whole network. Level 1 starts at zero. Moving from level *n* to the next level costs 100 × *n* XP. The default rates are 20 XP per active chat hour, 10 per metered GB and 5 per coin spent on purchases or fees. The transferred principal is excluded. Level 3 to 4 takes 300 XP, equivalent to 15 hours, 30 GB or 60 coins. Contributions add together. Changing rates recalculates existing progress from recorded history. Active chat time is sampled every 15 seconds starting with this version.
- **Network usage** refreshes the current cycle for each member every five seconds. An unlimited account's bar is relative to the largest usage in the list. **Storage → Choose database** opens connection settings. Database size is cached for one minute.
- In a multi-group, the owner can add a member as a tab. Selecting that tab opens a private conversation with the member. Admin news and direct messages to Admin also have separate tabs. The contents of direct conversations stay separate from group history.
- Open a notice to move it earlier or later. The order controls both the board and the client window title.

### Two-year inactivity cleanup

Back up the database, attachments and configuration before upgrading. On upgrade, existing accounts receive a fresh two-year window because previous builds did not track all sign-ins. Signing in or remaining connected counts as use. The maintenance task skips online accounts and service identities. It checks up to 100 expired accounts per pass at startup and every 15 minutes.

Expiry releases the username, returns owned gifts to server inventory, and removes the account, direct conversations, the member's messages and uploaded files. A stored blob remains if another file still references it. Rooms with other members stay available for an administrator to transfer to a new owner. A deleted multi-group's surviving rooms become independent. Existing backups and local copies are separate from server cleanup.
