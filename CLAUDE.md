# CLAUDE.md

Guidance for Claude (and other agents) working on this repository.

## What Kaia is

Kaia is a drum sampler plugin (JUCE 9, C++20) that plays Akai MPC programs and expansions
directly: `.xpm` (MPC 1.x/2.x XML and MPC 3.x gzip-JSON), `.xpn` expansions (zip, read in place),
and `.pgm` (MPC500/1000/2500, MPC2000/2000XL, MPC3000 with `.SND` sounds). Formats: VST3, LV2,
CLAP and Standalone on Linux (primary platform); VST3/CLAP/Standalone (+AU) on Windows/macOS via CI;
an Android app (`android/`, see "Android" below) running the same processor with a Compose UI.

The owner built this to replace Kontakt Player for drum libraries because Kontakt crackled.
**Glitch-free, low-CPU playback is the top priority.** Never regress real-time safety.

## Repository workflow

* **Commit and push directly to `main`.** Don't create feature branches or open pull requests
  unless the owner asks for one.
* Claude Code setups (the web version especially) may create their own working branch for the
  session. Even then, don't use that branch: commit on `main` and push `main`
  (`git push origin HEAD:main`). Don't push the session branch.
* This is a solo project: branches and PRs add very little here and create unwanted overhead.
* End commit messages with the attribution lines given by the session (Co-Authored-By etc.).
* Keep `README.md` (user-facing) and this file in sync when behaviour, options or formats change.
* **Never write into the user's library** (expansions, program folders, samples). Kaia writes
  only inside the config folder (`UserFiles::configDirectory()`): settings, presets, library cache.
  One exception, the owner's request: on Android the user may pick the beats folder (setting
  `beatsFolder`, for syncing beats with Syncthing); beats are saved to and deleted from it.
  Second exception (owner's request, 2026-12-19): deleting programs from an `.xpn` in the Library
  (see "Deleting programs from an expansion" under Known gaps / ideas), only after a warning, and
  renaming them (2026-12-27).
  Nothing else writes into the library.
* Don't commit build output (`build*/` is ignored), generated `.xpn` packs, or third-party MPC
  files used for testing (they belong to other projects; keep them outside the repo).

## Android and desktop parity

* The desktop (plugin and standalone, `Source/UI`) and the Android app (`android/`) keep
  feature parity unless the owner asks otherwise. When you add or change a feature in one, do
  the same in the other in the same piece of work, without being asked, adapted to that
  platform's way of working (touch instead of mouse, a menu button instead of a right-click,
  and so on). A request that names one platform ("on Android, ...") still means both, unless it
  says the other shouldn't change.
* Leave a feature out of one only where that platform can't have it or the owner said so, and
  record the exception below (and in the README) so it isn't taken for a gap later. If it's
  unclear whether something belongs on both, ask.
* When finishing, say which platforms the change covers.
* Known, intended differences: see "Not on Android" under Android below (aux outputs, DAW sync,
  MIDI file drag (Share instead), pad on/off, the update check), plus the Android-only audio settings and latency
  test.

## Layout

```
Source/
  Model/Kit.h/.cpp          Kit / Pad / Layer data model, XML (de)serialisation for plugin state,
                            MPC default pad->note map, MPC fader-law helpers; limitValues (every kit
                            from outside passes through it: NaN/inf and absurd values never reach the
                            engine), clearPad / copyPadKeepingNotes (keep a pad's note or key range)
  Model/TriggerMap          e-drum modules (note -> DrumZone tables), fixed zone->pad layout,
                            editable note table + custom maps (drum-maps/*.kaiamap), learned notes;
                            resolve() = which pads each MIDI note plays
  Model/Loop                the Loop tab: 8 patterns (bars + hits (tick, pad, velocity) at kLoopPpq = 48 per
                            quarter), shared time signature, grid (1/4..1/32, triplets), swing, sync/BPM,
                            output (pads / MIDI); XML for the state; makeLoopMidiFile (SMF for dragging)
  Model/Keys                Keys mode: scales (names stored: never rename), Keys settings (root, scale, octave
                            of pad 1, MIDI channel, output, volume, ring out; noteForSlot), instrumentFromPad
  Model/LoopTemplates       template beats (kick/snare/closed hat as step strings), findDrumPads (by name,
                            GM note, then A01-A03), applyLoopTemplate; LoopBeats (the user's saved beats,
                            "My beats": <name>.mid files, see "My beats" below)
  Model/UserFiles           config folder (XDG on Linux, KAIA_CONFIG_DIR override, legacy
                            ~/Kaia migration), SharedSettings (PropertiesFile), Presets, drum-maps/,
                            Favourites (favourites.txt), midi/ (dragged-out Loop patterns, last 16 kept),
                            beats/ (the Loop tab's saved beats; LoopBeats::defaultDirectory)
  Formats/
    ZipReader               own zip reader: stored + deflate, Zip64, detects encryption (never decrypts)
    SampleSource            audio decoding (JUCE formats + .SND), SampleIndex (find samples by name),
                            ProgramLocation, bytesToText (safe UTF-8/UTF-16/Latin-1 decoding)
    SndDecoder              MPC2000XL (01 04) and MPC3000 (01 02) .SND
    XpmParser               XPM XML + JSON  -> Kit (sample *names*, resolved later)
    PgmParser               MPC1000-family, MPC2000XL, MPC3000 .pgm -> Kit
    KitLoader               listPrograms (folder / xpn / siblings), parseProgram (+ sample resolution),
                            loadSamples (parallel decode, weak cache), reloadKit, relinkMissing,
                            readPackArtwork (cover only, for the library tiles)
    Library                 scan of the library folders into packs (xpn / program folder / sample
                            folder), XML cache, LibraryService (shared, background scan thread)
    XpnEditor               deleting programs from an .xpn: makePlan (orphaned samples, previews),
                            apply / removeEntries (rewrites the zip next to itself, then swaps it in);
                            renaming one: renameProgram, nameProblem
    ProgramName             replaces the name inside an XPM/PGM in place, without re-writing the program
  Engine/
    SampleData.h            immutable decoded audio (float, zero-padded both ends), SampleMap
    KitRuntime              immutable render snapshot of a Kit (built on the message thread)
    SamplerEngine           voices, MIDI, layer selection, chokes, envelopes, SVF filter, multi-out,
                            the loop sequencer (LoopRuntime, HostTransport)
    SincTable               polyphase windowed-sinc tables (24 taps, 256 phases, 8 anti-alias bands)
  PluginProcessor           buses (Main + Aux 1-16), loader thread, state save/restore, edit API
  UI/                       LookAndFeel (colour themes: Default + 11 gradient themes, Jost/Plex Mono via
                            uiFont(), pad tint; see "Themes"), PadGrid (MPC layout,
                            pad 1 bottom-left, library drop target), PadEditor, ProgramBrowser, LibraryBrowser (TreeView,
                            audition, drag to pads; TileView: pack covers in 2-4 columns),
                            LoopEditor (Loop tab: step grid of the shown bank, a gap between beats (`Grid::stepX`/`stepAt`;
                            Android: `StepGeometry`) + velocity lane of the selected
                            pad, pattern buttons, templates, swing, "Drag MIDI" (external file drag + menu)),
                            FileBrowser (Files tab: plain folder tree over setting `filesFolder`,
                            filter over a background walk), SearchBox (text field + clear "x"),
                            KineticScroller (drag/fling/wheel scrolling on VBlank), SettingsPanel
                            (drum map editor), PluginEditor (header: tabs, pack artwork; the logo is a
                            transparent link to GitHub; footer: Stop, last MIDI note, status)
Resources/Fonts/            Jost Light/Regular/Bold (static instances of NAMsayin's variable Jost, OFL) and
                            IBM Plex Mono Light/Regular/SemiBold (the Phosphor theme; IBM's unmodified
                            files, OFL with Reserved Font Name "Plex"), embedded as binary data (KaiaFonts)
Resources/Logo/             the logo (made by tools/make_logo.py): a K built from pads (stem in the
                            text colour, arms lit in the accent) + "KAIA" in Michroma as outlines.
                            kaia-logo-dark/light (README), kaia-icon, kaia-app-icon(-N.png: plugin
                            ICON_BIG/ICON_SMALL, installer's hicolor icons), kaia-wordmark.svg
                            (embedded as KaiaLogo; the header draws the pad K in code so it follows
                            the accent). alt/ keeps the runner-up "pad one" logo (4x4 grid, pad 1 lit)
Tests/
  TestMain.cpp              KaiaTests: synthetic fixtures for every format + engine/audio assertions
  HostTest.cpp              KaiaHostTest: loads the *built* VST3/LV2 binary like a DAW and checks audio
  UiSnapshot.cpp            KaiaUiSnapshot: renders the real editor to PNG (docs/editor.png, loop.png; also
                            library.png/library-favourites.png/library-tiles.png/files.png/settings.png/
                            settings-themes.png when given a library
                            folder, files-filter.png with KAIA_SNAPSHOT_FILTER=<text>; KAIA_SNAPSHOT_LIBRARY2=<dir> adds a second library folder;
                            KAIA_SNAPSHOT_DISABLED_PADS=<indices> switches pad positions off,
                            KAIA_SNAPSHOT_PAD_SWITCH=1 adds pads-switch.png (on/off mode);
                            KAIA_SNAPSHOT_DELETE=1 adds library-delete(-confirm).png, library-rename.png;
                            keys.png: Keys mode over the playing loop;
                            KAIA_SNAPSHOT_THEMES=1 adds the editor in every theme, plain and with the pad
                            tint: theme-NN-<name>[-tint].png)
  Fuzz/                     libFuzzer targets (KAIA_BUILD_FUZZERS, clang): Xpm, Pgm, Snd, Audio, Xpn;
                            README.md has build/run steps and the findings so far
tools/
  make_fonts.py             makes Resources/Fonts/ from Jost[wght].ttf (needs fontTools)
  make_logo.py              makes the Resources/Logo/ SVGs from Michroma-Regular.ttf (needs fontTools);
                            re-render the PNGs from the SVGs with a browser afterwards
  make_demo_pack.py         generates "Kaia Demo Kit.xpn" (synthesized drums, safe to redistribute)
  sandbox-sysroot.sh        header-only sysroot for build machines without the distro -dev packages
  xatoms.c                  pre-registers X11 atoms so JUCE windows work on a bare Xvfb
android/                   the Android app (Gradle; see "Android" below and android/README.md)
cmake/glibc_compat.{h,c}    portable Linux build: glibc 2.35 baseline (see below)
cmake/PatchJuce.cmake       Kaia's fixes to JUCE sources (MP3 decoder, X11 cursor, resizable editor window), applied after fetching JUCE
packaging/install.sh        user/system install of the release archive (also `--from <build dir>`)
build.sh                    one-command source build for users (`--deps`, `--install`)
.github/workflows/build.yml CI: Linux (portable, ubuntu-22.04) + Windows + macOS, runs KaiaTests;
                            android: signed Kaia-<version>-android-universal.apk
```

