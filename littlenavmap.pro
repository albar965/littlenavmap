#*****************************************************************************
# Copyright 2015-2027 Alexander Barthel alex@littlenavmap.org
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.
#****************************************************************************

# =============================================================================
# Set these environment variables for configuration - do not change this .pro file
# =============================================================================
#
# ATOOLS_INC_PATH
# Optional. Path to atools include. Default is "../atools/src" if not set.
# Also reads *.qm translation files from "$ATOOLS_INC_PATH/..".
#
# ATOOLS_LIB_PATH
# Optional. Path to atools static library. Default is "../build-atools-$${CONF_TYPE}"
# if not set.
#
# MARBLE_INC_PATH
# Required. Path to Marble include files of a Marble installation.
# Example: /home/YOU/Programs/Marble/include
#
# MARBLE_LIB_PATH
# Required. Path to Marble library files of a Marble installation.
# Example: /home/YOU/Programs/Marble/lib
# Also reads plugins from "$$MARBLE_LIB_PATH/../plugins" or "$$MARBLE_LIB_PATH/lib/plugins" depending on OS.
#
# INSTALL_MARBLE_DYLIB
# Required for macOS only. Path to the Marble shared library in the Marble build folder
# that was created by running "make all".
# Example: $HOME/Projekte/build-marble-$$CONF_TYPE/src/lib/marble/libmarblewidget-qt5.25.dylib
#
# OPENSSL_PATH
# Windows: Base path of WinSSL 1.1.1 installation which can optionally installed with the Qt Installer.
#          Defaults to "$$[QT_INSTALL_PREFIX])\..\..\Tools\OpenSSL\Win_x86\bin\" (e.g. "C:\Qt\Tools\OpenSSL\Win_x86\bin\") if empty.
#          Note that the Qt OpenSSL requires the vcredist_x86_2010.exe and vcredist_x64_2010.exe installation.
# Linux:   Not used.
# macOS:   Not used.
#
# ATOOLS_GIT_PATH
# Optional. Path to GIT executable. Revision will be set to "UNKNOWN" if not set.
# Uses "git" on macOS and Linux as default if not set.
# Example: "C:\Git\bin\git"
#
# ATOOLS_SIMCONNECT_PATH
# Path to SimConnect SDK. SimConnect support will be omitted in build if not set.
# Example: "C:\Program Files (x86)\Microsoft Games\Microsoft Flight Simulator X SDK\SDK\Core Utilities Kit\SimConnect SDK"
#
# DEPLOY_BASE
# Target folder for "make deploy". Optional. Default is "../deploy" plus project name ($$TARGET_NAME).
#
# DATABASE_BASE
# Source folder for database files that are copied into the distribution on deploy.
# Optional. Ignored if it does not exist. Default is "$$PWD/../little_navmap_db".
#
# HELP_BASE
# Source folder for additional help files that are copied into the distribution on deploy.
# Optional. Ignored if it does not exist. Default is "$$PWD/../little_navmap_help".
#
# ATOOLS_QUIET
# Optional. Set this to "true" to avoid qmake messages.
#
# =============================================================================
# End of configuration documentation
# =============================================================================

# Define program version here VERSION_NUMBER_TODO
VERSION_NUMBER=3.2.5

QT += core gui sql xml network svg printsupport widgets

CONFIG += build_all c++20
CONFIG -= debug_and_release debug_and_release_target

TARGET = littlenavmap
TEMPLATE = app

!versionAtLeast(QT_VERSION, 6.5) {
    message("Cannot use Qt $${QT_VERSION}. Need at least Qt 6.5 or newer.")
    error("Need at least Qt 6.5 or newer")
}

win32 { contains(QT_ARCH, i386) { WINARCH = win32 } else { WINARCH = win64 } }

TARGET_NAME=Little Navmap

# =======================================================================
# Copy environment variables into qmake variables
ATOOLS_INC_PATH=$$(ATOOLS_INC_PATH)
ATOOLS_LIB_PATH=$$(ATOOLS_LIB_PATH)
ATOOLS_NO_CRASHHANDLER=$$(ATOOLS_NO_CRASHHANDLER)
ATOOLS_NO_QT5COMPAT=$$(ATOOLS_NO_QT5COMPAT)

MARBLE_INC_PATH=$$(MARBLE_INC_PATH)
MARBLE_LIB_PATH=$$(MARBLE_LIB_PATH)
INSTALL_MARBLE_DYLIB=$$(INSTALL_MARBLE_DYLIB)
GIT_PATH=$$(ATOOLS_GIT_PATH)
OPENSSL_PATH_WIN32=$$(OPENSSL_PATH_WIN32)
OPENSSL_PATH_WIN64=$$(OPENSSL_PATH_WIN64)
SIMCONNECT_PATH_WIN32=$$(ATOOLS_SIMCONNECT_PATH_WIN32)
SIMCONNECT_PATH_WIN64_MSFS_2020=$$(ATOOLS_SIMCONNECT_PATH_WIN64_MSFS_2020)
SIMCONNECT_PATH_WIN64_MSFS_2024=$$(ATOOLS_SIMCONNECT_PATH_WIN64_MSFS_2024)
DEPLOY_BASE=$$(DEPLOY_BASE)
DATABASE_BASE=$$(DATABASE_BASE)
HELP_BASE=$$(HELP_BASE)
QUIET=$$(ATOOLS_QUIET)
GUI_BUILD=$$(GUI_BUILD)
DEPLOY_SHALLOW=$$(DEPLOY_SHALLOW)

# =======================================================================
# Fill defaults for unset


CONFIG(debug, debug|release) : CONF_TYPE=debug
CONFIG(release, debug|release) : CONF_TYPE=release

isEmpty(DEPLOY_BASE) : DEPLOY_BASE=$$PWD/../deploy
isEmpty(DATABASE_BASE) : DATABASE_BASE=$$PWD/../little_navmap_db
isEmpty(HELP_BASE) : HELP_BASE=$$PWD/../little_navmap_help

isEmpty(ATOOLS_INC_PATH) : ATOOLS_INC_PATH=$$PWD/../atools/src
isEmpty(ATOOLS_LIB_PATH) : ATOOLS_LIB_PATH=$$PWD/../build-atools-$$CONF_TYPE

win32 {
# Always use release to avoid problems loading library twice
isEmpty(MARBLE_INC_PATH) : MARBLE_INC_PATH=$$PWD/../Marble-$$CONF_TYPE-$$WINARCH/include
isEmpty(MARBLE_LIB_PATH) : MARBLE_LIB_PATH=$$PWD/../Marble-$$CONF_TYPE-$$WINARCH/lib
} else {
isEmpty(MARBLE_INC_PATH) : MARBLE_INC_PATH=$$PWD/../Marble-$$CONF_TYPE/include
isEmpty(MARBLE_LIB_PATH) : MARBLE_LIB_PATH=$$PWD/../Marble-$$CONF_TYPE/lib
}

# =======================================================================
# Set compiler flags and paths

QMAKE_CXXFLAGS += -Wall -Wextra -Wpedantic -Wno-pragmas
# -Wno-unknown-warning -Wno-unknown-warning-option

