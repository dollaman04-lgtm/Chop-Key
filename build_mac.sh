#!/bin/bash
# Builds ChopKey (AU + VST3 + Standalone app) on a Mac and installs the plugins.
set -e
cd "$(dirname "$0")"

if ! xcode-select -p >/dev/null 2>&1; then
  echo "Installing Apple command line tools (a window will pop up)..."
  xcode-select --install
  echo "Run this script again when that install finishes."
  exit 1
fi

if ! command -v cmake >/dev/null 2>&1; then
  if command -v brew >/dev/null 2>&1; then
    brew install cmake
  else
    echo "CMake is missing. Install Homebrew (https://brew.sh) then run: brew install cmake"
    exit 1
  fi
fi

cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j "$(sysctl -n hw.ncpu)"

# Make Logic / the MPC app notice the new Audio Unit
killall -9 AudioComponentRegistrar 2>/dev/null || true

echo
echo "Done."
echo "  AU   -> ~/Library/Audio/Plug-Ins/Components/ChopKey.component"
echo "  VST3 -> ~/Library/Audio/Plug-Ins/VST3/ChopKey.vst3"
echo "  App  -> $(pwd)/build/ChopKey_artefacts/Release/Standalone/ChopKey.app"
