# Build in a tests/ subdirectory of the same shadow build as QtMeet.pro.
include(../client/client.pro)
TARGET = ClientTests
CONFIG += testcase console
CONFIG -= app_bundle
QT += testlib
SOURCES -= main.cpp ClientApp.cpp
HEADERS -= ClientApp.h
client_sources = $$SOURCES
client_headers = $$HEADERS
SOURCES =
HEADERS =
for(src, client_sources): SOURCES += ../client/$$src
for(hdr, client_headers): HEADERS += ../client/$$hdr
SOURCES += tst_client.cpp ../streamer/StationController.cpp ../streamer/DeviceFeed.cpp
HEADERS += ../streamer/StationController.h ../streamer/DeviceFeed.h
RESOURCES = ../client/qml.qrc
