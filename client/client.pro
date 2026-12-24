include(../config/common.pri)
include(../config/libs.pri)

TEMPLATE = app
TARGET   = QtMeetClient
win32: RC_ICONS = $$PWD/AppIcon.ico
DESTDIR  = $$QM_BIN_DIR
QT      += core gui widgets network multimedia quick qml quickcontrols2 concurrent sql

win32: LIBS += -lcrypt32
linux:packagesExist(libsecret-1) {
    CONFIG += link_pkgconfig
    PKGCONFIG += libsecret-1
    DEFINES += QM_HAVE_LIBSECRET
}

qmUseLib(qmrtc)
qmUseLib(qmmedia)
qmUseLib(qmcommon)
qmUseLib(qmproto)

include(../config/protobuf.pri)
include(../config/ffmpeg.pri)
include(../config/datachannel.pri)
include(../config/opus.pri)
include(../config/apm.pri)

INCLUDEPATH += $$PWD

HEADERS += \
    ClientApp.h \
    controllers/CallController.h \
    controllers/ChatController.h \
    controllers/ExplorerController.h \
    controllers/SessionController.h \
    core/DesktopShare.h \
    core/CallEngine.h \
    core/LoginStore.h \
    core/RetryCountdown.h \
    core/VoiceWriter.h \
    core/LocalStore.h \
    core/SoftwareVideo.h \
    core/PdfPreview.h \
    core/FileTransfer.h \
    core/NetworkClient.h \
    core/NetworkWorker.h \
    models/ChatModel.h \
    models/ConversationModel.h \
    models/ParticipantModel.h \
    models/RemoteFsModel.h \
    models/TransferModel.h \
    models/UserListModel.h

SOURCES += \
    main.cpp \
    ClientApp.cpp \
    controllers/CallController.cpp \
    controllers/ChatController.cpp \
    controllers/ExplorerController.cpp \
    controllers/SessionController.cpp \
    core/DesktopShare.cpp \
    core/CallEngine.cpp \
    core/LoginStore.cpp \
    core/VoiceWriter.cpp \
    core/LocalStore.cpp \
    core/SoftwareVideo.cpp \
    core/PdfPreview.cpp \
    core/FileTransfer.cpp \
    core/NetworkClient.cpp \
    core/NetworkWorker.cpp \
    models/ChatModel.cpp \
    models/ConversationModel.cpp \
    models/ParticipantModel.cpp \
    models/RemoteFsModel.cpp \
    models/TransferModel.cpp \
    models/UserListModel.cpp

RESOURCES += qml.qrc