unix:!macx {
  isEmpty(GIT_PATH) : GIT_PATH=git

  QMAKE_LFLAGS += -no-pie

  # Makes the shell script and setting LD_LIBRARY_PATH redundant
  QMAKE_RPATHDIR=.
  QMAKE_RPATHDIR+=./lib

  # Search path for the Marble widget so while linking
  QMAKE_RPATHLINKDIR=$$MARBLE_LIB_PATH

  LIBS += -L$$MARBLE_LIB_PATH -lmarblewidget-lnm-qt6 -L$$ATOOLS_LIB_PATH -latools  -lz -lssl -lcrypto
}

win32 {
  contains(QT_ARCH, i386) {
    # FSX or P3D
    WINARCH = win32
    DEFINES += WINARCH32
    !isEmpty(SIMCONNECT_PATH_WIN32) {
      DEFINES += SIMCONNECT_BUILD_WIN32
      INCLUDEPATH += $$SIMCONNECT_PATH_WIN32"\inc"
      LIBS += $$SIMCONNECT_PATH_WIN32"\lib\SimConnect.lib"
      OPENSSL_PATH_WIN=$$(OPENSSL_PATH_WIN32)
    }
  } else {
    # MSFS
    WINARCH = win64
    DEFINES += WINARCH64
    !isEmpty(SIMCONNECT_PATH_WIN64_MSFS_2024) {
      DEFINES += SIMCONNECT_BUILD_WIN64
      INCLUDEPATH += $$SIMCONNECT_PATH_WIN64_MSFS_2024"\include"
      LIBS += $$SIMCONNECT_PATH_WIN64_MSFS_2024"\lib\SimConnect.lib"
    }
    OPENSSL_PATH_WIN=$$(OPENSSL_PATH_WIN64)
  }

  DEFINES += _USE_MATH_DEFINES

  # Always use release instead of "libmarblewidget-lnm-qt6d" to avoid problems loading library twice
  CONFIG(debug, debug|release) : LIBS += -L$$MARBLE_LIB_PATH -llibmarblewidget-lnm-qt6d
  CONFIG(release, debug|release) : LIBS += -L$$MARBLE_LIB_PATH -llibmarblewidget-lnm-qt6
  LIBS += -L$$ATOOLS_LIB_PATH -latools -lz
}

macx {
  isEmpty(GIT_PATH) : GIT_PATH=git

  MACDEPLOY_FLAGS = -always-overwrite
  CONFIG(debug, debug|release) : MACDEPLOY_FLAGS += -no-strip

  LIBS += -L$$MARBLE_LIB_PATH -lmarblewidget-lnm-qt6 -L$$ATOOLS_LIB_PATH -latools  -lz
  QMAKE_MACOSX_DEPLOYMENT_TARGET = 11.0
}

# Cpptrace ==========================
!isEqual(ATOOLS_NO_CRASHHANDLER, "true") {
  DEFINES += CPPTRACE_STATIC_DEFINE
  win32 : LIBS += -L$$PWD/../cpptrace-$$CONF_TYPE-$$WINARCH/lib -lcpptrace -ldbghelp -ldwarf -lz -lzstd
  unix:!macx : LIBS += -L$$PWD/../cpptrace-$$CONF_TYPE/lib -lcpptrace -ldwarf -lz -lzstd
  CONFIG += force_debug_info
} else {
  DEFINES += DISABLE_CRASHHANDLER
}

# https://doc.qt.io/qt-6.5/qtcore5-index.html - needed for QTextCodec
!isEqual(ATOOLS_NO_QT5COMPAT, "true"): QT += core5compat

DEFINES += QT_DISABLE_DEPRECATED_UP_TO=0x060500

isEmpty(GIT_PATH) {
  GIT_REVISION=UNKNOWN
  GIT_REVISION_FULL=UNKNOWN
} else {
  GIT_REVISION=$$system('$$GIT_PATH' rev-parse --short HEAD)
  GIT_REVISION_FULL=$$system('$$GIT_PATH' rev-parse HEAD)
}

PRE_TARGETDEPS += $$ATOOLS_LIB_PATH/libatools.a
DEPENDPATH += $$ATOOLS_INC_PATH $$MARBLE_INC_PATH
INCLUDEPATH += $$PWD/src $$ATOOLS_INC_PATH $$MARBLE_INC_PATH
DEFINES += VERSION_NUMBER_LITTLENAVMAP='\\"$$VERSION_NUMBER\\"'
DEFINES += GIT_REVISION_LITTLENAVMAP='\\"$$GIT_REVISION\\"'
DEFINES += QT_NO_CAST_FROM_BYTEARRAY
DEFINES += QT_NO_CAST_TO_ASCII

# =======================================================================
# Include build_options.pro with additional variables

exists($$PWD/../build_options.pro) {
   include($$PWD/../build_options.pro)

   !isEqual(QUIET, "true") {
     message($$PWD/../build_options.pro found.)
   }
} else {
   !isEqual(QUIET, "true") {
     message($$PWD/../build_options.pro not found.)
   }
}

# =======================================================================
# Print values when running qmake

!isEqual(QUIET, "true") {
message(-----------------------------------)
message(VERSION_NUMBER: $$VERSION_NUMBER)
message(GIT_REVISION: $$GIT_REVISION)
message(GIT_REVISION_FULL: $$GIT_REVISION_FULL)
message(GIT_PATH: $$GIT_PATH)
message(WINARCH: $$WINARCH)
message(OPENSSL_PATH_WIN: $$OPENSSL_PATH_WIN)
message(ATOOLS_INC_PATH: $$ATOOLS_INC_PATH)
message(ATOOLS_LIB_PATH: $$ATOOLS_LIB_PATH)
message(MARBLE_INC_PATH: $$MARBLE_INC_PATH)
message(SIMCONNECT_PATH_WIN64_MSFS_2020: $$SIMCONNECT_PATH_WIN64_MSFS_2020)
message(SIMCONNECT_PATH_WIN64_MSFS_2024: $$SIMCONNECT_PATH_WIN64_MSFS_2024)
message(ATOOLS_NO_CRASHHANDLER: $$ATOOLS_NO_CRASHHANDLER)
message(ATOOLS_NO_QT5COMPAT: $$ATOOLS_NO_QT5COMPAT)
message(DEPLOY_BASE: $$DEPLOY_BASE)
message(DEFINES: $$DEFINES)
message(INCLUDEPATH: $$INCLUDEPATH)
message(LIBS: $$LIBS)
message(TARGET_NAME: $$TARGET_NAME)
message(QT_INSTALL_PREFIX: $$[QT_INSTALL_PREFIX])
message(QT_INSTALL_LIBS: $$[QT_INSTALL_LIBS])
message(QT_INSTALL_PLUGINS: $$[QT_INSTALL_PLUGINS])
message(QT_INSTALL_TRANSLATIONS: $$[QT_INSTALL_TRANSLATIONS])
message(QT_INSTALL_BINS: $$[QT_INSTALL_BINS])
message(CONFIG: $$CONFIG)
message(DEFINES: $$DEFINES)
message(QT: $$QT)
message(OUT_PWD: $$OUT_PWD)
message(PWD: $$PWD)
message(GUI_BUILD: $$GUI_BUILD)
message(-----------------------------------)
}

# =====================================================================
# Files

