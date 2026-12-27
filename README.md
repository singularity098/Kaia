<h1>
  <picture>
    <source media="(prefers-color-scheme: light)" srcset="Resources/Logo/kaia-logo-light.svg">
    <img src="Resources/Logo/kaia-logo-dark.svg" alt="Kaia" height="72">
  </picture>
</h1>

**Kaia is a fast, lightweight drum sampler that plays Akai MPC programs and expansions directly.** It is built for Linux first (VST3, LV2, CLAP and a standalone app), with Windows and macOS builds produced by CI, and as an **Android app** with the same engine and a native touch interface.

![Kaia](docs/editor.png)

* Opens **.xpm** programs (MPC software 1.x/2.x XML and MPC 3.x compressed JSON),
  **.xpn** expansions (read straight from the archive, nothing to unpack), and **.pgm** programs
  from the MPC500/1000/2500, MPC2000/2000XL and MPC3000 (including `.SND` sounds).
* Also plays a folder of WAV/AIFF/FLAC/MP3/OGG files: one sample per pad.
* 128 pads in 8 banks (A–H) with the MPC pad layout and note map, up to 8 layers per pad.
* Velocity layers, round robin and random layers, choke groups, mono pads,
  one-shot / note-on / note-off triggering, envelopes, filters, tuning, reverse.
* 17 stereo outputs (Main + Aux 1–16) for multi-track drum mixing.
* **Electronic drum kits**: pick your module (Roland TD-10 and other V-Drums, Alesis, Yamaha DTX,
  General MIDI) and its drums play a fixed pad layout; edit the note map and save it as your own;
  **MIDI Learn** on any pad. The footer shows every incoming MIDI note and its velocity.
* **Loop editor**: build drum patterns by lighting up steps on a grid, one row per pad, or start
  from a template beat; save your own beats and recall them from *My beats*. Quarters to 32nds, straight or triplets, swing, per-step velocity, any
  time signature, 1–8 bars, eight patterns per instance; the tempo follows your DAW (in time with
  its bars) or is set by hand. Send the pattern out as MIDI, or drag it into your DAW as a MIDI clip.
* **Library browser**: point Kaia at the folder with all your expansions and samples, then load
  programs or mix and match single pads and samples from different expansions. Save the result
  as a **preset**; your library files are never modified.
* **Files browser**: explore any folder on disk as it is, hear samples with a click and drag them
  onto pads, without adding anything to the library.
* Real-time safe engine: no locks or memory allocation on the audio thread, every sample in RAM,
  high-quality windowed-sinc resampling. About 4–5% of one 2.1 GHz core for 50 simultaneous voices.

## Downloads

No GitHub account needed:

