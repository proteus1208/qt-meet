include(../config/common.pri)
include(../config/libs.pri)

TEMPLATE = app
TARGET   = QtMeetServer
win32: LIBS += -liphlpapi
win32: RC_ICONS = $$PWD/AppIcon.ico
DESTDIR  = $$QM_BIN_DIR
QT      += core gui widgets network sql concurrent quick qml multimedia quickcontrols2

qmUseLib(qmrtc)
qmUseLib(qmmedia)
qmUseLib(qmcommon)
win32: LIBS += -lcrypt32
qmUseLib(qmproto)

include(../config/protobuf.pri)
include(../config/ffmpeg.pri)
include(../config/datachannel.pri)
include(../config/opus.pri)
include(../config/apm.pri)

INCLUDEPATH += $$PWD

HEADERS += \
    ServerApp.h \
    ../client/core/SoftwareVideo.h \
    admin/ChannelPreview.h \
    admin/ActivityHistory.h \
    admin/NetworkHistory.h \
    admin/AdminController.h \
    dispatch/Dispatcher.h \
    dispatch/IHandler.h \
    dispatch/RequestContext.h \
    streaming/HttpMediaServer.h \
    streaming/AudioArchive.h \
    streaming/Sfu.h \
    streaming/NetworkFeed.h \
    streaming/ChannelPublisher.h \
    net/Connection.h \
    net/ConnectionManager.h \
    net/NetWorker.h \
    net/SessionRegistry.h \
    services/AuthService.h \
    services/ChatService.h \
    services/FileService.h \
    services/FolderService.h \
    services/ChannelService.h \
    services/MeetingService.h \
    services/UserService.h \
    storage/AttachmentStore.h \
    storage/Accounts.h \
    storage/ChatSearch.h \
    storage/ChatSpaces.h \
    storage/StorageManager.h \
    storage/StorageTypes.h

SOURCES += \
    main.cpp \
    ServerApp.cpp \
    ../client/core/SoftwareVideo.cpp \
    admin/ChannelPreview.cpp \
    admin/ActivityHistory.cpp \
    admin/NetworkHistory.cpp \
    admin/AdminController.cpp \
    dispatch/Dispatcher.cpp \
    streaming/HttpMediaServer.cpp \
    streaming/BotApi.cpp \
    streaming/AudioArchive.cpp \
    streaming/Sfu.cpp \
    streaming/NetworkFeed.cpp \
    streaming/ChannelPublisher.cpp \
    net/Connection.cpp \
    net/ConnectionManager.cpp \
    net/NetWorker.cpp \
    net/SessionRegistry.cpp \
    services/AuthService.cpp \
    services/ChatService.cpp \
    services/FileService.cpp \
    services/FolderService.cpp \
    services/ChannelService.cpp \
    services/StationIngest.cpp \
    services/MeetingService.cpp \
    services/UserService.cpp \
    storage/AttachmentStore.cpp \
    storage/Accounts.cpp \
    storage/ChatSearch.cpp \
    storage/ChatSpaces.cpp \
    storage/StorageManager.cpp

RESOURCES += server.qrc

# Ship TLS certs next to the server binary for local / offline LAN use.
# On Windows, post-link failures used to surface as a useless
# "Makefile: … QtMeetServer.exe Error 1" with no description — keep copies
# best-effort so a locked/missing file cannot fail the link step.
CERT_SRC = $$shell_path($$QM_ROOT/server/certs)
CERT_DST = $$shell_path($$DESTDIR/certs)
win32 {
    QMAKE_POST_LINK += $$quote(cmd /c "echo [QtMeetServer] copying TLS certs & if not exist $$shell_quote($$CERT_DST\\) mkdir $$shell_quote($$CERT_DST) & copy /y $$shell_quote($$CERT_SRC\\server.crt) $$shell_quote($$CERT_DST\\) >nul & copy /y $$shell_quote($$CERT_SRC\\server.key) $$shell_quote($$CERT_DST\\) >nul & copy /y $$shell_quote($$CERT_SRC\\ca.crt) $$shell_quote($$CERT_DST\\) >nul & exit /b 0") $$escape_expand(\\n\\t)
} else {
    QMAKE_POST_LINK += $$quote(mkdir -p $$CERT_DST && cp -f $$CERT_SRC/server.crt $$CERT_SRC/server.key $$CERT_SRC/ca.crt $$CERT_DST/ || true)
}