SOURCES += \
  src/airspace/airspacecontroller.cpp \
  src/airspace/airspacetoolbarhandler.cpp \
  src/app/commandline.cpp \
  src/app/navapp.cpp \
  src/app/navappsafemode.cpp \
  src/common/abstractinfobuilder.cpp \
  src/common/airportfiles.cpp \
  src/common/constants.cpp \
  src/common/dialogrecordhelper.cpp \
  src/common/dirtool.cpp \
  src/common/elevationprovider.cpp \
  src/common/filecheck.cpp \
  src/common/formatter.cpp \
  src/common/fueltool.cpp \
  src/common/htmlinfobuilder.cpp \
  src/common/jsoninfobuilder.cpp \
  src/common/jumpback.cpp \
  src/common/mapcolors.cpp \
  src/common/mapflags.cpp \
  src/common/mapmarkers.cpp \
  src/common/mapmarkertypes.cpp \
  src/common/mapresult.cpp \
  src/common/maptools.cpp \
  src/common/maptypes.cpp \
  src/common/maptypesfactory.cpp \
  src/common/proctypes.cpp \
  src/common/settingsmigrate.cpp \
  src/common/symbolpainter.cpp \
  src/common/textplacement.cpp \
  src/common/textpointer.cpp \
  src/common/unit.cpp \
  src/common/unitstringtool.cpp \
  src/common/updatehandler.cpp \
  src/common/vehicleicons.cpp \
  src/connect/connectclient.cpp \
  src/connect/connectdialog.cpp \
  src/connect/xpconnectinstaller.cpp \
  src/db/airspacedialog.cpp \
  src/db/databasedialog.cpp \
  src/db/databaseloader.cpp \
  src/db/databasemanager.cpp \
  src/db/databaseprogressdialog.cpp \
  src/db/dbtools.cpp \
  src/db/dbtypes.cpp \
  src/db/undoredoprogress.cpp \
  src/geo/aircrafttrail.cpp \
  src/geo/coordinateconverter.cpp \
  src/geo/marbleconverter.cpp \
  src/gui/contextmenutool.cpp \
  src/gui/coordinatedialog.cpp \
  src/gui/mainwindow.cpp \
  src/gui/messagesettings.cpp \
  src/gui/runwaytable.cpp \
  src/gui/statusbar.cpp \
  src/gui/statusbareventfilter.cpp \
  src/gui/stylehandler.cpp \
  src/gui/textdialog.cpp \
  src/gui/texteditdialog.cpp \
  src/gui/timedialog.cpp \
  src/gui/updatedialog.cpp \
  src/info/aircraftprogressconfig.cpp \
  src/info/infocontroller.cpp \
  src/logbook/logdatacontroller.cpp \
  src/logbook/logdatadialog.cpp \
  src/logbook/logstatisticsdialog.cpp \
  src/main.cpp \
  src/mapgui/imageexportdialog.cpp \
  src/mapgui/mapairporthandler.cpp \
  src/mapgui/mapcache.cpp \
  src/mapgui/mapcontextmenu.cpp \
  src/mapgui/mapdetailhandler.cpp \
  src/mapgui/mapfunctions.cpp \
  src/mapgui/maplayer.cpp \
  src/mapgui/maplayersettings.cpp \
  src/mapgui/mapmarkhandler.cpp \
  src/mapgui/mappaintwidget.cpp \
  src/mapgui/mapscale.cpp \
  src/mapgui/mapscreenindex.cpp \
  src/mapgui/mapthemehandler.cpp \
  src/mapgui/maptooltip.cpp \
  src/mapgui/mapvisible.cpp \
  src/mapgui/mapwidget.cpp \
  src/mapgui/mapwidgetflags.cpp \
  src/mappainter/mappainter.cpp \
  src/mappainter/mappainteraiaircraft.cpp \
  src/mappainter/mappainterairport.cpp \
  src/mappainter/mappainterairspace.cpp \
  src/mappainter/mappainteraltitude.cpp \
  src/mappainter/mappainterils.cpp \
  src/mappainter/mappaintermark.cpp \
  src/mappainter/mappaintermsa.cpp \
  src/mappainter/mappainternav.cpp \
  src/mappainter/mappainterroute.cpp \
  src/mappainter/mappaintership.cpp \
  src/mappainter/mappaintertop.cpp \
  src/mappainter/mappaintertrail.cpp \
  src/mappainter/mappainteruser.cpp \
  src/mappainter/mappainteruseraircraft.cpp \
  src/mappainter/mappaintervehicle.cpp \
  src/mappainter/mappainterweather.cpp \
  src/mappainter/mappainterwind.cpp \
  src/mappainter/mappaintlayer.cpp \
  src/mappainter/paintcontext.cpp \
  src/marker/distancemarkerdialog.cpp \
  src/marker/holdingmarkerdialog.cpp \
  src/marker/markerdialog.cpp \
  src/marker/patternmarkerdialog.cpp \
  src/marker/rangemarkerdialog.cpp \
  src/online/onlinedatacontroller.cpp \
  src/options/optionchangeflags.cpp \
  src/options/optiondata.cpp \
  src/options/optionsdialog.cpp \
  src/perf/aircraftperfcontroller.cpp \
  src/perf/aircraftperfdialog.cpp \
  src/perf/perfmergedialog.cpp \
  src/print/printdialog.cpp \
  src/print/printsupport.cpp \
  src/profile/profilelabelwidgethoriz.cpp \
  src/profile/profilelabelwidgetvert.cpp \
  src/profile/profileoptionflags.cpp \
  src/profile/profileoptions.cpp \
  src/profile/profilescrollarea.cpp \
  src/profile/profilewidget.cpp \
  src/query/airportquery.cpp \
  src/query/airspacequeries.cpp \
  src/query/airspacequery.cpp \
  src/query/airwayquery.cpp \
  src/query/airwaytrackquery.cpp \
  src/query/infoquery.cpp \
  src/query/mapquery.cpp \
  src/query/procedurequery.cpp \
  src/query/querymanager.cpp \
  src/query/querytypes.cpp \
  src/query/waypointquery.cpp \
  src/query/waypointtrackquery.cpp \
  src/route/customproceduredialog.cpp \
  src/route/flightplanentrybuilder.cpp \
  src/route/parkingdialog.cpp \
  src/route/route.cpp \
  src/route/routealtitude.cpp \
  src/route/routealtitudeleg.cpp \
  src/route/routecalcdialog.cpp \
  src/route/routecommand.cpp \
  src/route/routecontroller.cpp \
  src/route/routeextractor.cpp \
  src/route/routeflags.cpp \
  src/route/routelabel.cpp \
  src/route/routeleg.cpp \
  src/route/routewaypointeditdialog.cpp \
  src/route/runwayselectiondialog.cpp \
  src/routeexport/fetchroutedialog.cpp \
  src/routeexport/routeexport.cpp \
  src/routeexport/routeexportdialog.cpp \
  src/routeexport/routeexportformat.cpp \
  src/routeexport/routemultiexportdialog.cpp \
  src/routeexport/simbriefexportdialog.cpp \
  src/routeexport/simbriefhandler.cpp \
  src/routestring/routestringdialog.cpp \
  src/routestring/routestringreader.cpp \
  src/routestring/routestringtypes.cpp \
  src/routestring/routestringwriter.cpp \
  src/search/abstractsearch.cpp \
  src/search/airporticondelegate.cpp \
  src/search/airportsearch.cpp \
  src/search/column.cpp \
  src/search/columnlist.cpp \
  src/search/logdatasearch.cpp \
  src/search/navicondelegate.cpp \
  src/search/navsearch.cpp \
  src/search/onlinecentersearch.cpp \
  src/search/onlineclientsearch.cpp \
  src/search/onlineserversearch.cpp \
  src/search/proceduresearch.cpp \
  src/search/querybuilder.cpp \
  src/search/randomdepartureairportpickingbycriteria.cpp \
  src/search/randomdestinationairportpickingbycriteria.cpp \
  src/search/searchbasetable.cpp \
  src/search/searchcontroller.cpp \
  src/search/searcheventfilter.cpp \
  src/search/sqlcontroller.cpp \
  src/search/sqlmodel.cpp \
  src/search/sqlproxymodel.cpp \
  src/search/userdatasearch.cpp \
  src/search/usericondelegate.cpp \
  src/track/trackcontroller.cpp \
  src/track/trackmanager.cpp \
  src/userdata/userdatacontroller.cpp \
  src/userdata/userdatadialog.cpp \
  src/userdata/userdataicons.cpp \
  src/weather/weathercontext.cpp \
  src/weather/weathercontexthandler.cpp \
  src/weather/weatherreporter.cpp \
  src/weather/windreporter.cpp \
  src/web/requesthandler.cpp \
  src/web/webapp.cpp \
  src/web/webcontroller.cpp \
  src/web/webmapcontroller.cpp \
  src/web/webtools.cpp \
  src/webapi/abstractactionscontroller.cpp \
  src/webapi/abstractlnmactionscontroller.cpp \
  src/webapi/actionscontrollerindex.cpp \
  src/webapi/airportactionscontroller.cpp \
  src/webapi/mapactionscontroller.cpp \
  src/webapi/simactionscontroller.cpp \
  src/webapi/uiactionscontroller.cpp \
  src/webapi/webapicontroller.cpp

