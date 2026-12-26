# Network inputs and LAN capacity

## Publish devices from another computer

Use **QtMeet Streaming Server** on the computer with the capture devices. The main server remains the only address that viewers use. The streaming computer needs an outbound TLS connection to the main server's TCP port, normally 7400.

1. Start the updated main server. Open **Live streams → Streaming servers**, enter a unique computer name, choose **Create code** and copy the code. Treat it as a private publishing credential. It is displayed once and remains valid until revoked.
2. On the capture computer, run **QtMeetStreamingServer.exe**. Enter the main server host, TCP port and pairing code. **Remember on this computer** uses the Windows sign-in protection for the current Windows user. The code also pins the main server certificate. If the main server certificate changes, revoke and pair again.
3. Choose **Add channel** and enter a name. Under **Devices**, choose a camera or capture card and a microphone or computer audio. Select **None** for either source to publish only the other. For screen capture, select **Share screen → Choose screen**. Choose **Area**, **Window**, **Display** or **All displays**, set the priority to Quality, Balanced or Responsive, then select **Publish screen**. **Share computer sound** captures the system default speaker. Restart capture after changing the output device. Stop a channel before editing its sources.
4. In the client, open **Live channels** and use **Streaming servers** to select a computer. The admin can filter the Live streams grid using **Channels** alongside the computer name. The main server controls the shareable ID, recording permission and stream bitrate.
5. **Stop** releases a channel's devices. **Disconnect** stops all its channels and leaves their entries offline. On Windows, closing the window hides the app in the tray when available. Use **Quit** in the tray menu to exit. **Revoke** on the main server disconnects the computer and removes all of its channels.

Each active channel uploads one H.264 and/or Opus stream. The main server forwards encoded packets using the existing channel delivery and usage accounting. In on-demand mode the publisher checks for media first, then releases the capture pipeline until someone joins. An unexpected connection loss triggers retries at five-second intervals. If a selected input stops sending for 15 seconds while required, the channel goes offline. Check whether the device is present or already in use before restarting it.

Install **QtMeetStreamingServer-Setup** on the publishing PC. Use **Startup settings → Start with Windows** for launch at sign-in. With a saved pairing, **Resume live channels on launch** also reconnects and republishes the channels left running when you quit, including all displays and computer audio if selected. A specific window, area or individual display requires a fresh selection after restarting. A closed window can never expand into a desktop share. Stop individual channels to exclude them. Disconnect disables automatic publishing for that pairing.

Build the root **QtMeet.pro** with the usual Qt kit. For a Windows development test run `streamer/Stage.ps1 -Build build/check` from a Qt kit PowerShell session and copy the resulting **StreamingServer** directory to the capture computer. Use `-Destination` to select a new output directory for a subsequent run. This folder includes Qt and media libraries. Keep the main server's private key and data directory on the main server.

## Check a provider feed

Open **Server → Channels → Add endpoint**. Channel configuration and analysis work while the service is stopped. Enter the source, leave **Auto detect** selected and click **Analyze**. A successful probe lists the container, decodable tracks, codecs, resolution or sample rate, and any program and language metadata. Analysis looks for decoder support. Sustained decode speed still depends on the feed and PC.

| What the provider gives you | Start here |
| --- | --- |
| A UDP group and port | `udp://239.1.1.1:5000`. Add `?localaddr=192.168.1.20` using the server's actual interface address on a multi-NIC host. For a unicast listener use `udp://0.0.0.0:5000`. |
| A transport stream on UDP or TCP | Try Auto detect, then MPEG-TS. For a provider listening on TCP use `tcp://provider:port`. |
| RTP and an SDP file | Select **SDP / RTP**, paste the full path to a trusted local .sdp file and keep it there. Dynamic payloads usually need the supplied codec mappings and initialization parameters. Check media and control ports for each track. |
| An RTSP camera or stream | Use the provider's `rtsp://` URL. The reader requests interleaved TCP. |
| An RTMP or RTMPS stream | Enter the full stream URL. Try FLV if necessary. |
| An HTTP or HTTPS URL | Use the provided playlist or full stream. Try HLS or MP4 / ISO BMFF if detection fails. |

