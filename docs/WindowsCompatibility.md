# Windows compatibility review for QtMeet 1.0.18

**Windows 7 x86 cannot run either app in this release.** The packaged client and server require x64 Windows, with Windows 10 version 1809 (build 17763) as the minimum OS accepted by setup. For new deployments use a supported Windows 11 x64 PC. The minimum version check says nothing about whether a particular Windows edition still receives security updates.

The 1.0.18 staging check found 121 x64 executables and libraries in the client folder and 124 in the server folder. This count includes plugins and excludes the optional PostgreSQL setup program.

## What blocks Windows 7 and 32-bit use

| Layer | Finding | Consequence |
| --- | --- | --- |
| Qt and compiler | [Qt 6.11 Windows configurations](https://doc.qt.io/qt-6.11/windows.html) list Windows 10 1809 or later and Windows 11 for the x86-64 MinGW build. The release uses Qt 6.11.1 and MinGW 13.1 x64. | Neither Windows 7 x64 nor Windows 10 x86 satisfies both requirements. Software rendering only changes graphics execution. |
| Executables and plugins | [Publish.ps1](../packaging/Publish.ps1) checks the [PE machine type](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format) of every staged EXE and DLL. The required value is AMD64, `0x8664`. [QtMeet.iss](../packaging/QtMeet.iss) also checks the OS at setup time. | Removing the setup checks would leave the Windows loader unable to run these files on x86. |
| Media and transport | [Bundled Windows dependencies](../vendor/win64/README.md) include FFmpeg 9.0.2, libdatachannel 0.23.2, libSRTP, OpenSSL 3 and Protobuf 3.21.12. Qt Multimedia loads another version of FFmpeg. The client uses PDFium. | An x86 port needs compatible target builds of all linked libraries, plugins and their transitive dependencies. Keep the two versioned FFmpeg runtimes distinct. |
| Native features | [CaptureSource](../media/CaptureSource.cpp) uses QWindowCapture and QMediaCaptureSession. Video sinks, QAudioSink, QPromise and the Qt Quick UI also depend on Qt 6 APIs. [LoopbackWin](../media/LoopbackWin.h) already probes the modern audio API dynamically. | A Qt 5 port would need replacements for capture, display, playback, asynchronous work and parts of QML. Disable unsupported sharing modes explicitly to avoid accidentally sharing a whole desktop. |
| Database | The default SQLite driver is a Qt 6 x64 plugin. The server bundles x64 libpq and optional PostgreSQL 17.11. See [PostgreSQL Windows packages](https://www.postgresql.org/download/windows/). | Leave the server and database on a supported machine. A 32-bit client would still need its own compatible SQLite driver for the local cache. |
| Security | [Microsoft’s Windows 7 lifecycle](https://learn.microsoft.com/en-us/lifecycle/products/windows-7) lists January 2020 as the end of extended support and January 2023 as the end of year-three ESU. | Offline operation still involves untrusted messages, media and file parsing. Keep legacy devices isolated and avoid storing server credentials on them. |

## Practical deployment options

1. **Preferred** — move QtMeet to supported x64 hardware. Keep the original data directory, database and server identity together using the [upgrade procedure](Publishing.md#upgrade-or-reinstall-1018). For a machine dedicated to older equipment, a second PC can handle meetings and capture.
2. **Managed remote access** — if local policy permits, run the client on a supported host accessible through a managed remote session. Test latency, camera and microphone redirection first. Sharing may capture only the remote session. This does not make the old operating system supported.
3. **If an x86 binary is mandatory** — scope a separate messaging client first. The [archived Qt 5.15 matrix](https://doc.qt.io/archives/qt-5.15/windows.html) documents historical Windows 7 x86 toolchains. This requires ongoing maintenance. Keep the current server, protobuf field numbers, TLS certificate checks and account permissions. Build the smallest set of x86 dependencies and test login, chat, files, reconnect and upgrades on an isolated Windows 7 SP1 VM. Only then evaluate codecs and WebRTC on physical hardware, initially at 360p with a single remote stream. Measure process memory, encoder time and dropped frames before adding presentations. A full port has no verified build in this repository.

## Additional audio finding

[AudioProcessor.cpp](../rtc/AudioProcessor.cpp) returns false from initialization and the render and capture processing hooks do no work. The release therefore has no application-level WebRTC echo cancellation, gain control or noise suppression through that class. Setting `APM_DIR` alone cannot enable them. Use headsets until the processing implementation and its playback reference path have been integrated and tested.