HEADERS  += \
  src/airspace/airspacecontroller.h \
  src/airspace/airspacetoolbarhandler.h \
  src/app/commandline.h \
  src/app/navapp.h \
  src/app/navappsafemode.h \
  src/common/abstractinfobuilder.h \
  src/common/airportfiles.h \
  src/common/constants.h \
  src/common/dialogrecordhelper.h \
  src/common/dirtool.h \
  src/common/elevationprovider.h \
  src/common/filecheck.h \
  src/common/formatter.h \
  src/common/fueltool.h \
  src/common/htmlinfobuilder.h \
  src/common/htmlinfobuilderflags.h \
  src/common/infobuildertypes.h \
  src/common/jsoninfobuilder.h \
  src/common/jumpback.h \
  src/common/mapcolors.h \
  src/common/mapflags.h \
  src/common/mapflagstext.h \
  src/common/mapinvalid.h \
  src/common/mapmarkers.h \
  src/common/mapmarkertypes.h \
  src/common/mapresult.h \
  src/common/maptools.h \
  src/common/maptypes.h \
  src/common/maptypesfactory.h \
  src/common/procflags.h \
  src/common/proctypes.h \
  src/common/settingsmigrate.h \
  src/common/symbolpainter.h \
  src/common/tabindexes.h \
  src/common/textplacement.h \
  src/common/textpointer.h \
  src/common/unit.h \
  src/common/unitstringtool.h \
  src/common/updatehandler.h \
  src/common/vehicleicons.h \
  src/connect/connectclient.h \
  src/connect/connectdialog.h \
  src/connect/xpconnectinstaller.h \
  src/db/airspacedialog.h \
  src/db/databasedialog.h \
  src/db/databaseloader.h \
  src/db/databasemanager.h \
  src/db/databaseprogressdialog.h \
  src/db/dbtools.h \
  src/db/dbtypes.h \
  src/db/undoredoprogress.h \
  src/geo/aircrafttrail.h \
  src/geo/coordinateconverter.h \
  src/geo/marbleconverter.h \
  src/gui/contextmenutool.h \
  src/gui/coordinatedialog.h \
  src/gui/mainwindow.h \
  src/gui/messagesettings.h \
  src/gui/runwaytable.h \
  src/gui/statusbar.h \
  src/gui/statusbareventfilter.h \
  src/gui/stylehandler.h \
  src/gui/textdialog.h \
  src/gui/texteditdialog.h \
  src/gui/timedialog.h \
  src/gui/updatedialog.h \
  src/info/aircraftprogressconfig.h \
  src/info/infocontroller.h \
  src/logbook/logdatacontroller.h \
  src/logbook/logdatadialog.h \
  src/logbook/logstatisticsdialog.h \
  src/mapgui/imageexportdialog.h \
  src/mapgui/mapairporthandler.h \
  src/mapgui/mapcache.h \
  src/mapgui/mapcontextmenu.h \
  src/mapgui/mapdetailhandler.h \
  src/mapgui/mapfunctions.h \
  src/mapgui/maplayer.h \
  src/mapgui/maplayersettings.h \
  src/mapgui/mapmarkhandler.h \
  src/mapgui/mappaintwidget.h \
  src/mapgui/mapscale.h \
  src/mapgui/mapscreenindex.h \
  src/mapgui/mapthemehandler.h \
  src/mapgui/maptooltip.h \
  src/mapgui/mapvisible.h \
  src/mapgui/mapwidget.h \
  src/mapgui/mapwidgetflags.h \
  src/mappainter/mappainter.h \
  src/mappainter/mappainteraiaircraft.h \
  src/mappainter/mappainterairport.h \
  src/mappainter/mappainterairspace.h \
  src/mappainter/mappainteraltitude.h \
  src/mappainter/mappainterils.h \
  src/mappainter/mappaintermark.h \
  src/mappainter/mappaintermsa.h \
  src/mappainter/mappainternav.h \
  src/mappainter/mappainterroute.h \
  src/mappainter/mappaintership.h \
  src/mappainter/mappaintertop.h \
  src/mappainter/mappaintertrail.h \
  src/mappainter/mappainteruser.h \
  src/mappainter/mappainteruseraircraft.h \
  src/mappainter/mappaintervehicle.h \
  src/mappainter/mappainterweather.h \
  src/mappainter/mappainterwind.h \
  src/mappainter/mappaintlayer.h \
  src/mappainter/paintcontext.h \
  src/marker/distancemarkerdialog.h \
  src/marker/holdingmarkerdialog.h \
  src/marker/markerdialog.h \
  src/marker/patternmarkerdialog.h \
  src/marker/rangemarkerdialog.h \
  src/online/onlinedatacontroller.h \
  src/options/optionchangeflags.h \
  src/options/optiondata.h \
  src/options/optionflags.h \
  src/options/optionsdialog.h \
  src/perf/aircraftperfcontroller.h \
  src/perf/aircraftperfdialog.h \
  src/perf/perfmergedialog.h \
  src/print/printdialog.h \
  src/print/printdialogflags.h \
  src/print/printsupport.h \
  src/profile/profilelabelwidgethoriz.h \
  src/profile/profilelabelwidgetvert.h \
  src/profile/profileoptionflags.h \
  src/profile/profileoptions.h \
  src/profile/profilescrollarea.h \
  src/profile/profilewidget.h \
  src/query/airportquery.h \
  src/query/airspacequeries.h \
  src/query/airspacequery.h \
  src/query/airwayquery.h \
  src/query/airwaytrackquery.h \
  src/query/infoquery.h \
  src/query/mapquery.h \
  src/query/procedurequery.h \
  src/query/querymanager.h \
  src/query/querytypes.h \
  src/query/waypointquery.h \
  src/query/waypointtrackquery.h \
  src/route/customproceduredialog.h \
  src/route/flightplanentrybuilder.h \
  src/route/parkingdialog.h \
  src/route/route.h \
  src/route/routealtitude.h \
  src/route/routealtitudeleg.h \
  src/route/routecalcdialog.h \
  src/route/routecommand.h \
  src/route/routecontroller.h \
  src/route/routeextractor.h \
  src/route/routeflags.h \
  src/route/routelabel.h \
  src/route/routelabelflags.h \
  src/route/routeleg.h \
  src/route/routewaypointeditdialog.h \
  src/route/runwayselectiondialog.h \
  src/routeexport/fetchroutedialog.h \
  src/routeexport/routeexport.h \
  src/routeexport/routeexportdata.h \
  src/routeexport/routeexportdialog.h \
  src/routeexport/routeexportflags.h \
  src/routeexport/routeexportformat.h \
  src/routeexport/routemultiexportdialog.h \
  src/routeexport/simbriefexportdialog.h \
  src/routeexport/simbriefhandler.h \
  src/routestring/routestringdialog.h \
  src/routestring/routestringreader.h \
  src/routestring/routestringtypes.h \
  src/routestring/routestringwriter.h \
  src/search/abstractsearch.h \
  src/search/airporticondelegate.h \
  src/search/airportsearch.h \
  src/search/column.h \
  src/search/columnlist.h \
  src/search/logdatasearch.h \
  src/search/navicondelegate.h \
  src/search/navsearch.h \
  src/search/onlinecentersearch.h \
  src/search/onlineclientsearch.h \
  src/search/onlineserversearch.h \
  src/search/proceduresearch.h \
  src/search/querybuilder.h \
  src/search/randomdepartureairportpickingbycriteria.h \
  src/search/randomdestinationairportpickingbycriteria.h \
  src/search/searchbasetable.h \
  src/search/searchcontroller.h \
  src/search/searcheventfilter.h \
  src/search/sqlcontroller.h \
  src/search/sqlmodel.h \
  src/search/sqlmodeltypes.h \
  src/search/sqlproxymodel.h \
  src/search/userdatasearch.h \
  src/search/usericondelegate.h \
  src/track/trackcontroller.h \
  src/track/trackmanager.h \
  src/userdata/userdatacontroller.h \
  src/userdata/userdatadialog.h \
  src/userdata/userdataicons.h \
  src/weather/weathercontext.h \
  src/weather/weathercontexthandler.h \
  src/weather/weatherreporter.h \
  src/weather/windreporter.h \
  src/web/requesthandler.h \
  src/web/webapp.h \
  src/web/webcontroller.h \
  src/web/webflags.h \
  src/web/webmapcontroller.h \
  src/web/webtools.h \
  src/webapi/abstractactionscontroller.h \
  src/webapi/abstractlnmactionscontroller.h \
  src/webapi/actionscontrollerindex.h \
  src/webapi/airportactionscontroller.h \
  src/webapi/mapactionscontroller.h \
  src/webapi/simactionscontroller.h \
  src/webapi/uiactionscontroller.h \
  src/webapi/webapicontroller.h \
  src/webapi/webapirequest.h \
  src/webapi/webapiresponse.h