Use trusted provider URLs. Embedded usernames and passwords are rejected. Addresses, including query parameters, are saved in the server's channels.json. Avoid secrets in URLs. The [FFmpeg protocol reference](https://ffmpeg.org/ffmpeg-protocols.html) explains transport-specific options.

## Edit a channel group

1. Choose **Live streams → Add endpoint** and click **Analyze**. Each endpoint is identified by its address and input format. The editor uses the provider's program map to group video and audio. Multiple videos without a program map produce separate drafts. A single audio track is shared. With several possible audio tracks, assign them manually. For a single video without a map, check the suggested audio alternatives before saving.
2. Select a channel, rename it, choose a video track and check any number of audio tracks. Choose **Set first** to make one the first choice. A viewer hears one track at a time. Two viewers can listen to different languages. Audio-only and video-only channels also work.
3. Use **+**, the arrows and the trash button to build the lineup. **Edit group** opens all channels at that endpoint. Analyzing an existing group keeps manual choices. **Add missing programs** imports additional programs. **Save group** writes the lineup together. Cancel discards the draft. Remove a group's last channel from the main list.
4. Use **Preview** to watch just the selected channel. Choose an audio track in the preview panel and click **Listen** to unmute. Changing channels starts muted. The meter shows audio activity even when muted. Preview stops after 90 seconds or when the editor closes.

Reanalyzing a changed source keeps assignments that still match a track. Missing tracks are removed from the draft. Review the affected channels before saving. Close the editor to discard changes.

### Loop a local playlist

Choose **Live streams → Loop video** on the server. Select one or more videos. Open **Playlist** to add, remove or reorder files, or enable **Shuffle each cycle**. The first video defines the tracks. Match each video and audio track by its order within its type across the playlist. Review the detected streams, rename the draft and choose **Save group**. Keep all files accessible to the server. If you change the first file, verify the track assignments again.

The server reads one file at a time at playback speed and repeats the playlist. With shuffle enabled the first cycle begins with the reference file. Each later cycle randomizes the entire order. Connected viewers share the same playback position, including when a viewer joins partway through. With **On demand** the reader can stop when the last viewer leaves. **Always on** keeps playback running. Clients receive the channel stream through QtMeet Server.

The preview shares the live reader. It scales video to 480 × 270 at up to 10 displayed frames per second, with only one conversion in progress. Source decoding still costs CPU or GPU time at the original resolution. Alternate audio is encoded once per requested track and sent only to viewers who selected it. Matching inputs share a reader and decode each selected track once. MPEG-TS selections follow the PID through reconnects. Reanalyze if the provider changes PIDs. Other formats use demuxer track indices.

**Service → Host network** plots inbound and outbound Mbps from the server computer's network adapters over the last 60 seconds. The scale follows the higher peak. The Windows graph uses active physical adapters, or active virtual adapters if no physical adapter is up. It excludes loopback and includes other applications. Rates are calculated from byte counter changes and actual elapsed time.

**Always on** keeps the source active. **On demand** releases processing and the last input socket when the final viewer leaves. The first viewer waits for the input to open and find a keyframe. A running channel can still be waiting for input. Check the input status. Each active output channel has its own H.264 and Opus encoders as needed. High-resolution input is resized to a delivery profile. Camera and feed output currently tops out at 1280×720 at 30 fps. This is a transcoder, so a 4K source still costs a full source decode. The reader queues at most one video frame and 16 audio frames per selected track for delivery.

### What “ISO” might mean

