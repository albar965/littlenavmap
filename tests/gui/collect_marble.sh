#!/bin/bash
# Collects headers, translations, library and plugins of Marble since "install" does not do this on Windows and macOS.
# collect_marble.sh <Marble sources> <Marble build folder> <target folder>
set -euo pipefail

SRC=$1
BUILD=$2
TARGET=$3
LIB=$SRC/src/lib/marble

mkdir -p "$TARGET/include/marble" "$TARGET/lib/plugins" "$TARGET/translations"
cp "$SRC"/translations/*.qm "$TARGET/translations"
cp "$BUILD/src/lib/marble/marble_export.h" "$TARGET/include/marble"

for DIR in . blendings geodata geodata/data geodata/graphicsitem geodata/handlers/kml geodata/handlers/dgml geodata/parser \
           geodata/scene geodata/writer geodata/writers/kml geodata/writers/dgml graphicsview layers projections; do
  find "$LIB/$DIR" -maxdepth 1 -name '*.h' -exec cp {} "$TARGET/include/marble" \;
done

PLUGINS="CachePlugin AtmospherePlugin CompassFloatItem LabelFloatItem GraticulePlugin KmlPlugin Pn2Plugin MapScaleFloatItem
         NavigationFloatItem OverviewMap"

if [ "$(uname)" = Darwin ]; then
  NAME=libmarblewidget-lnm-qt6
  cp -R "$BUILD"/src/lib/marble/$NAME*.dylib "$TARGET/lib"
  OLD=$(otool -D "$TARGET/lib/$NAME.dylib" | tail -1)
  FILE="$TARGET/lib/$(readlink "$TARGET/lib/$NAME.dylib" || echo $NAME.dylib)"
  # Library is found by using the rpath of the program
  install_name_tool -id "@rpath/$NAME.dylib" "$FILE"
  codesign --force --sign - "$FILE"
  for PLUGIN in $PLUGINS; do
    cp "$(find "$BUILD" -name "lib$PLUGIN.so" | head -1)" "$TARGET/lib/plugins"
    install_name_tool -change "$OLD" "@rpath/$NAME.dylib" "$TARGET/lib/plugins/lib$PLUGIN.so"
    codesign --force --sign - "$TARGET/lib/plugins/lib$PLUGIN.so"
  done
else
  for PLUGIN in $PLUGINS; do
    cp "$(find "$BUILD" -name "*$PLUGIN.dll" | head -1)" "$TARGET/lib/plugins"
  done
fi