FORMS += \
  src/connect/connectdialog.ui \
  src/db/airspacedialog.ui \
  src/db/databasedialog.ui \
  src/db/databaseprogressdialog.ui \
  src/gui/coordinatedialog.ui \
  src/gui/mainwindow.ui \
  src/gui/textdialog.ui \
  src/gui/texteditdialog.ui \
  src/gui/timedialog.ui \
  src/gui/updatedialog.ui \
  src/logbook/logdatadialog.ui \
  src/logbook/logstatisticsdialog.ui \
  src/mapgui/imageexportdialog.ui \
  src/marker/distancemarkerdialog.ui \
  src/marker/holdingmarkerdialog.ui \
  src/marker/patternmarkerdialog.ui \
  src/marker/rangemarkerdialog.ui \
  src/options/optionsdialog.ui \
  src/perf/aircraftperfdialog.ui \
  src/perf/perfmergedialog.ui \
  src/print/printdialog.ui \
  src/route/customproceduredialog.ui \
  src/route/parkingdialog.ui \
  src/route/routecalcdialog.ui \
  src/route/routewaypointeditdialog.ui \
  src/route/runwayselectiondialog.ui \
  src/routeexport/fetchroutedialog.ui \
  src/routeexport/routeexportdialog.ui \
  src/routeexport/routemultiexportdialog.ui \
  src/routeexport/simbriefexportdialog.ui \
  src/routestring/routestringdialog.ui \
  src/userdata/userdatadialog.ui

RESOURCES += littlenavmap.qrc

# =====================================================================
# Automatic GUI test - use "qmake CONFIG+=guitest" to build a test program instead of the application
guitest {
  QT += testlib
  TARGET = littlenavmap_guitest
  CONFIG += console
  CONFIG -= app_bundle
  SOURCES -= src/main.cpp
  QT += gui-private
  SOURCES += tests/gui/guitest.cpp tests/gui/bugtest.cpp tests/gui/commandtest.cpp tests/gui/formattest.cpp tests/gui/resulttest.cpp tests/gui/menutest.cpp \
    tests/gui/proceduretest.cpp tests/gui/flighttest.cpp tests/gui/routeflighttest.cpp tests/gui/webtest.cpp tests/gui/onlinetest.cpp \
    tests/gui/scenerytest.cpp tests/gui/datafiletest.cpp tests/gui/windowtest.cpp tests/gui/optiontest.cpp
  HEADERS += tests/gui/bugtest.h tests/gui/testhelp.h
  INCLUDEPATH += $$PWD/tests/gui
  # Tests call private methods
  QMAKE_CXXFLAGS += -fno-access-control
}

# =====================================================================
# Add API key resource only if it exists
exists($$PWD/../little_navmap_keys) {
  RESOURCES += keys.qrc
}

ICON = resources/icons/littlenavmap.icns

TRANSLATIONS = \
  translations/littlenavmap_de.ts \
  translations/littlenavmap_es.ts \
  translations/littlenavmap_fr.ts \
  translations/littlenavmap_it.ts \
  translations/littlenavmap_pt_BR.ts \
  translations/littlenavmap_ru.ts \
  translations/littlenavmap_zh.ts

TRANSLATION_LANGUAGES = de es fr it pt_BR ru zh