UI text: always use `uiFont (height, bold)`. It draws Jost 1.4x larger than the layout height (Jost
has a small x-height), Regular below 24 px and Light above, Bold for bold text; the look-and-feel
maps JUCE's own default fonts (menus, dialogs, text editors) to Jost too. The Phosphor theme swaps in
IBM Plex Mono (at 1.08x, so text takes about the same room). Don't keep `Font`s in statics (they hold
the typeface past JUCE's shutdown); a component that caches fonts in a member refreshes them in
`lookAndFeelChanged()` (a theme change sends one).

Themes (`themes()` in LookAndFeel.cpp; settings `theme` = its name, `tintPads`): the
`Colours::` tokens are variables that `applyTheme()` sets. Index 0, *Default*, is Kaia's original
look (blue accent 0xff3d8bff; keep it pixel-identical; the user-picked highlight colour was
removed 2026-11-06, the themes replace it, and the old `accent` setting is ignored). The others set `Colours::gradient`: panels
and outlines come from the background mixed with the theme's `tint`, pads are translucent so the
corner glows show through, and highlights paint with the inkA -> inkB -> inkC gradient through
`setInk()`, `drawInkText()` (the gradient spans the text, not the box), `drawInkOutline()` (Synthwave's
`neon` adds a glow) and labels with `inkLabelProperty`. `Colours::accent` is inkB there, so plain
accent uses still match. Knobs are tick rings in gradient themes, toggled buttons are outlined
instead of filled. `KaiaEditor::themeChanged()` applies a new theme to an open window:
`restyleComponents()` swaps colours set with `setColour` (stored as `jcclr_` properties) from the old
theme's tokens to the new one's and re-sets uiFont() fonts on Labels/TextEditors, then
`sendLookAndFeelChange()`. The tokens are shared by every open editor, so each compares the settings
with the theme it shows itself (`shownTheme`, `shownTint`, `shownColours`), not with `Colours::theme`. "Tint pads" (`fillPadTint()`) lays the theme's `dominant` colour over the
pads at 13% (6% empty). Add a theme by appending to `themes()` (names are stored in settings: never
rename one).

Window size: every control lives in `KaiaEditor::content`, laid out at a logical size and scaled
with an `AffineTransform` (`zoomForSize`): above the design size 1120x720 it zooms by
min(w/1120, h/720) (setting `zoomWithWindow`, on by default), below the smallest layout 900x600 it
shrinks; otherwise 1:1. So the constrainer only has a floor (450x300) and no real maximum: hosts
may pick any size or aspect, and full screen. Lay out components in content coordinates (`layoutContent()`),
repaint through `content`. The size is kept per instance and in the state (`editorWidth/Height`).
Hosts that resize the editor's window through X alone (Carla 2.5 for VST3, so Carlita) only resize
the plugin wrapper's component: `KaiaEditor::parentSizeChanged()` takes its size (not in the
standalone app, which lays the editor out itself).

A host can close the editor at any moment, also with a menu or dialog open: callbacks of
`showMenuAsync`, `enterModalState`, `showAsync` and `callAsync` run after that too, so they check a
`SafePointer` (tree rows, which a rebuild deletes: a `juce::WeakReference`) before touching `this`.

Namespace is `kaia`. Code style follows JUCE (4-space indent, `function (args)` with a space,
braces on their own line).

## Threading model (must hold)

* **Message thread** owns `Kit` and `SampleMap` in `KaiaProcessor`. All edits go through
  `editPad`/`editKit` -> `rebuildRuntime()` -> `engine.setRuntime(buildRuntime(...))`.
