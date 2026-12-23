include(../server/server.pro)
TARGET = AdminTests
CONFIG += testcase console
CONFIG -= app_bundle
QT += testlib
SOURCES -= main.cpp
server_sources = $$SOURCES
server_headers = $$HEADERS
SOURCES =
HEADERS =
for(src, server_sources): SOURCES += ../server/$$src
for(hdr, server_headers): HEADERS += ../server/$$hdr
SOURCES += tst_admin.cpp
RESOURCES = ../server/server.qrc
