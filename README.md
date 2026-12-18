# ASampler

A drum and chop sampler plugin (VST3) in the spirit of the MPC, made for
producers who work with a screen reader. Its first user is a blind hip-hop
producer on NVDA and REAPER, and most design decisions come from that.

The idea is simple: everything you can change is a normal host parameter, so
REAPER's FX parameter list gives you the whole instrument without any custom
screen. On top of that there is a small keyboard-driven editor for the things
a parameter can't do, like loading files, chopping, or setting a slice point
by ear. Whatever happens is spoken through your own screen reader, in your
own voice and speed.

## What it does

- 32 pads in two banks of 16. Each pad holds up to 8 samples as layers
  (velocity, round robin, random, or key zones for a proper multisampled
  instrument), and layers can also fire on note release.
- Per pad: volume, pan, tuning, envelope with hold, filter (including a 24 dB
  ladder filter with drive) with its own envelope,
  saturation and bit/sample-rate crush, two LFOs, mod wheel, glide, pitch
  envelope for 808s, stereo width, choke groups and note repeat with swing.
- Pads are either fixed to one note (drums) or spread across the keyboard
  (808s, chops, melodies), with an optional key and scale lock.
- Tempo sync by repitching like an MPC, or by real time-stretching. Formant
  shift, and Formant Correct so a vocal or bass doesn't chipmunk as you play
  it up the keyboard.
- Chop a loop, or just the part between Start and End, into any number of
  slices: evenly, on transients, or on a beat grid at the loop's tempo, onto
  pads 1 onwards, the selected pad onwards or only empty pads. Or tap chop:
  press Space at each hit while it plays. 16 Levels spreads one sound over 16
  pads in steps of pitch, volume, filter or decay. Snap to transients or zero
  crossings, fades, loop crossfades.
- Keep every slice of a chop on one pad, one slice per key, and play the
  whole loop from the keyboard.
- Reverse, silence, fade, cut out or crop the part of a sample between Start
  and End, saved as a new file so the original stays untouched.
- Set a loop's tempo from the detected BPM, from "this is 4 bars", or by
  tapping; cut a loop to exactly 1, 2 or 4 bars on the beat grid.
- Tune by ear: ] and [ move a pad's pitch a semitone while it plays, and
  Shift+U transposes a sample into the project's key.
- Set Start and End by ear: T and O, then the arrow keys. Each step plays a
  short snippet around the point.
- Browse a folder with N and P, or try the next sample in the beat with
  Shift+N before you commit to it.
- Describe (I) tells you a sample's length, level, number of hits, tempo and
  key, the things you'd otherwise read off a waveform. Tune (U) sets a pad's
  pitch so the sample plays in tune.
- Bounce a pad to a new sample, normalise, copy and paste pads, export slices
  as a MIDI file or every pad as WAV files, save kits with or without their
  samples.
- Undo and redo for settings and actions, including a chop across 32 pads.
- A Starter Drums kit with eight sounds ASampler makes itself, so there is
  something to play before you have samples of your own.
- A main stereo output plus one per pad. The included REAPER script sets up
  a routed track for every pad in one go.
- Ctrl+F finds any setting by name.
- In REAPER: Ctrl+R toggles record, Ctrl+G puts the selected items on pads,
  Ctrl+Shift+A turns a setting's automation envelope on or off,
  sample changes show up in REAPER's own undo, and scripts can load files
  onto pads (an example script is included).

Every setting of the selected pad is also in the plugin window, as knobs,
lists and checkboxes, one section at a time. So ASampler works the same in
any DAW, with a mouse or a screen reader, not only in hosts with a good
parameter list.

For sighted users the window also shows the selected pad's waveform with
draggable Start and End markers and a playhead, pads coloured by what they
hold that light up when played, an output meter, and graphs of the envelope,
filter and LFOs. A sample browser (Ctrl+B) plays each file as you move
through a folder; drag a file onto a pad, or drag a pad out of the window as
a rendered WAV. The window can be resized. None of this is needed with a
screen reader, and none of it gets in the way: the waveform and graphs stay
out of the Tab order, and every action is also in the pad menu (Shift+F10).

With 32 pads there are about 4,800 parameters, which nobody wants to arrow
through. The Focus group mirrors whichever pad is selected, so in practice
you work with about 160.

The manual, [docs/manual.html](docs/manual.html), covers all of it, with a
quick start, recipes, the full parameter list and troubleshooting. The
installer puts it in the Start menu. What changed between versions is in
[CHANGELOG.md](CHANGELOG.md).

## Download

Get the latest version from [Releases](../../releases).

- **Windows** (10 or later, 64-bit): run `ASampler-<version>-Windows-Setup.exe`.
  It installs the VST3 into `C:\Program Files\Common Files\VST3`. If you use
  REAPER, a checkbox (on by default) also adds the "Create pad tracks" script
  to the Actions list, and copies the "Load file onto pad" script into
  REAPER's Scripts folder (load it from the Actions list to use it). The installer isn't code-signed yet, so SmartScreen
  may warn you: choose More info, then Run anyway.
- **macOS** (11 or later, Apple Silicon and Intel): run
  `ASampler-<version>-macOS.pkg`, which installs the VST3 and Audio Unit
  into `/Library/Audio/Plug-Ins`. It isn't signed by Apple, so the first
  time, Control-click the package and choose Open. If your DAW still won't
  load the plugin, run
  `sudo xattr -dr com.apple.quarantine /Library/Audio/Plug-Ins/VST3/ASampler.vst3 /Library/Audio/Plug-Ins/Components/ASampler.component`.

The Mac version is built and tested automatically on GitHub, but nobody has
tried it on a real Mac yet. If you do, please open an issue and say how it
went, especially with VoiceOver.

## Building from source

You need CMake 3.22 or newer, a C++20 compiler (Visual Studio 2022 or newer on
Windows, Xcode on macOS), [JUCE 8.0.15](https://github.com/juce-framework/JUCE)
and [Catch2 3.5.4](https://github.com/catchorg/Catch2).

```sh
cmake -S . -B build -DASAMPLER_JUCE_DIR=<path to JUCE> -DASAMPLER_CATCH2_DIR=<path to Catch2>
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The plugin ends up in `build/ASampler_artefacts/Release/VST3/ASampler.vst3`.
On Windows, `build.bat` and `build_release.bat` do the same with the SDKs in
`C:\_tools`. The Windows installer is made with Inno Setup 6 from
`installer/ASampler.iss`.

Every push is built and tested on Windows and macOS, and the plugin is checked
with [pluginval](https://github.com/Tracktion/pluginval). Pushing a `v*` tag
publishes a release with both installers.

[CLAUDE.md](CLAUDE.md) has the developer notes: how the code is laid out, why
things are done the way they are, and the accessibility rules a change has to
follow.

## License

ASampler is free software under the
[GNU General Public License v3.0 or later](LICENSE). It is built with
[JUCE](https://juce.com), used under JUCE's AGPLv3 licence option, which
GPLv3 is compatible with.

## Author

Hermis Kasperavičius, 2026. Bug reports and ideas are welcome in
[Issues](../../issues).
