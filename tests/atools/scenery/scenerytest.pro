# Console Qt Test for the scenery reading part of atools. No Little Navmap windows needed.
# Needs ATOOLS_INC_PATH (atools/src) and ATOOLS_LIB_PATH (folder of libatools.a)
QT += sql xml core network svg widgets core5compat testlib
CONFIG += c++20 console no_testcase_installs
CONFIG -= app_bundle debug_and_release debug_and_release_target
TARGET = scenerytest
INCLUDEPATH += $$(ATOOLS_INC_PATH)
LIBS += -L$$(ATOOLS_LIB_PATH) -latools -lz
win32: LIBS += -lole32 -ldbghelp -lversion
PRE_TARGETDEPS += $$(ATOOLS_LIB_PATH)/libatools.a
DEFINES += _USE_MATH_DEFINES NOMINMAX QT_NO_CAST_FROM_BYTEARRAY QT_NO_CAST_TO_ASCII
# Private data members of a few reader classes have no getter
QMAKE_CXXFLAGS += -fno-access-control
HEADERS += common.h bglwriter.h tests.h
SOURCES += main.cpp common.cpp bgltest.cpp databasetest.cpp scenefilestest.cpp dfdtest.cpp simconnecttest.cpp