OTHER_FILES += \
  $$files(build/*, true) \
  $$files(timezone/*, true) \
  $$files(wmm/*, true) \
  $$files(navdata/*, true) \
  $$files(desktop/*, true) \
  $$files(etc/*, true) \
  $$files(help/*, true) \
  $$files(web/*, true) \
  $$files(marble/*, true) \
  $$files(.github/*, true) \
  $$files(etc/*, true) \
  .gitignore \
  translations/*.ts \
  BUILD.txt \
  CHANGELOG.txt \
  LICENSE.txt \
  README.txt \
  README.md \
  htmltidy.cfg \
  uncrustify.cfg

# =====================================================================
# Local deployment commands for development

# =====================================================================
# Linux - Copy help and Marble plugins and data
unix:!macx {
  isEqual(DEPLOY_SHALLOW, "true") {
    UPDATE=-u
  }

  copydata.commands = mkdir -p $$OUT_PWD/plugins &&
  copydata.commands += cp $$UPDATE -avf \
    $$MARBLE_LIB_PATH/marble/plugins/libCachePlugin.so \
    $$MARBLE_LIB_PATH/marble/plugins/libAtmospherePlugin.so \
    $$MARBLE_LIB_PATH/marble/plugins/libCompassFloatItem.so \
    $$MARBLE_LIB_PATH/marble/plugins/libLabelFloatItem.so \
    $$MARBLE_LIB_PATH/marble/plugins/libGraticulePlugin.so \
    $$MARBLE_LIB_PATH/marble/plugins/libKmlPlugin.so \
    $$MARBLE_LIB_PATH/marble/plugins/libPn2Plugin.so \
    $$MARBLE_LIB_PATH/marble/plugins/libMapScaleFloatItem.so \
    $$MARBLE_LIB_PATH/marble/plugins/libNavigationFloatItem.so \
    $$MARBLE_LIB_PATH/marble/plugins/libOverviewMap.so \
    $$OUT_PWD/plugins &&
  copydata.commands += mkdir -p $$OUT_PWD/translations &&
  copydata.commands += cp $$UPDATE -avf $$PWD/translations/*.qm $$OUT_PWD/translations &&
  copydata.commands += cp $$UPDATE -avf $$ATOOLS_INC_PATH/../translations/*.qm $$OUT_PWD/translations &&
  copydata.commands += cp $$UPDATE -avf $$MARBLE_INC_PATH/../translations/*.qm $$OUT_PWD/translations &&
  copydata.commands += cp $$UPDATE -avf $$PWD/help $$OUT_PWD &&
  copydata.commands += cp $$UPDATE -avf $$PWD/web $$OUT_PWD &&
  copydata.commands += cp $$UPDATE -avf $$PWD/timezone $$OUT_PWD &&
  copydata.commands += cp $$UPDATE -avf $$PWD/wmm $$OUT_PWD &&
  copydata.commands += cp $$UPDATE -avf $$PWD/marble/data $$OUT_PWD &&
  copydata.commands += cp $$UPDATE -vf $$PWD/desktop/littlenavmap*.sh $$OUT_PWD &&
  copydata.commands += chmod -v a+x $$OUT_PWD/littlenavmap*.sh
}

# =====================================================================
# Mac OS X - Copy help and Marble plugins and data
macx {
  copydata.commands += cp $$UPDATE -Rv $$PWD/help $$OUT_PWD/littlenavmap.app/Contents/MacOS &&
  copydata.commands += cp $$UPDATE -Rv $$PWD/web $$OUT_PWD/littlenavmap.app/Contents/MacOS &&
  copydata.commands += cp $$UPDATE -Rv $$PWD/timezone $$OUT_PWD/littlenavmap.app/Contents/MacOS &&
  copydata.commands += cp $$UPDATE -Rv $$PWD/wmm $$OUT_PWD/littlenavmap.app/Contents/MacOS &&
  copydata.commands += cp $$UPDATE -Rv $$PWD/marble/data $$OUT_PWD/littlenavmap.app/Contents/MacOS &&
  copydata.commands += cp $$UPDATE -vf $$PWD/translations/*.qm $$OUT_PWD/littlenavmap.app/Contents/MacOS &&
  copydata.commands += cp $$UPDATE -vf $$ATOOLS_INC_PATH/../translations/*.qm $$OUT_PWD/littlenavmap.app/Contents/MacOS &&
  copydata.commands += cp $$UPDATE -vf $$MARBLE_INC_PATH/../translations/*.qm $$OUT_PWD/littlenavmap.app/Contents/MacOS
}

# =====================================================================
# Deployment commands

# =====================================================================
# Linux specific deploy target
unix:!macx {
  DEPLOY_DIR=\"$$DEPLOY_BASE/$$TARGET_NAME\"
  DEPLOY_DIR_LIB=\"$$DEPLOY_BASE/$$TARGET_NAME/lib\"

  isEqual(DEPLOY_SHALLOW, "true") {
    UPDATE=-u
  }

  !isEqual(DEPLOY_SHALLOW, "true") {
    deploy.commands += rm -Rfv $$DEPLOY_DIR &&
  }
  deploy.commands += mkdir -pv $$DEPLOY_DIR/translations &&
  deploy.commands += mkdir -pv $$DEPLOY_DIR_LIB &&
  deploy.commands += mkdir -pv $$DEPLOY_DIR_LIB/tls &&
  deploy.commands += mkdir -pv $$DEPLOY_DIR_LIB/iconengines &&
  deploy.commands += mkdir -pv $$DEPLOY_DIR_LIB/imageformats &&
  deploy.commands += mkdir -pv $$DEPLOY_DIR_LIB/platforms &&
  deploy.commands += mkdir -pv $$DEPLOY_DIR_LIB/platformthemes &&
  deploy.commands += mkdir -pv $$DEPLOY_DIR_LIB/printsupport &&
  deploy.commands += mkdir -pv $$DEPLOY_DIR_LIB/sqldrivers &&
  deploy.commands += echo $$VERSION_NUMBER > $$DEPLOY_DIR/version.txt &&
  deploy.commands += echo $$GIT_REVISION_FULL > $$DEPLOY_DIR/revision.txt &&
  deploy.commands += cp $$UPDATE -Rvf $$MARBLE_LIB_PATH/*.so* $$DEPLOY_DIR_LIB &&
  deploy.commands += patchelf --set-rpath \'\$\$ORIGIN/.\' $$DEPLOY_DIR_LIB/libmarblewidget-lnm-qt6.so* &&
  deploy.commands += cp $$UPDATE -Rvf $$OUT_PWD/plugins $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -Rvf $$OUT_PWD/data $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -Rvf $$OUT_PWD/help $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -Rvf $$OUT_PWD/web $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -Rvf $$OUT_PWD/timezone $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -Rvf $$OUT_PWD/wmm $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -Rvf $$OUT_PWD/littlenavmap $$DEPLOY_DIR &&
  for(TL, TRANSLATION_LANGUAGES) {
    exists($$[QT_INSTALL_TRANSLATIONS]/qt_$${TL}.qm) {
      deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_TRANSLATIONS]/qt_$${TL}.qm  $$DEPLOY_DIR/translations &&
    }
    exists($$[QT_INSTALL_TRANSLATIONS]/qt_$${TL}.qm) {
      deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_TRANSLATIONS]/qtbase_$${TL}.qm  $$DEPLOY_DIR/translations &&
    }
  } &&
  deploy.commands += cp $$UPDATE -Rvf $$OUT_PWD/translations $$DEPLOY_DIR &&
  exists($$DATABASE_BASE) : deploy.commands += cp $$UPDATE -Rvf $$DATABASE_BASE $$DEPLOY_DIR &&
  exists($$HELP_BASE) : deploy.commands += cp $$UPDATE -Rvf $$HELP_BASE/* $$DEPLOY_DIR/help &&
  deploy.commands += cp $$UPDATE -vf $$PWD/desktop/\"Little Navmap Portable Linux.sh\" $$DEPLOY_DIR/\"Little Navmap Portable.sh\" &&
  deploy.commands += cp $$UPDATE -vf $$PWD/desktop/linux-qt.conf $$DEPLOY_DIR/qt.conf &&
  deploy.commands += cp $$UPDATE -vf $$PWD/CHANGELOG.txt $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -vf $$PWD/README.txt $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -vf $$PWD/LICENSE.txt $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -vf $$PWD/resources/icons/littlenavmap.svg $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -vf \"$$PWD/desktop/Little Navmap.desktop\" $$DEPLOY_DIR &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/tls/lib*.so*  $$DEPLOY_DIR_LIB/tls &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/iconengines/libqsvgicon.so*  $$DEPLOY_DIR_LIB/iconengines &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/imageformats/libqgif.so*  $$DEPLOY_DIR_LIB/imageformats &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/imageformats/libqjpeg.so*  $$DEPLOY_DIR_LIB/imageformats &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/imageformats/libqsvg.so*  $$DEPLOY_DIR_LIB/imageformats &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/platforms/libqeglfs.so*  $$DEPLOY_DIR_LIB/platforms &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/platforms/libqlinuxfb.so*  $$DEPLOY_DIR_LIB/platforms &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/platforms/libqminimal.so*  $$DEPLOY_DIR_LIB/platforms &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/platforms/libqminimalegl.so*  $$DEPLOY_DIR_LIB/platforms &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/platforms/libqoffscreen.so*  $$DEPLOY_DIR_LIB/platforms &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/platforms/libqxcb.so*  $$DEPLOY_DIR_LIB/platforms &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/platforms/libqwayland*.so*  $$DEPLOY_DIR_LIB/platforms &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/platformthemes/libqgtk*.so*  $$DEPLOY_DIR_LIB/platformthemes &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/printsupport/libcupsprintersupport.so*  $$DEPLOY_DIR_LIB/printsupport &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_PLUGINS]/sqldrivers/libqsqlite.so*  $$DEPLOY_DIR_LIB/sqldrivers &&
  exists(/usr/lib/x86_64-linux-gnu/libssl.so) : deploy.commands += cp $$UPDATE -vfaL /usr/lib/x86_64-linux-gnu/libssl.so $$DEPLOY_DIR_LIB &&
  exists(/usr/lib/x86_64-linux-gnu/libcrypto.so) : deploy.commands += cp $$UPDATE -vfaL /usr/lib/x86_64-linux-gnu/libcrypto.so $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libicudata.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libicui18n.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libicuuc.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6Core5Compat.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6Concurrent.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6Core.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6DBus.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6Gui.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6Network.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6PrintSupport.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6Sql.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6Svg.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6Widgets.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6XcbQpa.so*  $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6Xml.so* $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6WaylandClient.so* $$DEPLOY_DIR_LIB &&
  deploy.commands += cp $$UPDATE -vfa $$[QT_INSTALL_LIBS]/libQt6OpenGL.so* $$DEPLOY_DIR_LIB
  !isEqual(DEPLOY_SHALLOW, "true") {
    deploy.commands += && rm -fv $$DEPLOY_DIR_LIB/lib*.so.*.debug $$DEPLOY_DIR_LIB/*/lib*.so.*.debug && echo
  }
}

