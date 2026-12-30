GhostKit build kit (JUCE 8.0.4 is fetched automatically by CMake - internet needed on first build)

WINDOWS
 1. Install: Visual Studio 2022 (Desktop development with C++), CMake, Git
 2. Double-click build_windows.bat
 3. Right-click install_windows.bat -> Run as administrator
    (optional: open GhostKit.iss in Inno Setup and Compile -> Output\GhostKit-Setup.exe)
 4. FL Studio: Options > Manage plugins > Find installed plugins,
    then Channel Rack "+" > More plugins > GhostKit

MAC
 1. Install Xcode command line tools, CMake, Git
 2. Run ./build_install_mac.sh

NO VISUAL STUDIO? BUILD IN THE CLOUD (free)
 1. Create a free GitHub account and a new repository.
 2. Upload everything in this folder (including the hidden .github folder) to it.
 3. Open the Actions tab -> "Build GhostKit VST3" -> wait ~10 min.
 4. Open the finished run, download the "GhostKit-VST3-Windows" artifact, unzip it.
 5. Copy the GhostKit.vst3 folder to C:\Program Files\Common Files\VST3\ and rescan in FL Studio.

FONT (Coolvetica Regular)
 Put Coolvetica.ttf (or .otf) in the Assets folder, then build. It gets embedded in the plugin.
 The font is free for personal use only (Typodermic Fonts). If you build on GitHub, use a PRIVATE repo.

DRUM PADS (MIDI note)
 Kick 36, Kick 2 35, Snare 38, Low Snare 40, Closed HH 42, Open HH 46, Open HH 2 44, Ride 51,
 Crash 49, Crash 2 57, Splash 55, Floor Tom 41, Low Tom 45, Mid Tom 47, High Tom 50,
 Rim 37, Tom 48. Every note PocketDrums sends has a pad here.

AI DYNAMICS
 Rule-based: accents and softens hits by their position in a 4/4 bar. 0% = your velocities untouched.
 Clock: a metronome click routed to GhostKit's sidechain input (needs about 5 steady clicks, 40-240 BPM),
 otherwise the host tempo while playing. An accented (louder) click marks beat 1.
 Standalone: unmute the audio input in Options > Audio/MIDI Settings.