The packaged server uses FFmpeg 9.0.2 for network analysis. The Qt Multimedia player can log a different FFmpeg version. A normal MP4 over HTTP passed probing with Auto detect and MP4 / ISO BMFF. “ISO size” alone does not identify the provider's format. Fragmented MP4 may need an initialization segment with `ftyp` and `moov` before media fragments, as described by [W3C's ISO BMFF byte stream specification](https://www.w3.org/TR/mse-byte-stream-format-isobmff/#init-segments). An isolated media fragment, encrypted broadcast or proprietary framing can still fail. Request the playlist, SDP or a short original sample including startup data if analysis fails.

## What the viewer receives

The endpoint belongs to QtMeet Server. After login, a viewer joins by channel ID. The server subscribes that viewer to its own publisher, delivering H.264 video and the selected Opus audio track through the SFU. The client uses the server connection even if it could reach the provider itself. With LAN multicast enabled, eligible viewers can receive a group produced by QtMeet Server. This setting does not hand the original provider group to viewers.

Keep provider addresses out of the public channel name and audio track names. Clients receive the channel name, generic media labels and track names. Server administrators can still see and edit the actual input configuration.

## Record a session

- In **Server → Channels**, use **Allow recording** on the required channel. This defaults to off, including for channels created in older versions. The switch is saved in the server’s channel configuration. Turning it off stops the built-in recorder for connected viewers. Already saved copies remain on their computers. The setting cannot prevent independent screen capture.
- In **Live channels**, start watching, then select **Record**. The client writes the received stream directly to a local Matroska file. It starts at the next video keyframe and follows your selected audio track. Muting playback does not silence the file. Moving the pointer reveals the controls. Double-click the picture or use F11 to change fullscreen mode.
- In a **call or meeting**, select the red recording icon to capture the visible stage, including shared video, and session audio. Incoming audio is captured even with muted speakers. Your input is included only while your microphone or shared-audio input is enabled. Chat panels, menus and unrelated windows are excluded. The stage is captured at up to 1280 × 720 and 15 frames per second. Keep the window visible. Inform participants before recording. Updated clients show who is recording.
- Select **Stop** or the red **REC** indicator to finish. Leaving also ends recording. Look in **Videos → QtMeet** for the local MKV file. Each window owns a separate recorder. The recording does not upload a second stream to the server.

## Route across switches and subnets

The server is the central forwarding point. Use a wired full-duplex link to the switch that connects the subnets. If the switch routes VLANs, check its inter-VLAN paths. With cascaded switches, size each shared uplink separately. Keep the provider input on the server side where practical. Only the server needs to receive the original provider multicast. If it crosses a router, confirm multicast forwarding and group membership on that path. The server's outgoing multicast setting is independent of the provider input.

### Optional LAN multicast

Under **Server → Settings**, turn on **Multicast video on this LAN**. The switch applies to active rooms. It defaults to off, even for older INI files with `transportMode=1` (On demand). The separate INI options are `multicastVideo=true` and `multicastTtl=1` in the server section. A single subnet needs a hop limit of 1. Ordinary layer 2 switches do not add routed hops. For a single routing hop between VLANs, start with 2. Use a larger limit only for additional routed hops.

- Allow UDP 40101 from the media server on participating clients. Groups use the [organization-local IPv4 range](https://www.rfc-editor.org/rfc/rfc2365.html#section-6.2) 239.192.0.0/14. Check IGMP group membership, a working querier and [IGMP snooping](https://www.rfc-editor.org/rfc/rfc4541.html) on the switches. For multiple subnets confirm multicast routing between VLANs. Raising the hop limit alone cannot enable forwarding.
- The server uses its configured IPv4 bind address or the system multicast route. Clients join on the adapter used for the control connection and check the sender address. If a server has several network cards, configure the bind address to match the LAN interface used by the clients. Keep the usual WebRTC ports available for fallback, direct calls and audio.
- The server offers an encrypted group to a meeting of three or more members or a channel with at least two viewers. A video-sized probe repeats about every 900 ms. A viewer becomes eligible after returning its receipt over the control connection. Each video publisher needs two confirmed recipients other than itself to save any copies. Without that threshold the server uses WebRTC.
- A local send failure falls back to individual WebRTC packets. If confirmations stop, the lease expires after about 2.7 seconds. Reports with at least 20 packets and 5% loss or higher temporarily return a receiver to WebRTC. After 15 seconds the group is refreshed. Until confirmation WebRTC remains active. Receivers share sequence and decoder history between paths. WebRTC supports packet retransmissions. Group video uses loss feedback and keyframe recovery.
- This feature is intended for trusted LANs. The server uses [libSRTP](https://github.com/cisco/libsrtp) with a shared per-room key sent over the authenticated user's TLS connection. Group membership changes suspend multicast and rotate keys, as does the ten-minute renewal. Use a trusted server certificate. Room members share the group key, so it cannot prove individual sender identity to other key holders. Keep multicast off for untrusted groups.
- **Settings** reports confirmed receivers, eligible groups and cumulative duplicate packet sends avoided since service start. **Connection quality** shows multicast while group video is arriving. Test with one publisher and two viewers behind each switch. Disconnect one receiver or turn the switch off and verify playback continues via WebRTC. A probe confirms connectivity, not sustainable video throughput.

The following base calculations assume WebRTC delivery.

Clients must reach TCP 7400 for signaling and uploads, TCP 7401 for playback and downloads, and the configured server UDP media range, by default 40000–40100. Check return traffic too. Bind the server to a reachable LAN address on a multi-interface host. Test from each subnet, including during a large file transfer. Check link rates and drops on the server NIC and every shared uplink.

* The server forwards RTP without decoding every publisher. For N people, C active cameras and S shared screens, it receives C + S video streams and forwards (C + S) × (N − 1) video copies over unicast. Each endpoint decodes all remote cameras and screens. Count voice separately.
* A two-way video call with both cameras on adds two camera streams in each direction at the server, plus one stream per shared screen. Each live channel viewer adds one outgoing stream. Each unique provider feed adds its original bitrate on ingress. File transfers and HTTP playback also consume bandwidth.
* Count traffic for endpoints behind each access uplink. For example, four participants in a 16-camera room on one branch receive 4 × 15 streams and send four streams over that branch. Include remote branches even if several participants share the same switch.

### Multicast bandwidth example

Run `.\config\Estimate-Capacity.ps1 -Meetings 16 -VideoKbps 1200 -MulticastVideo` to compare all-confirmed delivery with full fallback. For 16 participants with all cameras on, the model estimates 28.70 Mbps outgoing in the all-confirmed case and 337.82 Mbps with individual delivery. The calculation uses one outbound video copy per publisher and 240 audio copies at 24 kbps each, plus a 15% allowance. The calculator counts all channel viewers as one channel. Group overhead, switch traffic replication, endpoint decoding cost and multicast packet loss need real measurements. Reserve capacity for startup and fallback.

### Planning figures

Estimates assume a 30% link reserve, 15% additional packet and retransmission allowance, no other traffic, and one available server media port per WebRTC peer. The ranges allow at most 101 peers under that assumption. Each column describes a separate workload. These are planning ceilings. CPU, GPU, device sessions, ICE allocation and competing traffic can lower them.

| Full-duplex link | Video + audio per publisher | Two-way calls | People in one all-camera meeting | Single-channel viewers |
| --- | --- | ---: | ---: | ---: |
| 100 Mbps | 1200 + 24 kbps | 24 | 7 | 49 |
| 1 Gbps | 1200 + 24 kbps | 50 | 22 | 101 |
| 100 Mbps | 2500 + 32 kbps | 12 | 5 | 24 |
| 1 Gbps | 2500 + 32 kbps | 50 | 16 | 101 |

For a mixed workload, run this from the repository root. The example requests 39 peer connections and estimates 370.2 Mbps of server output. The ingress estimate excludes the original channel source.

~~~powershell
.\config\Estimate-Capacity.ps1 -LinkMbps 1000 -VideoKbps 1200 -Calls 4 -Meetings 16 -Viewers 15
~~~

Pass multiple room sizes as `-Meetings 8,6,5`. Change `-PeerPorts` if you have a different usable port budget. Reduce `-LinkMbps` to model the slowest shared segment carrying that workload.

### Receiving feedback

The receiver reports loss, jitter, rising delay and decode pressure. The automatic controller reduces video bitrate under pressure and raises it in steps on clean reports. Resolution and frame rate follow the target. Each publisher uses one output profile, so a struggling viewer can affect other viewers of the same publisher. There is no per-viewer simulcast selection.

A detected gap in H.264 RTP can trigger an RTCP retransmission request on the WebRTC legs. Late packets have a limited reordering window. When recovery fails, the client keeps the last good picture and asks for a keyframe. Feeding a partial H.264 fragment chain into the decoder could damage further predicted frames. See [RFC 6184 section 5.8](https://www.rfc-editor.org/rfc/rfc6184.html#section-5.8). Ordinary UDP input has no inherent retransmission service. The application cannot recover a provider packet it never received without support upstream.

## Screen and window sharing

With 1.0.18 on the server and clients, a shared screen has its own negotiated H.264 track and card. The camera stays available. Presentations take the large area and people move beside or below it. Double-click a card to focus it. Stopping a share restores the previous layout. Several participants can present together.

The two encoders share one video target. With the camera on during a presentation, its target is up to 25% of the current video budget, capped at 550 kbps. The remaining budget goes to the screen. With the camera off, the screen gets the full target. Allow for packet overhead and bitrate peaks. Running both encoders and decoding multiple remote tracks adds CPU or GPU work.

Select **Share** in a call or meeting. Choose a window or display tile, review **All displays**, or drag an **Area**. The picker reads one preview at a time and keeps small stills for visible tiles. Click the refresh arrow to update them. Starting a share or closing the picker stops preview requests. A window that cannot be previewed may be minimized or protected.

Use the slider for **Quality** (text), **Balanced** (default), or **Responsive** (motion). The arrow beside the active share opens these settings during a session. You can also switch computer sound beside the session timer when space permits. Use **Apply** to change priority or computer sound.

**Share computer sound** starts off for each new share. On Windows build 20348 and later it captures sound from other applications across outputs, including notifications, even when you share just one window. QtMeet and its child processes are excluded using [Windows application loopback](https://learn.microsoft.com/en-us/samples/microsoft/windows-classic-samples/applicationloopbackaudio-sample/). On earlier Windows builds the switch captures the default output, including any call played through it. Choose a separate speaker for the call to avoid echo. If capturing other apps fails, sharing continues without that sound.

Your mic stays independent. Muting it leaves shared sound on. Use the arrows by the mic and camera to choose devices. The three dots show the active input level. While muted, click **Test mic** in the microphone menu to check the level locally. Closing the menu stops the test. The speaker slider controls local listening volume. If you selected computer audio as the microphone input, choose a regular mic first to use the separate sound switch. Stopping the share stops the switch’s audio capture. Audio selected manually as a mic follows the mic controls.

The sharer can change priority in the picker before starting or using the arrow next to **Stop sharing**. The effective video bitrate still follows the configured limit, congestion feedback and device capacity when automatic quality is enabled. Each call has its own priority. Choosing a specific window uses the native Qt window capture target. It never falls back to desktop capture if the window disappears.

| Sharing priority | 1.2 Mbps | 2.0 Mbps | 2.5 Mbps | 4.0 Mbps |
| --- | --- | --- | --- | --- |
| Balanced | 720p at 10 fps | 720p at 10 fps | 1080p at 12 fps | 1080p at 15 fps |
| Quality | 720p at 7 fps | 1080p at 9 fps | 1080p at 9 fps | 1080p at 12 fps |
| Responsive | 480p at 20 fps | 720p at 24 fps | 720p at 24 fps | 720p at 30 fps |

These are encoder targets. Actual frame rates depend on content changes and the machine. In Balanced mode at 1100 kbps it targets 720p at 10 fps, at 2400 kbps 1080p at 12 fps, and at 3200 kbps 1080p at 15 fps. Packed RGB desktop frames are compared row by row before scaling. An unchanged frame is suppressed until a refresh or keyframe request, with a periodic refresh after one second and a keyframe request after three seconds of capture. This avoids repeated encodes while preserving small changes. It still captures the screen and encodes complete H.264 frames when content changes. [Chromium's remote desktop encoder](https://chromium.googlesource.com/chromium/src/+/113.0.5672.126/remoting/protocol/webrtc_video_encoder_wrapper.cc#356) also suppresses unchanged updates with refresh exceptions. [Jump Desktop's Fluid documentation](https://support.jumpdesktop.com/hc/en-us/articles/216423983-General-Fluid-Remote-Desktop) describes automatic bandwidth adaptation.

## Verification

With the Windows Qt 6.11.1 MinGW build, local tests exercised a two-program MPEG-TS over UDP, one media pair over RTP with a local SDP, and an MP4 over HTTP. The multi-program test checked that all four tracks reached the matching selected outputs after a second open. The HTTP test probed a normal MP4 and the SDP test probed live streams. RTSP, RTMP, raw TCP, HTTPS, HLS and the actual provider's source still require end-to-end testing.

The 1.0.18 loopback SFU test verified audio, camera and presentation delivery across all 56 directed paths in an eight-person meeting. Earlier two-track runs covered up to 24 clients. This test uses synthetic payloads and stops once every path is observed. It does not decode 23 cameras per machine or sustain the target rate. Test a real room across the slowest subnet before setting a production limit.

To repeat the synthetic tests, use a build with libdatachannel, set `QTMEET_FFMPEG` to the path to ffmpeg.exe and `QTMEET_TEST_VIDEO` to a short video-first MP4. Run in a scratch directory with FFmpeg on PATH. Use an absolute path to the test executable if it is in a different directory.

~~~powershell
ffmpeg.exe -hide_banner -loglevel error -n -f lavfi -i testsrc2=size=1920x1080:rate=15 -f lavfi -i sine=frequency=440:sample_rate=48000 -f lavfi -i testsrc2=size=320x180:rate=15 -f lavfi -i sine=frequency=660:sample_rate=48000 -map 0:v -map 1:a -map 2:v -map 3:a -c:v mpeg2video -g 12 -b:v 2M -c:a mp2 -program program_num=101:st=0:st=1 -program program_num=102:st=2:st=3 -t 5 -f mpegts fixture.ts
$env:QTMEET_TEST_TS = (Resolve-Path .\fixture.ts).Path
$env:QTMEET_TEST_PEERS = '16'
.\AdminTests.exe networkInput httpIsoProbe sdpInput meetingFanout
~~~

For multicast tests, set `QTMEET_TEST_MULTICAST=1` in the environment and run `AdminTests.exe multicastVideo` and `ClientTests.exe multicastMeeting`. Use a Windows desktop with IPv4 multicast available on the loopback adapter. The channel test sends synthetic RTP to two group receivers and one individual receiver. It checks missing confirmations, membership changes, reported packet loss and disabling the setting. The meeting test verifies the local TLS login, real H.264 encode/decode and fallback when a viewer leaves.

For a local channel test, set `QTMEET_TEST_TS` to a short transport stream with two video/audio pairs in alternating order and `QTMEET_FFMPEG` to the executable under `vendor/win64/ffmpeg/bin`. Run `AdminTests.exe channelGroups networkInput networkHistory service`. With `QTMEET_TEST_CHANNELS=1`, `ClientTests.exe channelAudioSwitch` checks a real UDP join, video decode and two audio track changes using a temporary server account.

For the optional PostgreSQL test supply `QTMEET_TEST_PG` with the port of a **disposable** localhost instance with a qtmeet database and role. Configure its password via libpq. The test initializes the schema and writes sample records.

## Checking audio on two Windows computers

1. Use the updated server and clients. Select the desired output in Windows before connecting. The client follows the default output for calls, meetings and live channels, including after a headset change.
2. Start a meeting and mute the microphone on the sharing PC. Share a window with **Share computer sound** on. Play a test clip and confirm the second client hears it. The default output mix includes QtMeet playback and notifications. To avoid feeding the meeting back into itself, mute the meeting speaker on the sharing PC or choose **Exclude QtMeet audio** on supported Windows versions. That option also excludes QtMeet live channels and videos.
3. Watch a looping channel for at least two passes on the second PC. Then open an endpoint channel, switch between the audio tracks and confirm that playback continues after reconnecting a headset. Check the player volume and the Windows app volume mixer if a stream is silent.
4. Check the server's **Audit → Call & meeting audio** after leaving the room. Channel viewing alone should produce no entry.