- [Latest release](https://github.com/singularity098/kaia/releases/latest)
- [Development build](https://github.com/singularity098/kaia/releases/tag/dev): the newest code, less tested

Once a day, while its window is open, the plugin or standalone app looks whether there's a newer
build and shows a notice that opens its release page; turn that off or pick development builds in
Settings. It never downloads or installs anything (on Linux it asks with `curl`). The Android app has
no network access, so it doesn't check: look at the pages above.

## Get it

### Prebuilt Linux binaries

Every push builds `Kaia-<version>-linux-x86_64`: open the latest successful *Build* run on the
[Actions](https://github.com/singularity098/kaia/actions) tab and download it under *Artifacts*
(GitHub wraps it in a zip; inside is `Kaia-<version>-linux-x86_64.tar.gz`). Tagged versions will also
appear on the [Releases](https://github.com/singularity098/kaia/releases) page once published. Then:

```sh
tar xzf Kaia-*-linux-x86_64.tar.gz
cd Kaia-*-linux-x86_64/
./install.sh                    # for your user: ~/.vst3, ~/.lv2, ~/.clap, ~/.local/bin
# sudo ./install.sh --system    # or system-wide
# ./install.sh --uninstall
```

Rescan plugins in your DAW. Requirements: x86-64 Linux with **glibc 2.35 or newer**
(Ubuntu 22.04+, Debian 12+, Mint 21+, Fedora 36+, Arch, openSUSE Tumbleweed, …) and the usual
desktop libraries (FreeType, fontconfig, X11; ALSA/JACK/PipeWire for the standalone app).
Open `Kaia Demo Kit.xpn` (included in the archive) to check that everything works.

### Android

Every push also builds `Kaia-<version>-android-universal.apk` (Android 10 or newer; phones and tablets, arm64,
32-bit ARM and x86_64): download it from the same *Build* run's *Artifacts*, unzip it and install the
APK (allow your browser or file manager to install apps). On first start Kaia asks for access to all
files, so it can read your expansions and samples where they are; it never writes there (except
when you delete or rename programs in an expansion, see *Library*).

<p><img src="docs/android-tablet.png" alt="Kaia on a tablet" width="640"> <img src="docs/android-phone.png" alt="Kaia on a phone" width="300"></p>

The Android app runs the desktop's engine, loaders and processor unchanged (built from the same
sources), with a native Jetpack Compose interface:

* Tablets and landscape: the desktop's layout, pads on the left and the pad editor, Loop, Files,
  Library, Programs or Settings on the right. Phones: one screen at a time with Pads, Pad (editor),
  Loop, Library and Files at the bottom; tap the kit name for Programs, the gear for Settings.
* Pads play on touch-down at a velocity from where you hit them (top = hardest; or always 127),
  several fingers at once. Slide a finger across the pads to play each pad it passes over (at the
  velocity it landed with). The ⋮ button after the bank buttons opens the selected pad's menu
  (samples, rename, MIDI Learn, mute, solo, copy and paste, clone another pad, clear): pads have no long press, so
  holding a pad that sustains a note never pops up a menu. *Clone another pad* copies a pad's samples and settings onto this
  one, which keeps its own note.
* **MIDI**: every MIDI device Android sees is connected automatically (USB, e.g. an e-drum module
  through an OTG adapter; Bluetooth MIDI once Android has connected it); switch devices off in Settings. The
  Loop tab can send its notes to a MIDI device too.
* Audio goes out through AAudio in low-latency, exclusive mode where the device supports it; the
  buffer is 2 bursts by default (Settings: 1 to 4, with the measured output latency, dropouts and
  whether Android granted the exclusive/MMAP path or mixes Kaia through the shared system mixer).
  Kaia asks Android to speed up the CPU for its audio thread where the phone supports it (ADPF).
  Phones that keep apps on the shared mixer: try *Ask for the direct (MMAP) path* in Settings
  (experimental; it shows the phone's own MMAP policy, and helps only if the hardware has the path).
* Settings → *Measure tap-to-sound latency*: tap the test pad and Kaia beeps through the same path
  as a pad hit. With the microphone (asked for only here) it hears the tap and the beep and reports
  the whole delay, as Google's OboeTester does; from Android's audio timestamps it also reports the
  part after the touch reached Android, so the difference is the touchscreen's own delay. On phones
  the touchscreen is often the larger part, and Bluetooth headphones add 100–250 ms.
* The Loop tab keeps play, BPM and the patterns on top; *Setup* opens the rest (swing, time, grid,
  bars, output, templates, my beats, clear). On phones it starts closed so the grid gets the room. Scroll the
  grid with the arrows above the pad names (a bar at a time) or tap/drag the bar strip next to them,
  which shows every bar of the pattern, its hits and the part on screen.
* The Loop tab's *Drag MIDI* becomes *Share MIDI*: send a pattern as a MIDI file to another app.
* **Keys mode**: the *Keys* button next to the banks turns the pads into an instrument, as on the
  desktop: the bar above the pads picks the sound, key, scale and octave (on phones in two rows). Tap the
  sound for its menu: the selected pad, another pad of the kit or a sample, plus
  volume, *Let notes ring out* and a MIDI channel for a keyboard. *Play in Keys mode* is also in the
  Library's sample, program-pad and program menus and in the Files tab (samples, keygroup programs).
  Several fingers play chords; the drums (and the loop) keep playing underneath.
* **Library folders**: the Library's menu (⋮) has *Add library folder…* and *Library folders* (remove
  one); packs from every folder are listed together. In the Files tab a folder's menu has *Add to
  library folders*.
* Not on Android: the 16 aux outputs (everything plays through the device's output), DAW sync
  and the pad on/off switches (for filtering an e-drum kit's MIDI; the pads take
  their space).
* Everything else (formats, drum module maps, presets, favourites, themes, the library and Files
  tab) works as on the desktop. The kit, loop and settings are kept between sessions.

To build the APK yourself, see [android/README.md](android/README.md).

### Build from source

```sh
git clone https://github.com/singularity098/kaia.git
cd kaia
./build.sh --deps --install     # installs build packages (apt/dnf/pacman/zypper), builds, installs for your user
```

or by hand:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# plugins end up in build/Kaia_artefacts/Release/{VST3,LV2,CLAP,Standalone}
```

JUCE 9 and the CLAP extensions are downloaded automatically during the first configure; JUCE's MP3
decoder, its Linux mouse cursor and its Linux plugin window's size hints then get small fixes
(`cmake/PatchJuce.cmake`).

| CMake option | Default | |
|---|---|---|
| `KAIA_BUILD_PLUGIN` | ON | the plugins and the standalone app (OFF: tests only, builds in about a minute) |
| `KAIA_BUILD_CLAP` | ON | CLAP plugin |
| `KAIA_BUILD_TESTS` | ON | `KaiaTests`: parser and engine tests |
| `KAIA_PORTABLE_LINUX` | OFF | static libstdc++ and a glibc 2.35 baseline, for redistributable binaries |
| `KAIA_BUILD_HOST_TEST` | OFF | developer tools: host test harness and UI snapshot renderer |
| `KAIA_BUILD_FUZZERS` | OFF | libFuzzer targets for the file readers (clang only, see `Tests/Fuzz/README.md`) |
| `KAIA_JUCE_DIR` | | use a local JUCE checkout instead of downloading (checked, not patched) |
| `KAIA_CLAP_EXT_DIR` | | use a local clap-juce-extensions checkout instead of downloading |

## Using Kaia

* The header's tabs are **Open**, **Loop**, **Files**, **Library** and **Programs**, with `<` `>`
  next to Programs. Click Loop, Files, Library or Programs again (or *Done*) to go back to the pad
  editor.
* **Open** a program (.xpm/.pgm), an expansion (.xpn), a folder, or audio files — or drag any of
  them onto the window. Recent files are under *Open → Recent* (on Android, *Recent…* in Programs,
  for what you opened from the Files tab; the list is shared with the desktop's).
* **Play from the computer keyboard**: the block of keys at the left plays the shown bank, laid out
  as the pads are (as in Chippy): `Z X C V` = pads 1–4, `A S D F` = 5–8, `Q W E R` = 9–12,
  `1 2 3 4` = 13–16. Several at once work, held keys hold the pad, and in Keys mode they play the
  notes on the pads. In a DAW, click Kaia's window first so it has the keyboard (while you type in a
  text field, the keys type). On Android the same keys work on a connected keyboard.
* **Programs** lists every program in the open expansion or folder; click one or use the arrow
  keys to switch kits. `<` and `>` step through them.
* **Pads**: click to play (higher on the pad = harder hit). Right-click to load samples, add
  layers, copy/paste the pad (into another kit too: its samples come along) or clear it, or *Clone pad from* to copy another pad's samples and
  settings onto it (it keeps its own note). *Open → New empty kit* starts from blank pads.
  Drop audio files on a pad to replace its sample; several files become round-robin layers.
* **Switching pads off**: the power button above pad 16 enters on/off mode. Tap pads to switch
  them off or on (in every bank: switching off A05 also switches off B05, C05, ...); the power
  buttons that appear right of the pads switch a whole row. Press the power button above the pads
  again to play them again. Pads that are off grey out and ignore MIDI. (Not in keygroup programs.) They stay off when you load other kits and are saved with the DAW project (not
  with presets), so Kaia can play just the kick, snare and hi-hat of every kit on top of another
  drum instrument.
* **Keys mode** ([screenshot](docs/keys.png)): the *Keys* button above the pads turns them into an
  instrument you play in a key and scale, on top of the drums, like an MPC's pad perform notes.
  Pad 1 (bottom left) plays the key's root, and the pads climb the scale row by row, so a seven-note
  scale spans just over two octaves (the roots are lit). The bar above the pads picks the sound,
  the key (C–B), the scale (chromatic, major, minor, harmonic and melodic minor, the church modes,
  major/minor pentatonic, blues), the octave of pad 1 and the instrument's volume. The sound is a pad
  of the kit (*selected pad* or *a pad of this kit*), a sample, or a keygroup program: right-click a
  pad in Keys mode or click the sound's name; drag a sample or pad from the Library or Files (or an
  audio file) onto the pads; or pick *Play in Keys mode* from a sample's, pad's or program's menu in
  the Library. A pad or sample plays at its own pitch on C3 (or the root note stored in the sample)
  and is pitched from there. Notes stop when you let go (with a short release) unless *Let notes
  ring out* is on; held notes play the sample's loop. The sound menu also sets a **MIDI input**
  channel (a keyboard on that channel plays the instrument chromatically while other channels keep
  playing the drums) and an **output** (Main or Aux 1–16, so the instrument gets its own mixer
  channel). The drums, their chokes and the loop carry on as usual: start a beat in the Loop tab and
  play over it. The instrument is a copy, kept when you load other kits and saved with the DAW
  project (not with presets). Press *Keys* again to get the drum pads back.
* **Pad editor**: level, pan, tune, velocity → level and velocity → cutoff, envelope, filter,
  trigger mode, layer mode, choke group, output, mono/poly, mute (**M**) and solo (**S**), plus
  per-layer velocity range, level, tuning, pan and reverse. Double-click a layer to replace its
  sample; the *Play* button under the waveform plays the pad.
* **Outputs** (footer) routes pads to Aux 1–16 for separate mixer channels: all pads to Main,
  pads 1–16 of each bank to Aux 1–16, or each loaded pad to its own aux output (or set a single
  pad's output in the pad editor). In VST3 hosts, enable the
  plugin's extra outputs (Reaper: pin connector; Bitwig: add chains per output). LV2 and CLAP
  always expose all 17 outputs. If an aux output is switched off in the host, its pads play through
  Main, so nothing goes silent.
* **Loop** (header, [screenshot](docs/loop.png)): a step grid for the 16 pads of the bank shown on the pad grid (pad 1 at the
  bottom; pick another bank with the bank buttons). Click a step to light it (a hit), click it again
  to clear it, drag across steps to paint or erase several; right-click (or shift-click) a step for
  an accent. Click a row's name to hear and select the pad; right-click it to clear the row.
  The beats are set apart by a small gap with a faint line in it, the bars by a stronger line.
  **Velocity**: the lane under the grid shows the velocities of the selected pad's hits; click or
  drag in it to set them (dragging across steps draws a ramp).
  *Time* sets the time signature, *Grid* the step length (1/4, 1/8, 1/16, 1/32 and their triplets),
  *Bars* the pattern's length. Changing the grid never loses hits: a hit that isn't on the new grid
  lights its step with a dot in the middle and still plays at its own time. **Swing** (50% =
  straight, 66% = triplet feel, up to 75%) moves every second 8th or 16th note later; the grid
  stays straight, the timing (and MIDI out, and dragged clips) swings.
  **Patterns**: the buttons 1–8 hold eight patterns, each with its own hits and length (time
  signature, grid, swing and tempo are shared). Click one to edit it; while the loop plays, the
  pattern you pick starts when the playing one ends (its button blinks until then; a bar under a
  button marks the one playing). Right-click a pattern to copy it to another or clear it.
  **Templates** fills the current pattern with a basic beat (rock, pop, half-time, shuffle, four on
  the floor, disco, drum and bass, reggaeton, boom bap, hip-hop, trap, funk, breakbeat, 3/4, 6/8,
  7/8): kick, snare and closed hi-hat, on the pads whose names say so (Kick, BD, Snare, SD, HH,
  Closed Hat...), else the pads that play GM notes 36/38/42, else A01/A02/A03 of the shown bank.
  **My beats** keeps your own beats: *Save pattern as a beat…* stores the current pattern with its
  time signature, grid, swing and length as a standard MIDI file, `<name>.mid`, in the config folder's
  `beats/`, and the menu lists them to recall one into the current pattern (it asks before replacing
  hits; the tempo isn't changed). The file is the same one *Drag MIDI* makes (swing applied, the
  notes that play the pads, channel 10), so any DAW or MIDI tool can open it; Kaia also stores its own
  copy of the pattern inside it, so a beat comes back exactly, on the same pad positions in any kit.
  Other `.mid` files in the folder (or a beat whose notes you edited elsewhere) are imported from
  their notes: each note goes to the pad it plays in the current kit, without swing settings, on the
  finest grid the notes need. Beats saved as `.kaiabeat` by the first version still load. Subfolders of `beats/` appear as groups;
  the menu also deletes beats and opens the folder. The folder is read every time the menu opens,
  so beats that arrive by file sync show up at once. On Android, *Settings → Loop beats* picks the
  folder: point it at a folder you sync with the desktop's `beats/` (e.g. with Syncthing) to share them.
  **Play** starts and stops the loop.
  With **Sync to DAW** on, the loop plays while the DAW's transport runs, at its tempo and lined up
  with its bars (Play arms it; in the standalone app, which has no transport, it simply runs at the
  BPM set here). With Sync off it runs at its own **BPM** from the moment you press Play. The loop
  plays the pads directly (pads switched off stay silent, chokes work as usual), keeps playing
  when you load other kits, and is saved with the DAW project. *Stop* in the footer stops it too.
  **MIDI**: click *Drag MIDI* to choose what the loop plays: the pads, the pads and MIDI out, or
  MIDI out only (the button is lit while it sends MIDI). MIDI out is on channel 10, with the notes
  that play the pads in Kaia (your drum module's notes when one is picked), each one grid step long;
  route Kaia's MIDI output to another instrument in your DAW (Reaper: the track's MIDI hardware
  output/sends; Bitwig: Note Receiver). **Drag** *Drag MIDI* onto a DAW track to drop the current
  pattern there as a MIDI clip (one pattern long, swing included, at the loop's tempo), or use
  *Save pattern as MIDI file…* in its menu. Dragged files are written to `midi/` in the config folder
  (the last 16 are kept).
* **Library** (header): add your library folders once (*Folders…* or *Settings*: as many as you
  like, e.g. an expansions drive and a samples folder; the same menu removes one), and Kaia scans
  them in the background: every `.xpn`, every folder with programs, and every folder of samples,
  from all folders together, listed at the top level. Click an expansion to open it: its *Programs* and *Samples* open with it (click
  them, or a heading, to close them; the triangle next to a program shows its pads). **Click a program** (or preset) to load it. With *Click to hear* on,
  clicking a sample or pad plays it, again on every click. Double-click a sample or pad to put it
  on the selected pad (named at the bottom of the list), or **drag** it onto any pad
  (hold Shift while dropping a sample to add it as a layer). This is how you mix and match
  sounds from different expansions. The search box searches programs and samples of the whole
  library (the **×** at its right clears it, as does Escape). The scan is cached in the config folder, so it's instant next time.
  The list starts fully collapsed; **Expand all** / **Collapse all** next to the search box opens
  or closes every pack. Click the **☆** at the right of a program or sample to make it a
  favourite, and the **☆** next to the search box to list only your favourites (the search then
  searches them). Programs that come with a preview render (MPC expansions keep them in
  `[Previews]`) get a **▶** button that plays it; while it plays the button becomes **■** in the same
  place, so a second click stops it.
  **Tiles** switches to a cover-art view of your packs (2, 3 or 4 columns; the search box filters
  packs by name). Tap a pack to load it; switch back with **List** and that pack is open there.
  **Deleting programs from an expansion** (`.xpn`): right-click a program → *Delete from the
  expansion…*, or an expansion → *Delete programs…* (Android: the program's or the expansion's **⋮**
  menu). A list of the expansion's programs opens with ticks to choose several (on the desktop you
  can also Ctrl/Shift-click programs in the Library and press Delete). Kaia then warns you that this
  permanently changes the `.xpn` and, when some samples are used only by the programs you're
  deleting, offers to delete those too (off by default; it isn't offered if another program of the
  expansion can't be read). Preview renders of the deleted programs go with them. The expansion is
  rewritten next to itself and only replaced once the new file is complete and checked, so a full
  disk or a crash leaves the original as it was; it needs that much free space next to it. There is
  no undo: keep a copy of the `.xpn` if you may want the programs back. Copy-protected expansions
  and program folders can't be changed.
  **Renaming a program in an expansion** (`.xpn`): right-click it → *Rename in the expansion…*, or
  select it and press F2 (Android: the program's **⋮** menu). The program gets the new name in the
  archive and inside its own file, so an MPC shows it too; its preview render, its star and its own
  sample folder (`<name>_[ProgramData]`, MPC 3) follow. The sounds and settings aren't touched. The
  expansion is rewritten the same safe way as when deleting.
* **Files** (header): a plain file explorer that starts in a folder of your choice (*Folder…* or
  *Settings → Library → Files tab*; until you choose one it starts in the first library folder). It shows
  folders, samples, programs and expansions as they are on disk; nothing is scanned or added to the
  library. Click a folder to open it, **click a sample** to hear it, click a program or expansion to
  load it; double-click a sample or **drag** it onto a pad to use it, as in the Library. The filter
  box shows only the files whose name or folder path contains every word you type (the **×** clears
  it); the folder is read again each time you show the tab.
* **Presets**: *Open → Save preset…* stores the current kit (all pads, layers and settings) in
  Kaia's config folder. Presets appear under *Open → Presets* and at the top of the Library.
  A preset refers to the samples where they are in your library; Kaia never copies, moves or
  changes library files.
* **Drum modules** (*Settings → Drum module*): choose your e-drum module and its default notes
  are mapped to this layout, whatever the program's own note map:

  | | | | |
  |---|---|---|---|
  | A13 Ride | A14 Ride bell | A15 Crash 2 edge | A16 Crash 2 |
  | A09 Tom 4 (floor) | A10 Tom 3 | A11 Tom 2 | A12 Tom 1 (high) |
  | A05 Snare rim | A06 Cross-stick | A07 Crash 1 | A08 Hi-hat open |
  | A01 Kick | A02 Snare | A03 Hi-hat closed | A04 Hi-hat pedal |

  Tom rims and the ride edge play the same pad as the head/bow. Roland and Alesis hi-hat edges
  (22 closed, 26 open) play the closed/open hi-hat pads, and the open hi-hat notes (46, 26) play
  both A08 and A04, so an open hi-hat can be layered from two pads. Closed and pedal hi-hat cut
  off the open hi-hat (switchable); pads hit by the same note never cut each other. Notes the
  module doesn't send are ignored. Every factory map gives every pad at least one note (37 is
  the cross-stick on all of them); to silence a hit, save a custom map without it. Roland
  TD-10: 36 kick, 38 snare, 40 rim, 37 cross-stick, toms 41/39 → A09 up to 48/50 → A12, 42/22
  closed hi-hat, 46/26 open hi-hat, 44 pedal, 57 → A07 crash 1, 49/51/59 → A13 ride,
  53 → A14 bell, 55 → A16 crash 2, 52 and 10 → A15.
  Supported (oldest first): Alesis DM10/Surge/Command/Nitro/Turbo/Debut/Strike/Crimson II/Strata,
  Roland TD-10/8/6/20/3/12/4/9/30/15/11/1/25/50(X)/17/27/07/02 and VAD (V71/V51/V31), Yamaha
  DTX700/900, DTX400/402, DTX502, DTX-PRO(X) and DTX6/8/10, and the General MIDI drum map
  (EFNOTE, Simmons, ATV, Millenium and most others). These are the factory default notes. Keygroup (melodic) programs always keep their own key ranges.
* **Your own drum maps**: the settings page shows which notes play each pad and the last note
  received. Click a pad there to *Learn* a note (hit the drum), type its notes, or remove them;
  a note can play several pads. *Save as custom map…* stores the result under your own name in
  the config folder (`drum-maps/`); it then appears under *My drum maps* in the module list.
  *Restore factory notes* undoes edits to a built-in module. Projects store the map they use,
  so they play the same on another computer.
* **MIDI Learn**: right-click a pad → *MIDI Learn*, then hit the drum (or key). That note now
  plays the pad, on top of the module map or the program's notes. *Forget learned notes* is in
  the same menu and in Settings.
* **Window size**: drag the corner, or let the host size the window freely or go full screen (in
  hosts that fit the editor to their window, Carla and Carlita among them, it follows the host). A
  window larger than the default (1120 × 720) zooms the whole interface up to fill it; a window
  smaller than 900 × 600 shrinks it instead of cutting it off. With *Settings → Appearance → Enlarge
  everything in big windows* off, text keeps its size and the extra room goes to the lists and the
  pad editor. Each instance remembers its window size, also in the project.
* **Theme**: *Settings → Appearance*. *Default* is Kaia's original look, with blue highlights. The other eleven are darker themes that
  paint highlights (pad names, outlines, knob ticks, the waveform) with a three-colour gradient:
  *Iris* (pink, violet, indigo: the look of Xythos and Modometer), *Ember*, *Abyss*, *Phosphor*
  (green-screen, in IBM Plex Mono with faint scanlines), *Synthwave*, *Gold Leaf*, *Aurora*,
  *Blood Moon*, *Glacier*, *Graphite* (no colour at all) and *Oxide*.
* **Tint pads**: *Settings → Appearance → Tint the pads with the theme's colour* colours the pads slightly with the
  theme's main colour (blue in *Default*). Off by default.
* **Sample loops**: off by default (*Settings → Playback*), so every hit plays its sample once.
  Some samples carry loop points; with *Play sample loops* on, pads in note-on mode repeat them
  for as long as the note is held.
* **Touch screens**: drag lists (library, programs, settings) with a finger to scroll; flick the
  library and it keeps gliding (*Settings → Library → Touch scrolling fling*: 0 stops when you
  let go, 10 glides furthest; a tap stops it). Drag a sample or pad sideways onto the pads to use
  it. Library items play when you lift your finger, so scrolling stays silent. The *Play* button under the waveform plays the selected pad.
* **Header**: the open expansion's artwork (click it for its program list), the kit's name and
  format, and the master volume; click the Kaia logo to open this GitHub page. **Footer**: *Stop*
  (silences everything and stops the loop), the last MIDI note received with its velocity (it
  flashes on every hit), the status line, the voice count, *Relink…* (when samples are missing),
  *Settings* and *Outputs*.
* **Saving**: the DAW project stores the kit and every pad edit. Samples are referenced from their
  original location, not copied into the project; if you move your library, use **Relink…** and
  point it at the new folder.

### Envelope modes

* **Tail fade** (MPC "decay from end"): the sample plays fully; *Decay* fades out its tail. This is
  the MPC default for drums.
* **Decay** (MPC "decay from start"): the sound fades out over *Decay* right after the attack —
  use it to shorten hits.
* **AHDSR**: classic envelope with sustain; *Release* starts when the note ends (note-on mode).

## Where Kaia keeps its files

Settings, presets and the library index live in one folder:

* Linux: `~/.config/kaia/` (or `$XDG_CONFIG_HOME/kaia/`)
* macOS: `~/Library/Application Support/Kaia/`
* Windows: `%APPDATA%\Kaia\`
* Android: the app's private folder (`files/kaia/`, removed when the app is uninstalled); the
  current session is kept there as `session.kaiastate`

`settings.xml` (recent files, library and Files tab folders, drum module and edited notes, learned
notes, hi-hat choke, theme and pad tint, window zoom, sample loops, library view and fling),
`presets/*.kaiapreset`, `drum-maps/*.kaiamap` (your own drum maps), `favourites.txt` (starred
library programs and samples), `midi/` (Loop patterns dragged out as MIDI files), `beats/*.mid`
(the Loop tab's *My beats*) and `library-index.xml`. Kaia 1.0 kept its settings in `~/Kaia/`;
they are moved automatically. Kaia never writes anywhere else, and in particular never into your
sample library or expansion files, with two exceptions you ask for yourself: deleting or renaming
programs in an expansion (*Library*), and a beats folder you choose on Android (*Settings →
Loop beats*): beats are saved and deleted there.

## Latency

Kaia adds **no latency**: it reports zero latency to the host and a hit starts sounding at the
exact sample position of the MIDI note within the current audio block. Drum-module mapping and
MIDI Learn are a table lookup on the note; nothing is buffered. What you hear is your audio
interface's buffer: for playing e-drums live use a small buffer (64–128 samples at 48 kHz, i.e.
1.3–2.7 ms), which Kaia's low CPU use makes practical.

## Format support

| Format | What is read |
|---|---|
| **XPM (MPC 2.x XML)** | drum and keygroup programs, pad note map, up to 8 layers, velocity ranges, layer play mode (velocity / cycle / random), mute groups and mute targets, simultaneous-play targets, trigger mode, mono/polyphony, level/pan/tune (pad and layer), velocity sensitivity, amp envelope (AD / AHDSR, decay from start/end), filter type/cutoff/resonance/velocity, sample start/end/slices, reverse, loops (note-on mode), keygroup root notes and key tracking |
| **XPM (MPC 3.x JSON)** | the same, from the compressed format MPC 3 firmware writes; samples in `<program>_[ProgramData]` are found automatically |
| **XPN** | zip expansions including Zip64 (> 4 GB); programs and samples are read directly from the archive; title, manufacturer and cover art are shown |
| **PGM MPC500/1000/2500** | 64 pads × 4 samples, velocity ranges, tuning, play mode, voice overlap, mute groups, attack/decay/decay mode, filter, velocity → level/cutoff, mixer level/pan, pad note map |
| **PGM MPC2000/2000XL** | per-note sound, tuning, attack/decay/decay mode, cutoff/resonance, velocity → level, velocity-switch and simultaneous modes, voice overlap, mute assigns, mixer level/pan, pad → note map; `.SND` and `.WAV` sounds |
| **PGM MPC3000** | the same note parameters as the 2000XL, MPC3000 `.SND` sounds |

Samples are matched the way an MPC does: by name, case-insensitively, next to the program first,
then in sub-folders, then in a sibling folder (for the common `Programs/` + `Samples/` layout).

Not reproduced: MPC insert effects, LFOs, pitch and filter envelopes, Q-Link assignments,
warp/time-stretch, the MPC2000XL "decay switch" mode (played as a normal note) and the MPC's
individual-output routing (all pads start on Main; use **Outputs** to route them).

**Copy-protected expansions**: some commercial expansions are encrypted so that only Akai's
software can open them. Kaia detects them and says so; it does not try to unlock them.

## Quality checks

* `KaiaTests` builds synthetic programs in every supported format, loads them, renders MIDI
  through the engine and checks the audio: velocity layers, round robin, chokes, tuning,
  resampling, reverse, note-off behaviour, multi-out routing, state round trips, keygroups,
  zero heap allocations on the audio thread, CPU use, and fuzzed garbage input. With
  `--real-data <folder>` it also runs against real MPC files.
* Release binaries are checked with pluginval (strictness 10, VST3), clap-validator (CLAP), and a
  host harness (`KaiaHostTest`) that loads the built VST3 and LV2 like a DAW, plays every pad,
  restores saved state and checks multi-out routing.
* The test suite also passes under AddressSanitizer and UndefinedBehaviorSanitizer.
* The file readers (XPM, PGM, SND, XPN/zip and sample decoding) have coverage-guided fuzz
  targets (libFuzzer with both sanitizers), see [Tests/Fuzz/README.md](Tests/Fuzz/README.md).

Set `KAIA_DEBUG=1` in the environment to print diagnostics from the plugin to stderr.

## Troubleshooting

* **"N samples not found"**: the program refers to samples by name; keep the pack's folder
  structure intact, or use **Relink…** to point Kaia at the folder that holds them.
* **Pads are silent in a multi-out setup**: a pad routed to an aux output plays only there if the
  host has that output enabled. Use *Outputs → All pads to Main* to reset.
* **E-drum pads play the wrong sound**: check *Settings → Drum module* and that your kit is laid
  out as in the table above; the footer and the settings page show the last note received.
  Fix single drums by clicking the pad on the settings page (or with MIDI Learn).
* **A sound keeps repeating and the voice count climbs**: the sample has loop points and the pad
  is in note-on mode. Loops are off by default; check *Settings → Playback*. *Stop* silences
  everything.
* **Plugin doesn't load on an older distro**: the prebuilt binaries need glibc 2.35+; build from
  source instead.

## Contributing

See [CLAUDE.md](CLAUDE.md) for architecture, threading rules, format notes and the test/release
checklist.

## License

Kaia's own code is under the [MIT license](LICENSE). The plugin and the app as a whole are under
the GNU Affero General Public License v3
([licenses/AGPL-3.0.txt](licenses/AGPL-3.0.txt)), because they are built with JUCE. Kaia uses
JUCE (AGPLv3), the VST3 SDK (GPLv3 option), the LV2 headers (ISC), CLAP with
clap-juce-extensions (MIT), Google's Oboe on Android (Apache 2.0), and the Jost and IBM Plex Mono
fonts (SIL Open Font License). The logo's wordmark is drawn from the Michroma font (SIL Open Font
License). See [THIRD_PARTY.md](THIRD_PARTY.md).

MPC is a trademark of inMusic Brands. Kaia is an independent project, not affiliated with or
endorsed by Akai Professional or inMusic.

<p align="center">
  <sub>Kaia is free software by</sub><br><br>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="Resources/Logo/lunar-magma/lunar-magma-dark.svg">
    <img src="Resources/Logo/lunar-magma/lunar-magma-light.svg" alt="Lunar Magma" width="200">
  </picture>
</p>
