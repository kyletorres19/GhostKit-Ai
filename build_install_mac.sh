#!/bin/bash
# Requires: Xcode command line tools, CMake, Git
set -e
cd "$(dirname "$0")"
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release --target GhostKit_VST3
mkdir -p ~/Library/Audio/Plug-Ins/VST3
rm -rf ~/Library/Audio/Plug-Ins/VST3/GhostKit.vst3
cp -R build/GhostKit_artefacts/Release/VST3/GhostKit.vst3 ~/Library/Audio/Plug-Ins/VST3/
echo "Installed. In FL Studio: Options > Manage plugins > Find installed plugins"
