#!/bin/sh
# Builds the program that plays finished games, with the library it needs beside it: build/alone/alone and build/alone/libSDL3.0.dylib.
# `engine ship` copies both into every app that it makes, so whoever makes a game needs neither a compiler nor Homebrew.
set -e
cd "$(dirname "$0")/.."
export PATH="$HOME/.blood/bin:$PATH" BLOOD_CC="${BLOOD_CC:-/usr/bin/clang}"
rm -rf build/alone.new && mkdir -p build/alone.new
${TURN:-} blood build alone -o build/alone.new/alone ${KIND---release}
cd build/alone.new
from=$(otool -L alone | awk '/libSDL3/ {print $1}')
cp "$from" libSDL3.0.dylib && chmod u+w libSDL3.0.dylib
install_name_tool -id @rpath/libSDL3.0.dylib libSDL3.0.dylib
install_name_tool -change "$from" @rpath/libSDL3.0.dylib -add_rpath @executable_path/../Frameworks alone
# Changing them broke the seal that every program has here.
for f in libSDL3.0.dylib alone; do codesign --force --sign - "$f"; done
if otool -L alone libSDL3.0.dylib | grep -q "/opt/homebrew\|/usr/local"; then echo "It would still need something from Homebrew:"; otool -L alone libSDL3.0.dylib; exit 1; fi
cd ../..
rm -rf build/alone && mv build/alone.new build/alone
echo "build/alone is ready"