* **Loader thread** (`KaiaProcessor::LoaderThread`) runs jobs that capture *copies* of what they
  need and post results back with `postToMessageThread` (guarded by the `alive` flag). Every
  user-initiated load bumps `loadGeneration`; stale jobs/results are dropped and
  `progressCallback(generation)` cancels superseded loads.
* **Audio thread** only touches `SamplerEngine::process`. It must never allocate, free, lock or
  block. New kits arrive through an atomic `pending` pointer; the previous `KitRuntime` is
  *retired* until no voice references it, then handed to the message thread through a lock-free
  FIFO (`collectGarbage()` on a 10 Hz timer). UI pad clicks reach the engine through a lock-free
  FIFO (`auditionNoteOn/Off`).
* MIDI input goes through `KitRuntime::padsForInput` (trigger map resolved at build time);
  UI auditions and simult targets use `padsForNote` (program notes). Voices carry the pad's
  program note (`note`, used by mute targets) and the MIDI note that started them (`inputNote`,
  used by note-off). Changing the trigger map = `rebuildRuntime()`; nothing on the audio path
  costs more than a table lookup, and Kaia must stay zero-latency.
* Library previews: a `PreviewSound` (pad + its samples, decoded on `previewPool`) becomes part of
  the next runtime snapshot (`KitRuntime::preview`, `previewId`); `engine.startPreview(id)` waits
  until that snapshot is active. Every `rebuildRuntime()` passes the current preview along.
* MIDI Learn: the engine publishes the last note-on as `(sequence << 8) | note` in an atomic (and
  its velocity in another); the processor's timer polls it while a pad is learning, the editor's
  header and the settings map editor poll it for display and "Learn".
* Pads started by the same note event never choke each other (`eventFirstSerial`): a note may play
  several pads (open hi-hat = A08 + A04). Simult targets carry the original input note, so the
  same note-off releases them.