# =====================================================================
# Mac specific deploy target
macx {
  isEqual(GUI_BUILD, "true") {
    # Needs "-rpath" in GUI
    INSTALL_MARBLE_DYLIB_CMD=install_name_tool -change  $$INSTALL_MARBLE_DYLIB \
           -rpath @executable_path/../Frameworks/libmarblewidget-lnm-qt6.dylib $$OUT_PWD/littlenavmap.app/Contents/PlugIns
  } else {
    # Command line version
    INSTALL_MARBLE_DYLIB_CMD=install_name_tool -change  $$INSTALL_MARBLE_DYLIB \
           @executable_path/../Frameworks/libmarblewidget-lnm-qt6.dylib $$OUT_PWD/littlenavmap.app/Contents/PlugIns
  }

  DEPLOY_APP=\"$$PWD/../deploy/Little Navmap.app\"
  DEPLOY_DIR=\"$$PWD/../deploy\"

  message(INSTALL_MARBLE_DYLIB_CMD: $$INSTALL_MARBLE_DYLIB_CMD)

  deploy.commands = rm -Rfv $$DEPLOY_APP &&
  deploy.commands += mkdir -p $$OUT_PWD/littlenavmap.app/Contents/PlugIns &&
  deploy.commands += mkdir -p $$OUT_PWD/littlenavmap.app/Contents/Frameworks &&
  exists($$DATABASE_BASE) : deploy.commands += cp -Rvf $$DATABASE_BASE $$OUT_PWD/littlenavmap.app/Contents/MacOS &&
  exists($$HELP_BASE) : deploy.commands += cp -Rvf $$HELP_BASE/* $$OUT_PWD/littlenavmap.app/Contents/MacOS/help &&

  deploy.commands += cp -Rfv $$MARBLE_LIB_PATH/libmarblewidget-lnm-qt6*.dylib $$OUT_PWD/littlenavmap.app/Contents/Frameworks &&
  deploy.commands += cp -Rvf \
    $$MARBLE_LIB_PATH/plugins/libCachePlugin.so \
    $$MARBLE_LIB_PATH/plugins/libAtmospherePlugin.so \
    $$MARBLE_LIB_PATH/plugins/libCompassFloatItem.so \
    $$MARBLE_LIB_PATH/plugins/libLabelFloatItem.so \
    $$MARBLE_LIB_PATH/plugins/libGraticulePlugin.so \
    $$MARBLE_LIB_PATH/plugins/libKmlPlugin.so \
    $$MARBLE_LIB_PATH/plugins/libPn2Plugin.so \
    $$MARBLE_LIB_PATH/plugins/libMapScaleFloatItem.so \
    $$MARBLE_LIB_PATH/plugins/libNavigationFloatItem.so \
    $$MARBLE_LIB_PATH/plugins/libOverviewMap.so \
    $$OUT_PWD/littlenavmap.app/Contents/PlugIns &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libCachePlugin.so &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libAtmospherePlugin.so &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libCompassFloatItem.so &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libLabelFloatItem.so &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libGraticulePlugin.so &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libKmlPlugin.so &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libPn2Plugin.so &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libMapScaleFloatItem.so &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libNavigationFloatItem.so &&
  deploy.commands +=  $$INSTALL_MARBLE_DYLIB_CMD/libOverviewMap.so &&
  deploy.commands += $$[QT_INSTALL_BINS]/macdeployqt littlenavmap.app $$MACDEPLOY_FLAGS &&
  deploy.commands += cp -vf $$PWD/desktop/\"Little Navmap Portable macOS.command\" $$DEPLOY_DIR/\"Little Navmap Portable.command\" &&
  deploy.commands += cp -Rfv $$OUT_PWD/littlenavmap.app $$DEPLOY_APP &&
  for(TL, TRANSLATION_LANGUAGES) {
    exists($$[QT_INSTALL_TRANSLATIONS]/qt_$${TL}.qm) {
      deploy.commands += cp -vfa $$[QT_INSTALL_TRANSLATIONS]/qt_$${TL}.qm  $$DEPLOY_APP/Contents/MacOS &&
    }
    exists($$[QT_INSTALL_TRANSLATIONS]/qt_$${TL}.qm) {
      deploy.commands += cp -vfa $$[QT_INSTALL_TRANSLATIONS]/qtbase_$${TL}.qm  $$DEPLOY_APP/Contents/MacOS &&
    }
  } &&
  deploy.commands += cp -fv $$PWD/CHANGELOG.txt $$DEPLOY_APP/Contents/MacOS &&
  deploy.commands += cp -fv $$PWD/build/mac/Info.plist $$ $$DEPLOY_APP/Contents &&
  deploy.commands += echo $$VERSION_NUMBER > $$DEPLOY_DIR/version-LittleNavmap.txt &&
  deploy.commands += echo $$GIT_REVISION_FULL > $$DEPLOY_DIR/revision-LittleNavmap.txt &&
  deploy.commands += cp -fv $$PWD/LICENSE.txt $$DEPLOY_DIR &&
  deploy.commands += cp -fv $$PWD/README.txt $$DEPLOY_DIR/README-LittleNavmap.txt &&
  deploy.commands += cp -fv $$PWD/CHANGELOG.txt $$DEPLOY_DIR/CHANGELOG-LittleNavmap.txt
}

# =====================================================================
# Windows specific deploy target to "deploy\Little Navmap win64"
win32 {
  defineReplace(p){return ($$shell_quote($$shell_path($$1)))}

  RC_ICONS = resources/icons/littlenavmap64.ico
  RC_ICONS += resources/icons/littlenavmapdoc.ico

  # Always use release instead of suffix "d" to avoid problems loading library twice
  CONFIG(debug, debug|release) : DLL_SUFFIX=d
  CONFIG(release, debug|release) : DLL_SUFFIX=

  WIN_TARGET_NAME="$$TARGET_NAME $$WINARCH"

  deploy.commands = rmdir /S /Q $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &
  deploy.commands += mkdir $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/translations) &&
  deploy.commands += mkdir $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += echo $$WINARCH-$$VERSION_NUMBER > $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/version.txt) &&
  deploy.commands += echo $$GIT_REVISION_FULL > $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/revision.txt) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libCachePlugin$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libAtmospherePlugin$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libCompassFloatItem$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libLabelFloatItem$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libGraticulePlugin$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libKmlPlugin$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libPn2Plugin$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libMapScaleFloatItem$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libNavigationFloatItem$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../plugins/libOverviewMap$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/plugins) &&
  deploy.commands += xcopy /F $$p($$OUT_PWD/$${TARGET}.exe) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  !isEqual(ATOOLS_NO_CRASHHANDLER, "true") {
    isEqual(CONF_TYPE, "release") {
      deploy.commands += xcopy /F $$p($$OUT_PWD/$${TARGET}.debug) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
    }
  }
  deploy.commands += xcopy /F $$p($$PWD/CHANGELOG.txt) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$PWD/README.txt) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$PWD/LICENSE.txt) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += copy $$p($$PWD/desktop/Little Navmap Portable Win.cmd) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/Little Navmap Portable.cmd) &&
  deploy.commands += copy $$p($$PWD/desktop/win-qt.conf) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/qt.conf) &&
  for(TL, TRANSLATION_LANGUAGES) {
    exists($$[QT_INSTALL_TRANSLATIONS]/qt_$${TL}.qm) {
      deploy.commands += xcopy /F /Y $$p($$[QT_INSTALL_TRANSLATIONS]/qt_$${TL}.qm) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/translations) &&
    }
    exists($$[QT_INSTALL_TRANSLATIONS]/qt_$${TL}.qm) {
      deploy.commands += xcopy /F /Y $$p($$[QT_INSTALL_TRANSLATIONS]/qtbase_$${TL}.qm) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/translations) &&
    }
  } &&
  deploy.commands += xcopy /F /Y $$p($$PWD/translations/*.qm) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/translations) &&
  deploy.commands += xcopy /F $$p($$ATOOLS_INC_PATH/../translations/*.qm) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/translations) &&
  deploy.commands += xcopy /F $$p($$MARBLE_INC_PATH/../translations/*.qm) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/translations) &&
  exists($$DATABASE_BASE) : deploy.commands += xcopy /I /S /E /F /Y $$p($$DATABASE_BASE) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/little_navmap_db) &&
  exists($$HELP_BASE) : deploy.commands += xcopy /I /S /E /F /Y $$p($$HELP_BASE) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/help) &&
  deploy.commands += xcopy /I /S /E /F /Y $$p($$PWD/help/*) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/help/) &&
  deploy.commands += xcopy /I /S /E /F /Y $$p($$PWD/web) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/web) &&
  deploy.commands += xcopy /I /S /E /F /Y $$p($$PWD/timezone) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/timezone) &&
  deploy.commands += xcopy /I /S /E /F /Y $$p($$PWD/wmm) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/wmm) &&
  deploy.commands += xcopy /I /S /E /F /Y $$p($$PWD/navdata) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/navdata) &&
  deploy.commands += xcopy /I /S /E /F /Y $$p($$PWD/marble/data) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/data) &&
  deploy.commands += xcopy /I /S /E /F /Y $$p($$PWD/etc) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/etc) &&
  deploy.commands += copy /Y $$p($$SIMCONNECT_PATH_WIN64_MSFS_2024/lib/SimConnect.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/SimConnect_msfs_2024.dll) &&
  deploy.commands += copy /Y $$p($$SIMCONNECT_PATH_WIN64_MSFS_2020/lib/SimConnect.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/SimConnect_msfs_2020.dll) &&
  deploy.commands += xcopy /F $$p($$MARBLE_LIB_PATH/../libmarblewidget-lnm-qt6$${DLL_SUFFIX}.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/libgcc*.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/libstdc*.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/libwinpthread*.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$OPENSSL_PATH_WIN/libcrypto*.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$OPENSSL_PATH_WIN/libssl*.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/Qt6Core.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/Qt6Core5Compat.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/Qt6Widgets.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/Qt6Gui.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/Qt6Network.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/Qt6PrintSupport.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/Qt6Sql.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/Qt6Xml.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_BINS]/Qt6Svg.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME) &&
  deploy.commands += mkdir $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/iconengines) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/iconengines/qsvgicon.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/iconengines) &&
  deploy.commands += mkdir $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/imageformats) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/imageformats/qgif.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/imageformats) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/imageformats/qico.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/imageformats) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/imageformats/qjpeg.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/imageformats) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/imageformats/qsvg.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/imageformats) &&
  deploy.commands += mkdir $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/platforms) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/platforms/qdirect2d.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/platforms) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/platforms/qminimal.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/platforms) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/platforms/qoffscreen.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/platforms) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/platforms/qwindows.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/platforms) &&
  deploy.commands += mkdir $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/sqldrivers) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/sqldrivers/qsqlite.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/sqldrivers) &&
  deploy.commands += mkdir $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/tls) &&
  deploy.commands += xcopy /F $$p($$[QT_INSTALL_PLUGINS]/tls/qopensslbackend.dll) $$p($$DEPLOY_BASE/$$WIN_TARGET_NAME/tls)
}

# =====================================================================
# Additional targets

# Need to copy data when compiling
all.depends = copydata

# Deploy needs compiling before
deploy.depends = all

QMAKE_EXTRA_TARGETS += deploy copydata all

!isEqual(ATOOLS_NO_CRASHHANDLER, "true") {
  isEqual(CONF_TYPE, "release") {
    # Copy debug executable and strip original
    win32 {
      defineReplace(p){return ($$shell_quote($$shell_path($$1)))}
      QMAKE_POST_LINK = copy $$p($$OUT_PWD/$${TARGET}.exe) $$p($$OUT_PWD/$${TARGET}.debug) && \
                        strip $$p($$OUT_PWD/$${TARGET}.exe)
    } else {
      QMAKE_POST_LINK = cp -avf $$OUT_PWD/$${TARGET} $$OUT_PWD/$${TARGET}.debug && strip $$OUT_PWD/$${TARGET}
    }
  }
}

