include(../config/common.pri)
include(../config/libs.pri)

TEMPLATE = app
TARGET   = QtMeetStreamingServer
win32: LIBS += -liphlpapi
win32: RC_ICONS = $$PWD/AppIcon.ico
DESTDIR  = $$QM_BIN_DIR
QT      += core gui widgets network concurrent quick qml multimedia quickcontrols2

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

INCLUDEPATH += $$PWD $$PWD/../client
HEADERS += StationController.h DeviceFeed.h ../client/core/DesktopShare.h ../client/core/SoftwareVideo.h \
    ../client/core/NetworkClient.h ../client/core/NetworkWorker.h ../client/core/LoginStore.h
SOURCES += main.cpp StationController.cpp DeviceFeed.cpp ../client/core/DesktopShare.cpp ../client/core/SoftwareVideo.cpp \
    ../client/core/NetworkClient.cpp ../client/core/NetworkWorker.cpp ../client/core/LoginStore.cpp
RESOURCES += streamer.qrc
