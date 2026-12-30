# Console test for the basic part of atools. Needs ATOOLS_INC_PATH and ATOOLS_LIB_PATH like littlenavmap.pro
QT += core gui widgets sql xml network svg core5compat testlib
CONFIG += console c++20
CONFIG -= app_bundle debug_and_release
TEMPLATE = app
TARGET = basetest
DEFINES += _USE_MATH_DEFINES NOMINMAX DISABLE_CRASHHANDLER QT_NO_CAST_FROM_BYTEARRAY QT_NO_CAST_TO_ASCII
win32 : DEFINES += WINARCH64
INCLUDEPATH += $$(ATOOLS_INC_PATH)
LIBS += -L$$(ATOOLS_LIB_PATH) -latools -lz
PRE_TARGETDEPS += $$(ATOOLS_LIB_PATH)/libatools.a
QMAKE_CXXFLAGS_RELEASE -= -O2
QMAKE_CXXFLAGS_RELEASE += -O0
HEADERS += basetest.h
SOURCES += $$files($$PWD/*.cpp)
