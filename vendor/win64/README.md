# Windows MinGW x64 dependencies

These files are inputs to the offline Windows build. Keep their original binary data and directory layout. The qmake project prefers this tree on Windows. The [publish script](../../packaging/Publish.ps1) runs the Qt SDK tools and the local Inno Setup compiler.

| Folder | Contents |
| --- | --- |
| ffmpeg | FFmpeg 9.0.2 shared MinGW build, headers, import libraries and command-line tool for tests |
| protobuf | Protobuf 3.21.12 compiler, headers and library |
| rtc | libdatachannel 0.23.2, static libSRTP with its OpenSSL import library, and OpenSSL 3 runtime, plus the server's openssl utility |
| runtime | PDFium for previews, libpq with supporting DLLs for the Qt PostgreSQL driver, dependency notices |
| inno | Inno Setup 6 command-line compiler and setup resources |
| pgsql | Five consecutive binary parts of the Windows x64 PostgreSQL 17.11 installer |

The PostgreSQL payload is the [EnterpriseDB Windows installer](https://get.enterprisedb.com/postgresql/postgresql-17.11-1-windows-x64.exe). The original executable's SHA-256 is `F104C552D8495A6F20738C2A03F643164BC64B9985363329E314DEC24559F0B7`. Publish joins the parts in name order and fails on a checksum mismatch. When replacing it, verify the publisher signature and update all parts, the script's hash, version and installer references together.

The Qt SDK supplies the Qt plugins and a separate FFmpeg runtime for Qt Multimedia. Keep the versioned Qt and QtMeet FFmpeg DLLs together. WebRTC audio processing is an optional external build dependency and is disabled in the default Windows kit.
