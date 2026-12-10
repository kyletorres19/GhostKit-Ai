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

DRUM PADS (14)
 GhostKit includes: Kick, Snare, Closed Hi-Hat, Open Hi-Hat, Ride Hi-Hat, High Tom, Mid Tom, Floor Tom,
 Crash, Ride, Splash, Low Snare, Crash 2 and Kick 2.
 Default MIDI notes: Kick 36, Snare 38, Closed HH 42, Open HH 46, Ride HH 44, High Tom 50, Mid Tom 47, Floor Tom 41,
 Crash 49, Ride 51, Splash 55, Low Snare 39, Crash 2 57, Kick 2 35.

ADVANCED SETTINGS (Ghosts / Rudiments)
 Press ADVANCED in the header. With Ghost Notes on, snare hits (MIDI note 38 or the pad) get automatic ghost notes
 and rudiments (flam, drag, double stroke, paradiddle). Drummer Style (Natural/Tight/Loose/Busy) sets the linked values;
 editing one switches the style to Custom. Flams and drags delay the main hit by a few ms. Uses host tempo (120 bpm if none).

FLOOR TOM TAB (Advanced Settings)
 Press ADVANCED, then the FLOOR TOM tab (next to GHOSTS / RUDIMENTS). It shapes the Floor Tom pad (default MIDI note 41):
  Enable floor expression : on/off for everything below.
  Protect fills           : no rudiments when another tom was hit within half a beat.
  Pattern                 : Auto (any hit) / Every Hit / Every 2nd Hit / Every 4th Hit may get a rudiment.
  Expression %            : how strongly the accent and soft ranges are applied.
  Accent min / max        : hard hits (velocity 96+) are lifted this % of the way to velocity 127.
  Soft min / max          : soft hits (velocity 64 and below) are pulled down by this % (scaled by 50%).
  Rudiment / Feel / Speed : None, Flam, Drag or Double Stroke; Natural/Tight/Loose/Swung; Auto/Slow/Medium/Fast.
  Rudiment %              : chance that an eligible hit gets the rudiment.   Pulse strength: loudness of the extra strokes.
 Flams and drags delay the main hit by a few ms. RESET DEFAULTS resets only the tab you are looking at.

BYPASS
 The BYPASS button (top left, under the logo) switches the whole instrument off: new hits are ignored and anything still
 ringing fades out in 10 ms. It is the same switch as the host's own bypass button and can be automated or mapped to a CC.

SAMPLES MENU (per-pad controls)
 Press SAMPLES in the header. For every pad: MUTE, SOLO, DECAY (shortens the hit), SAMPLE START (skips into a loaded WAV),
 TONE (darker / brighter), VEL SENS (how much velocity matters, 0% = fixed) and CHOKE group (A-D; pads in a group cut each
 other off - the three hi-hats start in group A). Volume, pan and tune stay on the main screen.

MIDI MENU (mapping)
 Press MIDI in the header.
  NOTE MAP : every pad (and the ghost note) has its own MIDI note. Use the slider, or press LEARN and play a note.
             Several pads can share a note (layering). RESET NOTES restores the General MIDI layout.
  CC MAP   : map any CC to Humanize, Ghost Level, Ghost Frequency, Bypass and each pad's Volume, Pan, Tune, Decay and Mute.
             Press LEARN, then move a knob on your controller. On/off targets switch on at CC value 64 and above.
  CHANNEL  : listen to all channels (Omni) or just one.
 Note and CC mappings are saved with the project. The on-screen pads always work, whatever notes are mapped.
