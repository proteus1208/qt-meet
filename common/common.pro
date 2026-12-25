include(../config/staticlib.pri)
include(../config/protobuf.pri)

TARGET = qmcommon
# Compile the offline artwork once and avoid generating a large C++ byte array.
CONFIG += resources_big
RESOURCES += qmemoji.qrc
QT    += core network gui widgets quick

HEADERS += \
    AppConfig.h \
    ChatSpaceModel.h \
    DesktopShell.h \
    EnvelopeFactory.h \
    FrameCodec.h \
    Ids.h \
    Logger.h \
    ResourceMonitor.h \
    SingleInstance.h

SOURCES += \
    AppConfig.cpp \
    DesktopShell.cpp \
    EnvelopeFactory.cpp \
    FrameCodec.cpp \
    Ids.cpp \
    Logger.cpp \
    ResourceMonitor.cpp \
    SingleInstance.cpp