* Pad on/off (owner's design, 2026-12-01): the power button above pad 16 (`PadGrid::switchButton`)
  enters on/off mode (`PadGrid::switchMode`, UI only): taps switch pads instead of playing them,
  each pad shows a power symbol, and row switches (`rowToggles`, right of the pads; room for them
  is always kept so the pads don't move) switch the 4 pads of a row. Leaving the mode keeps pads
  off. Pads are switched by position, in every bank (owner's choice): `KaiaProcessor::disabledSlots`
  (atomic, bit i = pad i+1 of every bank); `buildRuntime (..., padMaskForSlots (slots))` gives
  those pads no layers, so no input note, audition or simult target reaches them; keygroup programs
  ignore it (button hidden). Instance state: kept across kit loads, saved in `KaiaState`
  (`disabledSlots`), not in presets or shared settings. Older attributes still load: `disabledPads`
  (pad indices, briefly per bank; `slotsFromPadList`) and `disabledRows` (bit r = row r; `slotsFromRows`).
* Loop tab: `KaiaProcessor::loop` (message thread) -> `editLoop()` -> `engine.setLoop
  (LoopRuntime::build (loop))`, its own atomic `pendingLoop`; the audio thread swaps it in and hands
  the old one back through `loopGarbageFifo` (freed in `collectGarbage()`). Play/sync/BPM are
  atomics. `processBlock` passes the host's playhead (`HostTransport`) before `process()`;
  `scheduleLoop()` turns the block's tick range (host ppq when synced and the host has a position,
  else its own clock, restarted by every Play) into up to 512 sample-accurate hits, merged with the
  MIDI input in time order. Hits call `triggerPad` directly (input note -1, so no MIDI note-off
  releases them); hits on the same step are one event (no choking each other); note-on pads get
  `gateLeft` = one grid step, then release. Hits are stored in ticks, so grid changes keep them;
  swing is applied in `LoopRuntime::build` (`Loop::swungTick`: pairs of 8ths/16ths warped inside
  each bar, a pair cut by the bar line stays straight), so runtime hits have fractional ticks.
  Patterns: the runtime holds all 8 and `current`; the audio thread plays `playingPattern` and
  switches to `current` only at the end of the playing pattern (when starting: right away). Synced,
  a pattern's position is `(host tick - patternOrigin) mod length` when it starts or the host jumps by
  more than a tick (`kHostJumpTicks`); otherwise every block plays on from exactly where the last one
  ended (`ownTicks`) up to where the host's block ends, so rounding neither doubles nor drops a hit on a
  block boundary (KaiaTests `looptiming`: keep it passing). The origin is the switch point,
  reset to 0 (the host's bars) when starting or when the host jumps. `getPlayingPattern()` (-1 when
  stopped) drives the UI's playhead (only on the shown pattern) and the blinking queued button.
  MIDI out (`Loop::output`): `sendLoopNote` writes note-ons into a fixed array, with the pad's
  `KitRuntime::outNote` (`padOutputNotes`: the note that plays the pad, preferring learned notes,
  the module table's order and notes that play the fewest pads; the program note without a map),
  channel 10; note-offs after one grid step (`midiNoteLeft`, carried across blocks), all of them at
  once when the loop stops or the output changes; `processBlock` clears the host's MIDI buffer and
  `writeLoopMidi()` adds them (the plugin now declares a MIDI output: `NEEDS_MIDI_OUTPUT`,
  `producesMidi()`; LV2 port indices don't change). Dragged clips use the same notes
  (`getPadOutputNotes()`, `writeLoopMidiFile()` into `midi/`, then
  `performExternalDragDropOfFiles`).
  Instance state like the disabled pads: kept across kit loads, saved in `KaiaState` (`<Loop>` with
  `<Pattern index bars hits>` children and `playing`; only a synced loop resumes playing on restore;
  the first version's `bars`/`hits` attributes on `<Loop>` load into pattern 1), not in presets.
* My beats (owner's request, 2026-12-02): the Loop tab's *My beats* menu (desktop: button next to
  Templates; Android: in *Setup*) saves the current pattern as a standard MIDI file `<name>.mid`
  (owner's preference over a Kaia format; `LoopBeats::save`): `makeLoopMidiFile` (as Drag MIDI: swing
  applied, `padOutputNotes`, channel 10, tempo = `getLoopBpm()`) plus a sequencer-specific meta event
  (FF 7F, id 7D "Kaia") holding `<KaiaBeat version="2" notes=hash>` with a `<Loop>` whose pattern 0 is
  the beat (numerator, denominator, grid, swing, swing unit, unswung ticks, pad indices; bpm stored but
  not applied). `LoopBeats::read` uses that data while the file's notes still match the hash (exact
  round trip: hits keep their pad indices, positions in all banks, even pads with no note; unlike
  templates, which look for drum roles); a foreign `.mid`/`.midi` or an edited beat is imported from
  its notes (`LoopBeats::notePads`: a pad's own output note first, then the trigger map's first pad;
  ticks rounded to kLoopPpq, swing 50, bars from the track length, grid = coarsest of 1/16, 1/16T,
  1/32, 1/32T that fits). First-version `<name>.kaiabeat` XML files are still listed and read
  (`kLegacyExtension`). Recall goes through `apply` + `editLoop` and asks before replacing hits.
  Folder: desktop always `LoopBeats::defaultDirectory()` (`<config>/beats`); Android uses the
  shared setting `beatsFolder` (`LoopBeats::directoryFor`, absolute path or default; Settings →
  Loop beats) so a Syncthing folder can be shared with the desktop's `beats/`. `list()` walks the
  folder (subfolders = groups, hidden files skipped, at most 2000) every time a menu opens: no
  cache, so synced files appear at once. Files are size-capped (4 MB), the meta event's text goes
  through `bytesToText`; delete only removes beat files (`isBeatFile`) inside the folder. In narrow layouts the Time/Grid captions are
  hidden to leave room for both buttons.
* Keys mode (owner's request, 2026-12-13; like an MPC's pad perform notes): the *Keys* button right
  of the bank buttons (`KaiaProcessor::setKeysMode`, saved with the project) makes the 16 pads play
  the *instrument* at `Keys::noteForSlot (slot)`: the scale from the root in octave `octave` (C3 = 60),
  pad 1 bottom-left, row by row. The bank row becomes the keys bar (sound menu, root, scale, octave,
  volume when there's room). The instrument is a second `Kit` of the instance (`instrument` +
  `instrumentSamples`, keygroup zones): a keygroup program (`loadInstrumentProgram`) or one zone over
  every key made from a pad/sample (`instrumentFromPad`: key tracking, root 60 unless the layer or
  sample has one, chokes/routing dropped, release >= 60 ms). A pad of this kit shares its decoded
  samples; anything else is reloaded on the loader thread with its own `instrumentGeneration`.
  `buildRuntime (..., &InstrumentSound)` puts the zones in `KitRuntime::instrument` (trigger NoteOn,
  loops played whatever `playLoops` says; `Keys::ringOut` = OneShot, no loops), its gain (program
  volume + `Keys::volumeDb`), the output and `instrumentChannel`. Engine: UI keys come through the
  UI FIFO (`keyNoteOn/Off`), MIDI on `instrumentChannel` (0 = off) goes to the instrument instead of
  the drums (chromatic, not MIDI-learned); voices carry `instrument = true` (padIndex
  `kInstrumentPad`), which drum mute groups/targets and drum note-offs skip; zones with `mono` cut
  each other; pitch bend applies (keygroup voices). Feedback per note: `getKeyHitCount`,
  `getKeyVoiceCount`. State: `<Keys root scale octave midiChannel output volumeDb ringOut mode>` with
  the instrument's `<Kit>` inside (`cachedKeysXml` for host threads), samples reloaded synchronously
  in `setStateInformation`; not in presets, kept across kit loads. Drops on the pads in Keys mode
  (library sample/pad, audio file) set the instrument; the library's sample, pad and program menus
  have *Play in Keys mode*. The loop doesn't record or play the instrument yet. Android: `json::keys` /
  `applyKeysPatch` (JsonBridge), JNI `keysJson`, `keyDown/keyUp`, `setKeysMode`, `editKeys`, `instrumentFrom*`,
  `instrumentProgram`, `clearInstrument`; `KaiaStore.keys` (`KeysInfo`); poll ints 264..391 / 392..519 =
  `getKeyVoiceCount` / `getKeyHitCount` per note; `PadGrid.kt`: `KeysBar` replaces the bank row, `KeyCell`,
  `TouchTracker` plays `keys.notes` (each finger keeps the note it started, so octave changes don't hang
  notes), `KeysMenuHost` (sound, volume, ring out, MIDI channel).
* Computer keyboard (owner's request, 2026-12-27; the keys as in Chippy, by character): ZXCV / ASDF /
  QWER / 1234 play pads 1-16 of the shown bank, in Keys mode the pads' notes. `KaiaEditor::keyPressed`
  (only gets keys that no focused text field or list used) -> `PadGrid::keyDown`, velocity 110, through the
  same audition FIFO as clicks; it doesn't select the pad (like MIDI). `heldKeys` keeps the note each key
  started; released by `keyStateChanged`, the grid's timer (releases that went elsewhere) or losing
  the focus. Other keys return false, so hosts keep their shortcuts. Only the standalone grabs the
  keyboard by itself; `EDITOR_WANTS_KEYBOARD_FOCUS` is on (macOS ignores keys without it). Android:
  `ui/KeyboardPads.kt` from `MainActivity.onKeyDown/onKeyUp` (by key code). Check with real key events:
  `KAIA_SNAPSHOT_KEYS=<seconds>` in `KaiaUiSnapshot` prints pad hits while something injects keys (XTest).
* Clone pad (desktop: pad menu *Clone pad from* > bank > pad; Android: the bank bar's ⋮ pad menu > *Clone
  another pad…*): `KaiaProcessor::clonePad (target, source)` copies the source pad of the same kit with
  `copyPadKeepingNotes` (Kit.h, also used by Copy/Paste): layers and every setting, the target keeps
  its note (keygroups: key range). Samples are shared through the `SampleMap`, nothing is reloaded.
* Copy/Paste pad (desktop pad menu; Android ⋮ pad menu): `KaiaProcessor::copyPad`/`pastePad`, the copy
  (`padClipboard`, per instance) outlives kit loads. Pasting with every sample already in the
  `SampleMap` is a plain `copyPadKeepingNotes`; into another kit the pad's samples are loaded on the
  loader thread first (`KitLoader::loadSamples` on a one-pad kit). JNI `copyPad`/`pastePad`/`hasCopiedPad`.
* Recent files: `Recents::list/add` (UserFiles; shared setting `recent`, 12 paths). Desktop: *Open →
  Recent* (files picked in Open); Android: *Recent…* in Programs (files opened from the Files tab,
  `KaiaStore.openFile`; JNI `recents`/`addRecent`).
* Sample loops are only honoured when the shared setting `playLoops` is on (off by default);
  `buildRuntime (..., playLoops)` drops them otherwise.
* `KaiaTests` overrides global `operator new` and fails if `process()` allocates — keep it passing.
* `getStateInformation` may be called off the message thread: it then uses `cachedKitXml`
  (refreshed by the timer when `stateDirty`). `setStateInformation` loads samples synchronously
  so offline renders right after a project load are correct.

## Format decisions (verify against real files when possible)

XPM (MPC software):
* `Instrument number` = pad number, 1-based (0-based detected automatically); `PadNoteMap`
  `PadNote number` likewise. Missing map -> MPC default (A01=37, A02=36, A03=42, ...; banks E-H get
  the unused notes 0-34, 99-127).
* Instrument/program `Volume` is a fader position: gain = 2·v², so 0.707946 = 0 dB, 1.0 = +6 dB.
  Layer `Volume` is linear gain (1.0 = 0 dB). Pans are 0..1 with 0.5 centre.
* `ZonePlay`: 0 cycle, 1 velocity (all matching layers stack), 2 random, 3 treated as cycle.
* `TriggerMode`: 0 one-shot, 1 note-off (plays on release), 2 note-on; if absent, `OneShot`.
* Envelope times are normalised 0..1 on a log scale 1 ms .. 100 s. `VolumeADEnvelope` True = AD;
  `VolumeDecayType` True = decay from **end** (sample plays fully, tail fades over Decay).
* Layer `RootNote` is stored as MIDI note + 1. Keygroup key tracking = `!IgnoreBaseNote || KeyTrack`.
* Region: `SliceStart/SliceEnd` if set, else `SampleStart/SampleEnd`; `Offset` added to start.
* `MuteTarget1-4` / `SimultTarget1-4` are interpreted as MIDI notes (0 = off). Unverified.
* MPC 3 JSON: gzip, 5 header lines (`ACVS`, version, `SerialisableProgramData`, `json`, OS) then
  JSON; `program.type == 1` is keygroup; instruments in `drum.instruments`, layers in `layersv`.
  Samples usually live in `<program>_[ProgramData]/`.
* Filter type ids 1-18 map to LP/HP/BP/notch 12/24 dB; 29 = MPC3000 LP; others pass through.

PGM:
* MPC500/1000/2500: 10756 bytes, header "MPC1000 PGM 1.00", 64 pads × 0xA4 from 0x18, 4 samples ×
  0x18 per pad, pad->note table at 0x2918. Tuning in cents. Velocity range byte order: low, high.
* MPC2000XL (`07 04`) and MPC3000 (`07 00`): parameters are **per note** (35..98) plus a
  pad->note table; tune in 1/10 semitone; velocity switch: vel > threshold1 plays note A's sound,
  > threshold2 note B's. Unmapped notes that have a sound get pads in banks E+.
* Classic attack/decay 0..100 -> (v²+1)/2 ms (VMPC2000XL firmware curve); decay mode 0 = end.
* `.SND`: 2000XL has a 42-byte header and stores stereo as the whole left block then the right;
  MPC3000 has a 38-byte header, 44.1 kHz.

E-drum modules (`TriggerMap.cpp`): zone layout A01 kick, A02 snare, A03 HH closed, A04 HH pedal,
A05 snare rim, A06 cross-stick, A07 crash 1, A08 HH open, A09 tom 4 (floor) .. A12 tom 1 (high), A13
ride, A14 ride bell, A15 crash 2 edge, A16 crash 2; tom rims and the ride edge play the head/bow pad.
The open hi-hat notes also play A04 (owner's request: both pads at once). This layout and the
TD-10 notes come from the owner's own TD-10: toms reversed (low tom on A09), 22/26 hi-hat edges,
52 and 10 -> A15. The TD-10 table is the owner's own choice: 49 -> A13 (with 51 and 59), 55 -> A16,
57 -> A07, 53 -> A14; the other Roland classic modules keep 49/55 -> A07, 51/59 -> A13, 53 -> A14,
57 -> A16. **Every factory map must give every pad a note** (checked by KaiaTests; the owner
withdrew an earlier request to leave TD-10 hits unmapped: unmapping belongs in custom maps). Note tables are factory defaults: Roland classic (TD-3..TD-10)
36/38/40, 37 cross-stick (no note of their own; GM side stick so the pad isn't empty), toms 48/50 45/47 43/58 41/39, HH 42+22 / 46+26 / 44, crash 1 49/55, crash 2 57 + edge 52,
ride 51/59, bell 53; modern Roland and Alesis are the same table; Yamaha DTX toms 48/47/43 (DTX402
reference), 37 closed rim, 83 foot splash; GM for the rest. Partly checked against the published
TD-17/TD-27 and DTX402 maps; the rest is unverified. The active map is a note table in
`TriggerMap::notes` (editable in Settings, saveable as `custom:<name>`); settings store it only when
it differs from the factory table (`drumNotes`), so built-in modules pick up improved defaults,
while projects always store it. With a module, unlisted
notes are ignored and HH pads share mute group 33 (`kHiHatChokeGroup`) unless the kit groups them.
Keygroup programs ignore the map. The map is global (settings) and also saved per project
(`<TriggerMap>` in `KaiaState`); projects without one keep the instance's default.

Engine behaviour worth knowing: velocity -> level is linear amplitude scaled by `velToLevel`;
pan is a balance law (centre = unity); chokes fade in 5 ms, mono retrigger 3 ms; at most 128 voices
sound (`kMaxVoices`), then a released one (else the oldest) fades out in one of 32 spare slots
(`kFadingVoices`) rather than clicking; a pad's `polyphony` counts hits, however many layers each
starts (`Voice::hit`); loops only apply
in note-on mode and only with the `playLoops` setting on; program individual-output routing is ignored (all pads start on Main).

Encrypted (copy-protected) expansions are detected and reported. Do not add decryption.

## Building

Normal machine:
```sh
./build.sh --deps            # installs -dev packages, configures, builds into ./build
# or
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```
JUCE 9.0.4 and clap-juce-extensions (pinned commit) are fetched by CMake unless
`-DKAIA_JUCE_DIR=...` / `-DKAIA_CLAP_EXT_DIR=...` point at local checkouts. The fetched JUCE is
patched by `cmake/PatchJuce.cmake`: the MP3 decoder out-of-bounds write (from mpg123's CVE-2006-1655
fix), and the X11 normal cursor (JUCE sets the window's cursor to None = the parent's, so an
embedded editor showed the host's cursor, e.g. Reaper's resize arrow when entered from the side;
the patch defines XC_left_ptr, and `KaiaEditor::CursorRefresher` forces a cursor update on mouse
enter, as JUCE already does on Windows/macOS), and the X size hints of the plugin wrappers' windows
on Linux (JUCE pins an embedded editor's window to min = max = its size, so hosts that read the hints,
Carla 2.5 and through it Carlita, never resized Kaia; the patch adds `windowIsResizable` there when the
editor is resizable). It runs on a fresh fetch and again at every configure
(a no-op once patched), edits single lines, keeps JUCE's CRLF line endings, skips sources already
patched, and stops with an error if the code no longer matches: on a JUCE bump, check whether JUCE
fixed it and update or drop the fix. A local `KAIA_JUCE_DIR` is only checked (warning); patch it with
`cmake -DJUCE_SOURCE_DIR=<dir> -P cmake/PatchJuce.cmake`.

Options: `KAIA_BUILD_PLUGIN` (ON), `KAIA_BUILD_CLAP` (ON), `KAIA_BUILD_TESTS` (ON),
`KAIA_PORTABLE_LINUX` (OFF; use for release binaries), `KAIA_BUILD_HOST_TEST` (OFF; builds
`KaiaHostTest` and `KaiaUiSnapshot`), `KAIA_BUILD_FUZZERS` (OFF; clang only, libFuzzer + ASan/UBSan). Release builds use LTO and take 6-8 minutes on 2 cores
(about 13 with the host-test tools as well); the tests-only build (`-DKAIA_BUILD_PLUGIN=OFF`)
takes about a minute and is the one to iterate with for parser/engine work.

Restricted sandbox (no apt, GitHub reachable): run `tools/sandbox-sysroot.sh <dir>` and export
the `PKG_CONFIG_PATH`, `CPATH` and `LIBRARY_PATH` it prints before configuring. In the Claude
agent sandbox the GitHub Actions API is blocked by the proxy, so CI results can't be read from
there; check the Actions tab on github.com (or ask the owner) after pushing.

## Testing — run before every push that touches Source/

```sh
./build/KaiaTests_artefacts/Release/KaiaTests                 # all checks must pass
./build/KaiaTests_artefacts/Release/KaiaTests --real-data DIR  # optional: real MPC files
./build/KaiaTests_artefacts/Release/KaiaTests --only loop,looptiming --workdir DIR   # some of them (names: main())
```
`--only` with a `--workdir` each (its contents are deleted) lets slow builds (sanitizers) run in parallel.
Tests set `KAIA_CONFIG_DIR` to their work dir, so they never touch the real config folder. For
`KaiaUiSnapshot` set it yourself.

Real-data layout used so far (not in the repo): `DIR/mpcmaid/test.pgm` (MPCMaid),
`DIR/vmpc/TEST1|TEST2/*.PGM+*.SND`, `DIR/vmpc/RealMpc2000xl`, `DIR/vmpc/RealMpc3000`
(VMPC2000XL repo), `DIR/mpc_valet/Reference.xpm`.

Sanitizers: configure a Debug build with `-DCMAKE_CXX_FLAGS="-fsanitize=address,undefined"`
(and the same linker flag) and `-DKAIA_BUILD_PLUGIN=OFF`; everything except the CPU-budget
check must pass.

Fuzzing (`Tests/Fuzz/README.md`): seeds come from `KaiaTests --write-fuzz-corpus <dir>`. Run the
targets after touching a parser, `ZipReader`, `SndDecoder` or `loadSample`, and turn every fixed
crash into a `KaiaTests` check. Text from outside files goes through `bytesToText` /
`readTextFile` / `parseXmlFile` (strict `isValidUtf8`, Latin-1 fallback), never
`File::loadFileAsString`, `juce::parseXML (File)` or `CharPointer_UTF8::isValidString`: JUCE
accepts some invalid UTF-8 and its XML parser then reads out of bounds. `loadSample` refuses WAVs
whose metadata chunks claim far more than the file holds (JUCE would allocate it). JUCE's MP3
decoder is patched at configure time (see Building).

Plugin binaries (Linux, headless):
* pluginval: `xvfb-run -a pluginval --strictness-level 10 --validate-in-process --validate build/Kaia_artefacts/Release/VST3/Kaia.vst3`
  (download pluginval_Linux.zip from github.com/Tracktion/pluginval releases).
* clap-validator: `clap-validator validate build/Kaia_artefacts/Release/CLAP/Kaia.clap`
  (github.com/free-audio/clap-validator releases). 3 preset-discovery tests are expected to skip.
* Host test: `KaiaHostTest <Kaia.vst3|Kaia.lv2> <program> <outdir> [--editor-seconds N]`.
  It wraps the state the way a host does (VST3 `VST3PluginState`/`IComponent`, LV2 Turtle blob)
  — don't use `setPlayConfigDetails` on hosted instances, it resets bus activation.
* For any JUCE GUI tool on Xvfb: start Xvfb with `-noreset`, run the compiled `tools/xatoms`
  first. The embedded VST3 editor still renders blank under a WM-less Xvfb (XEmbed); use
  `KaiaUiSnapshot <pack> docs <pad>` for screenshots instead.

## Releases (Linux)

1. Configure with `-DKAIA_PORTABLE_LINUX=ON`, build.
2. Check the glibc baseline: `objdump -T <binary> | grep -oE 'GLIBC_[0-9.]+' | sort -V | tail -1`
   must be `GLIBC_2.35` and there must be no `GLIBCXX` entries. If new symbols appear, add a
   hidden shim to `cmake/glibc_compat.c` rather than raising the baseline.
3. Package `Kaia-<version>-linux-x86_64/` (packages are named `<App>-<version>-<platform>-<architecture>`): `VST3/ LV2/ CLAP/ Standalone/`
   (the standalone binary renamed to lowercase `kaia`, as installed by install.sh; strip the binaries with
   `strip --strip-unneeded`), `install.sh`, `README.md`, `LICENSE`, `licenses/AGPL-3.0.txt`, `THIRD_PARTY.md`,
   `docs/editor.png`, `Resources/Logo/kaia-logo-*.svg` (README header), `icons/`
   (`Resources/Logo/kaia-app-icon-*.png`, used by install.sh), and `Kaia Demo Kit.xpn` from
   `tools/make_demo_pack.py`. The CI Linux job produces the same archive as an artifact.
4. Re-run pluginval, clap-validator and the host test on the stripped, installed binaries.

## Android

`android/` is a Gradle project (AGP 8.9, Kotlin 2.1, Compose, minSdk 29, targetSdk 35). Packages are
named `Kaia-<version>-android-universal.apk` (`<App>-<version>-<platform>-<architecture>`; version as for the desktop packages; a build limited to one ABI with `-PkaiaAbis` names it instead, e.g. `-android-arm64`). Release signing comes from the repo
secrets `ANDROID_KEYSTORE_BASE64` (decoded by CI to `ANDROID_KEYSTORE_PATH`), `ANDROID_KEYSTORE_PASSWORD`,
`ANDROID_KEY_ALIAS`, `ANDROID_KEY_PASSWORD`; without them the debug key signs. Application id
`io.github.singularity098.kaia` (don't change: updates need the same id and key).

* Native (`app/src/main/cpp`): libkaia.so = `Source/` core + `PluginProcessor.cpp` built with
  `KAIA_HEADLESS=1` (juce_audio_processors_headless, no GUI modules: the master volume is a plain
  `AudioParameterFloat` saved in the same `PARAMS` XML as the plugin's APVTS, no editor, aux buses
  off). JUCE module sources are compiled directly (JUCE's CMake API doesn't do Android) with
  `JUCE_ANDROID=1` and the NDK's cpufeatures. Keep `PluginProcessor` changes behind `KAIA_HEADLESS`
  only where the plugin needs something Android can't have; anything else is shared.
* JUCE init: `Native.load()` loads the library (JUCE's `JNI_OnLoad` registers
  `com.rmsl.juce.Java.initialiseJUCE`), then `Java.initialiseJUCE(context)`, then `Native.nativeInit`
  creates `ScopedJuceInitialiser_GUI` on Android's main thread, which becomes JUCE's message thread
  (timers, `callAsync`, change messages run on the main looper). All `Native` calls are main-thread
  unless documented otherwise. `KAIA_CONFIG_DIR` = the app's `files/kaia`.
* Audio: `AudioHost` (Oboe, LowLatency + Exclusive, float stereo, `Usage::Game`) calls
  `processBlock` in blocks of at most 1024 with a preallocated buffer. Settings' audio line shows the
  sharing mode granted and MMAP (`oboe::OboeExtensions::isMMapUsed`), plus the system properties
  `aaudio.mmap_policy` / `aaudio.mmap_exclusive_policy`. The stream has Oboe's performance hint on
  (`setPerformanceHintEnabled`, ADPF). Setting `askForMMap` (off by default, experimental) calls
  libaaudio's `AAudio_setMMapPolicy (AUTO)` (dlsym, as OboeTester) before opening, for phones whose
  property keeps apps off MMAP; off = policy unspecified (the phone's own).
  Latency test (Settings, `LatencyTest.kt`): `latencyTap` asks `AudioHost` for a 30 ms 2 kHz beep that
  starts with the next callback (where a pad hit would); `testToneTime` turns its frame into speaker
  time with Oboe's timestamp (own frame counter `renderedFrames` mapped to `getFramesWritten()`, which
  takes a lock, so never in the callback), minus the MotionEvent's time = the part after the touchscreen.
  `MicRecorder` (only while the dialog is open, RECORD_AUDIO asked there) keeps the last 3 s of the mic;
  700 ms after a tap `analyseTap` (`TapAnalysis.cpp`, plain C++) finds the beep (demodulated at 2 kHz,
  located by its length) and the tap's click before it: the whole chain, like OboeTester. Taps at least
  1.2 s apart. MIDI from Kotlin's
  `MidiReceiver`s (one per output port of every device) goes through `pushMidi` (a mutex among producers
  only; a `MidiStreamParser` per port, as running status and cut messages belong to one stream) into an
  `AbstractFifo` that the callback drains: nothing on the audio path allocates or locks. Loop MIDI out:
  the callback pushes into `MidiOut`'s FIFO and posts a semaphore (a `juce::WaitableEvent` would lock),
  a thread sends through AMidi. Disconnects reopen the stream.
* UI: `KaiaStore` holds Compose state rebuilt from JSON (`JsonBridge`: kit, pad, state, loop) after
  change messages and our own edits; edits go through JSON patches (`applyPadPatch` etc.). Per-frame
  values come from `Native.poll` (int/float arrays) in one `withFrameNanos` loop and are only read in
  draw phases (pad flashes, playhead) so playing never recomposes. Pads: one `pointerInteropFilter`
  for the grid, `requestUnbufferedDispatch` on touch-down (no waiting for the next frame), velocity
  from the touch's height; a finger sliding onto another pad releases the old one and plays the new
  one at its landing velocity (`TouchTracker.slide` walks the path, history included, so fast swipes
  don't skip pads; the selection stays on the landing pad). `padUp` releases the note `padDown` played
  (`Session::heldNotes`), whatever the kit, the pad's note or the mode are by then; anything that calls
  `padDown` in a gesture calls `padUp` in a `finally`. No long press on the pads (owner's
  request, 2026-12-13: a held pad may be sustaining a note): the pad menu (`PadMenu`) opens from the
  ⋮ button at the end of the bank bar, for the selected pad; Keys mode's menu from its sound button.
  Bank buttons share the bar's width but stay at least 44dp wide (room for the letter); when eight
  don't fit they scroll sideways (selected bank kept in view), while Keys and ⋮ always show.
  Layout: wide (>= 600dp and landscape) = desktop layout; else bottom nav.
  The Library tab keeps its view (search, open packs, tile pack, scroll positions) in `LibraryView`, a
  process-wide object, so switching tabs or layouts returns to it.
  Themes: `ui/theme/KaiaTheme.kt` copies `themes()` (same names, same token formulas); add a theme
  to both.
* Launcher icon: an adaptive icon (`mipmap-anydpi-v26/ic_launcher.xml`: background
  `kaia_icon_background`, foreground `drawable/ic_launcher_foreground.xml` = the pad K, 52dp of the 108dp
  canvas so it fits the splash screen's 72dp circle); `values-v31/themes.xml` sets the Android 12+
  splash screen's colours. A legacy PNG alone was shown on a white circle while the app started.
* The session (`getStateInformation`) is saved to `files/kaia/session.kaiastate` on pause and
  restored at start on a background thread (like a host; `KaiaStore.restoring` keeps a pause meanwhile
  from saving over it). Storage: `MANAGE_EXTERNAL_STORAGE`, so
  the library, Files tab and kits use plain paths (Kaia still never writes outside its folder).
* Not on Android: aux outputs, DAW sync (the loop always runs on its own clock), MIDI file drag
  (Share instead), pad on/off (owner's request: it's for e-drum MIDI; `KaiaStore.refreshAll()`
  switches pads saved off by a desktop session back on, `Native.enableAllPads`). The pad grid fills its space (pads up to
  1.5x as tall as wide). Loop tab: top bar (play, BPM, patterns; on phones the patterns get their
  own row) plus a collapsible *Setup* panel (closed by default on phones); the cell canvas paints on
  every drag, so scrolling is `BarNavigator` (page arrows over the labels + an overview strip).
* Tests without a device: `app/src/test/cpp` builds libkaia for Linux (`KAIA_HOST_TEST`: Oboe/AMidi
  stubs, `NativeTest.pump/render`); Robolectric runs `EngineTest`, `GestureTest` (touches on the pads and
  controls) and the Roborazzi screenshot tests against it (android/README.md). Run them after changing the bridge or the UI and look at the
  PNGs. The emulator needs KVM, which the agent sandbox doesn't have.

## Versions, builds and updates

(owner, 2026-12-23) The version is in `CMakeLists.txt` (`project(Kaia VERSION ...)`, each part 255 at
most; hosts get the version only), the build is the `build.yml` run number (never rename the file: that
restarts the count), the channel release, dev or local (`APP_BUILD` / `APP_CHANNEL` at configure and
Gradle time). CI publishes a passing main to the rolling `dev` pre-release and a `v<version>` tag as a
release (`.github/scripts/publish-release.sh`). `Source/Model/UpdateCheck` has the About line and the
rules of the daily update check (off by default in local builds; choices in the shared settings);
`Source/UI/UpdateNotice` fetches `build.json` with `curl` on its own thread, never the audio thread,
and only shows a notice: never download or install. **Android has no update check** (owner: no network
permission); About shows the version line only (`BuildConfig.VERSION_LINE`; the versionCode stays
10,000,000 + run number). Keep Actions artifact names (Yoink follows them). Never create a version tag
or release without asking.

(owner, 2026-12-25) Everything about the update check (on/off, Releases/Dev builds, Check Now
with its answer, Get it) is in the About dialog, not in the settings, in every one of the owner's
desktop apps. Check Now checks at once, whatever the daily limit and the on/off say.

## Plugin identity (don't change casually: hosts key saved projects on these)

Product "Kaia", developer shown in hosts "Lunar Magma" (owner, 2026-12-21; was "Kaia": only a name,
no ID depends on it), manufacturer code `Kaia`, plugin code `Kai1`, VST3/AU bundle id
`io.github.singularity098.kaia`, LV2 URI `https://github.com/singularity098/kaia`, CLAP id
`io.github.singularity098.kaia`. Plugin state root element `KaiaState` (version 1).

## Known gaps / ideas

* XPM drum programs saved by real MPC 2.x/3.x software haven't been tested yet (only synthetic
  files and an MPC 2.1 keygroup template). Envelope time curves and mute/simult targets are the
  least certain mappings.
* Keys mode: the loop doesn't record or play the instrument (patterns hold pad hits only); no
  chord modes, note repeat or per-instrument editing (the instrument keeps its source pad's settings).
* Loop tab: `.mid` grooves import only through My beats (the beats folder), one pattern each; no pattern chaining/song mode, no MIDI-triggered pattern switches, time signature and
  swing shared by all patterns, MIDI out channel fixed at 10. Synced playback was checked with
  synthetic host positions only; dragging MIDI into DAWs (X11 file drag) not yet tried in a host.
* Not implemented: MPC insert effects, LFOs, pitch/filter envelopes, Q-links, warp,
  MPC2000XL decay-switch, per-program output routing, MIDI channel filter.
* Windows/macOS builds are produced by CI but haven't been tried in a host.
* Drum-module maps: only the TD-10 has been tried with real hardware (by the owner).
* Library: several root folders (owner's request, 2026-12-13): `LibraryService::getRoots/setRoots/addRoot/
  removeRoot`, settings `libraryFolders` (one path per line; `libraryFolder` keeps the first, read when
  `libraryFolders` is missing, and `setRoot` replaces them all, as the JNI `setLibraryRoot`
  does); `Library::scan (roots, ...)` walks each (skipping one inside another) into one index, the cache
  stores `<Root path>` children (old caches' `root` attribute still reads). Desktop: *Folders...* (library
  header, Settings) opens a menu: each folder (remove, show) and *Add folder...*. Android: the Library
  menu's *Add library folder…* / *Library folders* dialog and the Files tab's *Add to library folders*
  (JNI `addLibraryRoot`/`removeLibraryRoot`; `libraryStatus` lists `roots`). Packs from all folders are listed together at the top level (presets under a heading above them);
  opening a pack opens its Programs and Samples groups. Program pads are parsed on the message
  thread when expanded. The list starts fully collapsed ("My presets" too; result headings open);
  Expand/Collapse all opens packs (not programs) / closes everything but a pack's group headings.
* Deleting programs from an expansion (owner's request, 2026-12-19; the only write into the library
  besides Android's beats folder): `XpnEditor::makePlan (xpn, programEntries)` parses every program of
  the archive once (`KitLoader::samplesOfArchivePrograms`, one `SampleIndex`, same resolution as loading)
  and lists the programs, their `[Previews]` renders (same name, unless a kept program has it or plays
  it) and the orphans: samples the deleted programs play that no kept program plays. Orphans are only
  offered when every kept program could be read (`unreadable` empty); samples no program used before
  are never touched. `apply` adds macOS `._` companions and folders left empty, then `removeEntries`
  writes `<name>.xpn.kaia-tmp` next to it: kept entries copied raw (local header to the next local header,
  so data descriptors come along; no recompression), central records copied with the new local offset
  (Zip64 extra field updated when the 32-bit field is 0xFFFFFFFF; offsets only shrink), Zip64 end
  records when needed, the comment kept; checked with a fresh `ZipReader` (names, local header
  signatures), then `File::replaceFileIn` (rename). Free space is checked first; refuses copy-protected
  archives, overlapping layouts and leaving the archive empty. Favourites of deleted entries are
  removed; the caller rescans the library. Desktop: `LibraryBrowser::DeletePanel` (overlay over the
  Library: ticked list, shift-click range; then the warning with the orphan toggle, off by default;
  work on `juce::Thread::launch`), opened from the program menu (the selected programs of that pack:
  the tree is multi-select, Ctrl/Shift-click only selects, `mouseUp` skips loading), the pack menu, or
  Delete/Backspace. Android: the ⋮ menus of programs and xpn packs open `DeleteProgramsDialog`
  (`DeleteJob` lives in `LibraryView` and runs on `LibraryView.scope`, so it finishes and rescans even if
  the tab changes); JNI `xpnDeletePlan` / `xpnDeletePrograms` (background thread) / `xpnProgress`;
  library items carry `path` (the entry). `KaiaUiSnapshot` with `KAIA_SNAPSHOT_DELETE=1` writes
  library-delete.png, library-delete-confirm.png and library-rename.png (cancelled, nothing changes).
  Program folders (non-xpn packs) can't be changed this way.
* Renaming a program in an expansion (owner's request, 2026-12-27): `XpnEditor::renameProgram` renames the
  entry, its preview (unless another program has the same name), its `<name>_[ProgramData]/` folder, macOS
  companions and favourites, and `withProgramName` changes the name inside the program by replacing
  that text only (`<ProgramName>`, the JSON's `name`, the 16 characters of an MPC2000XL/3000 `.pgm`); the
  result must parse to the same program or the contents stay as they were. Both this and deleting go
  through `rewriteArchive` (`Changes`: remove, rename, content); changed entries get new headers
  (`rebuildRecord`, Zip64 as needed). `KaiaProcessor::programRenamed` updates the open kit and program list;
  `KitLoader::reloadKit` finds samples whose archive path is gone by file name (`findMovedEntries`), so
  projects and presets survive a moved sample folder. Desktop: `LibraryBrowser::RenamePanel` (program menu, F2);
  Android: `RenameJob` / `RenameProgramDialog`, JNI `xpnRenameProgram`, `programNameProblem`, `programRenamed`.
* Library favourites: star buttons on program and sample rows; keys are
  `program|sample <TAB> pack file <TAB> path in pack`, one per line in `favourites.txt` (re-read
  before every change, so instances don't overwrite each other). The star filter shows them as
  flat Programs/Samples results (combined with the search words).
* Program previews: a sample in a pack folder whose path contains "previews" (`[Previews]/Kit.xpm.wav`
  or `Kit.wav`) belongs to the program of the same name. Row buttons are hit-tested in
  `Item::buttonAt` and act on mouse-up like other clicks, but also on the second click of a
  double-click, so play/stop can be clicked quickly. The stop state lasts while
  `SamplerEngine::getSoundingPreview()` reports the preview's id (set by the audio thread from its
  voice scan, no extra work per sample).
* Header tabs, in this order: Open, Loop, Files, Library, Programs, then `<` `>` (they step Programs).
  The last-MIDI-note display and Stop live in the footer (left).
* Files tab (`FileBrowser`): never indexed or cached on disk. Folders are listed from disk when
  opened (folders first, natural order, hidden files skipped; only audio, programs, presets and
  .xpn shown). The filter walks the whole folder once per showing of the tab on a 1-thread pool
  (cancellable, capped at 300k files), then matches every word against the file name or its
  folder path in memory; at most 1000 results, shown as a tree with every folder open. Samples
  are dragged with the library's `kaiaLibrary: sample` description, so `dropOnPad` handles them.
* Touch: Linux delivers touch as mouse events. JUCE 9's XInput2 multitouch is switched off
  (`JUCE_USE_XINPUT=0`): everything below was tuned on the owner's touchscreen with mouse events,
  and it spares the libxi-dev build dependency; turning it on needs a test on real hardware. Lists
  use `ScrollOnDragMode::all`; the library
  (list and tiles) scrolls with `KineticScroller` instead: drag, fling with friction (shared setting
  `flingStrength` 0..1, Settings slider 0-10), wheel glide, all applied once per frame from a
  `VBlankAttachment` (on Linux the peer repaints right after the VBlank callbacks, so there is no
  beating between an animation timer and the repaint timer). It only starts a drag-and-drop when
  the drag starts sideways (`Item::dragIsVertical`, and never while the press scrolls) and acts on
  single clicks on mouse-up (`pendingClick` -> `Item::clicked()`: open/close containers and
  headings, load programs/presets, play samples/pads) unless the press scrolled or stopped a fling;
  double-click = `activate()` (put on pad). The TreeView's scroll bars are hidden (its viewport
  passes the wheel on), with our own ScrollBar.
* Library tiles: covers are read on a 2-thread pool only for tiles on screen (jobs skip themselves
  when scrolled past), kept downscaled (<= 512 px, at most 160 covers) and each tile is drawn once
  into an image at the screen scale. View mode and columns: settings `libraryView`, `libraryColumns`.
  `KaiaUiSnapshot` writes library-tiles.png; `KAIA_SNAPSHOT_BENCH=1` prints the list's paint time.

## Lunar Magma, About and the license

- Lunar Magma is the name the owner publishes this software under (owner, 2026-12-21). The About dialog shows its logo in the theme's highlight: on the desktop from the end of Settings (`Source/UI/AboutPanel`, over the settings), on Android from Settings → About (`ui/LunarMagma.kt`). The README uses `Resources/Logo/lunar-magma/`, which the release archive ships too. Everything about the app (version, credits, paths, disclaimers) is in the dialog: Settings has only the button, no About section around it (owner, 2026-12-21).
- Kaia's own code is MIT (`LICENSE`), but the built plugin and app as a whole are under the AGPL 3 (`licenses/AGPL-3.0.txt`, shipped in every package) because of JUCE. Keep saying so in the README and the About dialogs, and don't promise MIT for the binaries (a commercial JUCE license would change that).
