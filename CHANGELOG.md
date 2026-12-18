# Changelog

## Unreleased

- **All slices on one pad.** Set Chop Destination to "Keys of the source
  pad" and Chop or Tap chop keeps every slice on the pad: its Mode becomes
  the new **Slices**, its Note plays slice 1 and each key up the next one,
  so a whole chopped loop plays from the keyboard on one pad, with the pad's
  envelope, filter and other settings. Releasing a key releases only its
  slice. The slices are saved with projects and kits, copied with the pad,
  shown on the waveform, and one undo step.

## 1.4.0

- **Pitch changes a note that is already sounding.** Hold an 808 or let a loop
  play and tune it while you listen. In Repitch mode, Original BPM and the
  project tempo also reach sounding notes.
- **Pitch keys on the pad grid.** ] and [ raise and lower the selected pad's
  Pitch a semitone, with Shift an octave, with Ctrl 10 cents; backslash puts
  it back to 0. Each press says the new value and is one undo step.
- **Musical steps on the knobs.** The arrow keys move Pitch and Formant a
  semitone (Shift an octave, Ctrl 10 cents), Original BPM 1 BPM (Shift 10,
  Ctrl 0.1) and Filter Cutoff a semitone (Shift an octave), instead of 1% of
  the range.
- **More in the Tempo item of the pad menu:** Original BPM times 2 or divided
  by 2, for a tempo detected at double or half speed; **tap tempo** (press
  Space on each beat while the pad plays, Enter sets Original BPM); play at
  double time, half time or normal speed in one step.
- **Start and End on the beat grid.** The Tempo item can make Start to End
  exactly 1 beat, 2 beats, 1 bar, 2 bars or 4 bars at the pad's Original
  BPM, or snap End to the nearest Chop Grid step. While editing Start or End
  by ear, Page Up and Page Down move one grid step, and End says how far it
  is from Start in bars and beats.
- **Match a sample to the project key** (Shift+U, or the pad menu): finds the
  sample's key and sets Pitch to play it in the Global Key, at most 6
  semitones either way, using the relative major or minor when the modes
  differ. A second item also sets Formant the opposite way, to keep the
  sample's tone.

- **MIDI item for a pad in REAPER** (pad menu): inserts a MIDI item on
  ASampler's track, 1, 2, 4, 8 or 16 bars from the edit cursor or over the
  time selection, holding one note that plays the pad for the whole item.
  The "fitting the sample" choices also fit the pad's Start to End to that
  length at the project tempo (Original BPM, Tempo Sync on), so the loop and
  the item match exactly. Tested only against a stand-in for REAPER so far.

## 1.3.1

- **F6 in REAPER reliably focuses the plugin window.** After ASampler had
  spoken a message, F6 could give focus to a hidden window that ASampler uses
  to send spoken messages to the screen reader, so the screen reader read
  nothing. That window now passes focus on to the plugin's controls.

## 1.3.0

- **Chop only part of a sample.** Chop now cuts what lies between the pad's
  Start and End, so you can chop one bar out of a long sample. With Start and
  End at the ends, it cuts the whole sample as before. Chopping a just-chopped
  pad again re-cuts the same region, so changing your mind from 16 slices to 8
  works without Undo.
- **Choose where the slices go.** A new **Chop Destination** setting puts
  them on pads 1 onwards (as before), on the selected pad and the pads after
  it, or only on empty pads, so nothing you have loaded is replaced. The Chop
  button's label names the pads it will replace.
- **Any number of slices.** Chop Count now takes any number from 2 to 32.
  Projects and kits saved with the old 2/4/8/16/32 setting keep their count.
- **Chop by beat.** A new **Beat grid** Chop Mode cuts slices of a musical
  length (**Chop Grid**: 1/16 note up to 2 bars) at the pad's Original BPM.
- **Tap chop (H):** the pad plays and you press Space at each hit. Marks
  snap back onto the hit you meant. Up and Down review the marks, Left and
  Right move one, Backspace removes one, Enter chops.
- Chopped pads are named after the sample and their slice number, and Undo
  now brings back the samples and names a chop replaced, not only the
  settings.
- **Tempo from the sample:** the pad menu's Tempo item sets Original BPM from
  the detected tempo, or from "Start to End is 4 bars" (1 to 16), which also
  turns on Tempo Sync so the loop follows the project.
- **16 Levels:** copy a pad onto 16 pads, each a semitone higher, louder,
  brighter or with a longer decay. Each pad keeps its own note.
- **Edit between Start and End:** reverse, silence, fade in, fade out, cut out
  or crop that part of the sample. The result is saved as a new file, so the
  original is never changed, and Undo puts the original back.
- **Export all pads as WAV files** into a folder, one file per pad.
- **Ladder filter:** two new Filter Modes, Ladder low-pass and Ladder
  high-pass, at 24 dB per octave, and a new per-pad **Filter Drive** that
  works on every filter mode.
- As before, the Mac version is built automatically but hasn't been tried on
  a real Mac.

## 1.2.1

- **Every setting is now in the plugin window.** A new **Global** section,
  last in the pad settings' section list, holds the plugin-wide settings that
  were reachable only through the host's parameter list: Master Gain, Pitch
  Bend Range, Key and Scale, Edit Layer, Chop Count and Mode, Computer Key
  Velocity, Trim Silence On Load, Audition On Edit and MIDI Learn. Ctrl+F
  finds them too. This makes ASampler fully usable in hosts without a
  parameter list, such as Ableton Live, FL Studio or Logic.
- **MIDI learn from the window:** move to a setting, choose "MIDI learn" in
  the pad menu, and move a controller.
- The waveform's title line says which layer Load will fill when it isn't
  Layer 1.
- The plugin's maker name, Hermis Kasperavičius, is no longer garbled in
  REAPER's FX browser and other hosts.

## 1.2.0

- **No more clicks when a sound is cut.** A choked pad (the open hi-hat cut by
  the closed one) and a mono pad's previous note now fade out over 3
  milliseconds instead of stopping dead, so 808s retrigger cleanly.
- **Find a setting** (Ctrl+F): type part of a setting's name, in any section,
  and Enter goes straight to it. Up and Down choose between matches.
- **REAPER automation from the window:** Ctrl+Shift+A on a setting turns its
  automation envelope on, shown and armed for writing, or off again keeping
  its points. "Turn off all ASampler automation in REAPER" in the pad menu
  turns off every active one. Needs REAPER 7 or later.
- **Grab several REAPER items at once:** Ctrl+G with several items selected
  puts each on its own pad, in timeline order, from the selected pad on. Each
  is rendered on its own, so touching slices are not merged, and the result
  says which loaded pads were replaced.

## 1.1.0

- **Pad settings in the plugin window.** Every setting of the selected pad is
  now in ASampler's own window too, one section at a time, as knobs, lists and
  checkboxes. Until now a pad's filter or envelope could only be reached
  through the host's parameter list, which REAPER has and most other DAWs
  (Studio One, Live, Logic) don't. It works with a mouse and with a screen
  reader: arrows change a knob by 1% (Shift 10%), Home and End go to the ends,
  Enter types a value, and double-click resets it.
- **Sample browser.** Ctrl+B swaps the pad settings for a list of the samples
  in a folder. Moving onto a file plays it; Enter loads it onto the selected
  pad or opens a folder, Backspace goes up, and a letter jumps to the next
  name starting with it. Files can be dragged onto a pad, or out into the DAW.
- **Pad menu.** Shift+F10, the Applications key, a right-click on a pad or the
  More actions button open a menu with every action for the selected pad. The
  less common actions moved there from the button rows, so Tab gets through
  the window faster; their shortcuts are unchanged.
- **For sighted users:** a waveform of the selected pad with draggable Start,
  End and loop markers, a playhead, zoom, and other pads' slices of the same
  file marked; pads coloured by what they hold (loaded, built-in tone,
  missing), lighting up when they play; an output meter; graphs for the
  envelope, filter and LFOs; tooltips on the buttons. The window can be
  resized or set from 75% to 200%, and remembers its size. None of these take
  a Tab stop or add anything for a screen reader to read.
- **Save a pad as audio.** Drag a pad out of the window, or use "Save Pad as
  audio file" in the pad menu, to get a WAV of it rendered with all its
  settings, as a bounce would be.
- **Starter Drums** factory kit (program 5): eight drum sounds made by
  ASampler itself (kick, hats, snare, clap, rim, tom, 808) on pads 1 to 8, so
  there is something to play before you have samples. The other factory kits
  are unchanged and keep their program numbers.
- **Tune** (U, or the pad menu): detects the sample's pitch and sets the pad's
  Pitch so it plays in tune, on the nearest note, or on its root key in
  Keyboard mode.
- **Hold** and **Filter Env Hold**: keep the amp or filter envelope at full
  level for a while after the attack, before it decays. At 0, the default,
  nothing changes.
- **Exit Loop On Release**: letting go of a looping note leaves the loop and
  plays the sample's own tail.
- **REAPER undo:** a sample or pad name change (load, browse, chop,
  rename) also adds a step to REAPER's undo history, so REAPER's Undo can take
  it back.
- **REAPER scripts can load samples:** the new "ASampler - Load file onto pad"
  script loads a file onto a pad without opening the window, and the manual
  documents the simple protocol for writing your own.
- **Fixed:** Undo after Reset or Clear all pads now brings the samples back
  too. Before, it only restored the settings, though the buttons said it
  would restore the pads.

## 1.0.0

First public release, for Windows and macOS. The Mac version comes from the
automatic build and hasn't been tried on a real Mac yet.

### Working with a screen reader

- Everything is a host parameter, so REAPER's FX parameter list reaches the
  whole instrument. Names carry the pad number ("P9 Filter Cutoff"), and each
  pad is split into twelve sections.
- The Focus group follows the selected pad, so about 160 parameters cover all
  32 pads instead of 4,800.
- Messages go through your screen reader (NVDA, JAWS and Narrator on Windows,
  VoiceOver on macOS) instead of a separate voice. Repeats are skipped and
  errors interrupt.
- Slice points read and can be typed as time: "1.250 s", "480 ms", "50%".
- The editor is a 4x4 pad grid driven by the keyboard. Arrows move, Space
  plays, Page Up and Page Down switch banks. Every button says which pad it
  acts on. F1 speaks the shortcuts.
- T and O set Start and End by ear with the arrow keys, playing a snippet at
  each step. Enter keeps the change, Escape puts it back.
- N and P load the next or previous file in the folder. Shift+N and Shift+P
  try it on the pad first, in the beat if it's playing, and Enter keeps it.
- I describes a sample: length, level, how many hits, tempo, and key or pitch.
- Shift with a pad key says what's on the pad without playing it. F2 names a
  pad. K learns the pad's note from your MIDI keyboard.

### Sampler

- 32 pads in two banks, 8 layers per pad, 256 voices.
- Layers by velocity (ranges can overlap and stack), round robin, random or
  key zones. Layers can play on release, and each has its own tuning and gain.
- Fixed pads for drums, Keyboard pads for 808s and melodies, with a global
  key and scale lock. One note never plays two pads by accident.
- Per pad: envelope, filter with its own envelope, saturation, bit and
  sample-rate reduction, two LFOs (free or tempo-synced), mod wheel routing,
  pitch envelope, glide, velocity to cutoff/pitch/start, stereo width, Mono
  Below, choke groups, mute and solo, note repeat with swing and humanize.
- Tempo sync by repitching or by time-stretching, plus Speed, Keep Length,
  formant shift and Formant Correct. Stretching runs in the background and
  keeps the stereo image intact.
- Pitching up is band-limited, so high notes don't alias.
- Auto-chop across 2 to 32 pads, evenly or on transients. Snap to transients
  or zero crossings, fades and loop crossfades.

### Workflow

- Load several files at once, one per pad or as layers. Drop files on a pad,
  or copy them in Explorer and paste with Ctrl+V. Trim Silence can run on
  every load.
- Kits (`.asamplerkit`) can save sample locations, carry copies of the
  samples, or be settings-only templates. Four factory kits (Trap, Boom Bap,
  Lo-Fi, 808 Set) are also the plugin's programs.
- Bounce a pad to a new sample, normalise, copy and paste pads, apply a
  setting to many pads, export slices as MIDI, MIDI learn.
- Full undo and redo. A chop across 32 pads is one step.
- Missing samples are kept in the project and can be relinked by name.
- Computer keys play the pads and send the notes to the MIDI output, so you
  can record them.
- Main stereo output plus 32 pad outputs. The "Create pad tracks" REAPER
  script makes a routed track per pad. The Windows installer adds it to
  REAPER's Actions list, and uninstalling removes it again.
- In REAPER, Ctrl+R toggles record and Ctrl+G grabs the selected item onto
  the pad.
- Reads WAV, AIFF, FLAC, Ogg Vorbis and MP3.

### Reliability

- Passes pluginval at its strictest level.
- Damaged or foreign project data is rejected instead of reaching the audio.
