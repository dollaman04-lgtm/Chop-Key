# ChopKey

Sample a record, stretch it to your tempo, split it into stems, chop it, and play the chops
on 128 colour pads, on 16 MPC-style pads (banks A–H) and on the keys.

![ChopKey](docs/chopkey_ui.png)

## Download

Get the latest version from the **[Releases page](https://github.com/dollaman04-lgtm/Chop-Key/releases)**:

| File | What it is |
|---|---|
| **ChopKey-x.x.x.dmg** | Mac installer (Apple Silicon and Intel, macOS 11+). Installs the **AU** (Logic, GarageBand), **VST3** (MPC software, Ableton, FL Studio, Studio One...), **CLAP** (Bitwig, Reaper, FL Studio) and the **standalone app**. |
| **ChopKey-x.x.x.pkg** | The same installer without the disk image. |
| **chopkey-x.x.x-mpc.zip** | **ChopKey for MPC standalone** (Key 37, Key 61, Live, Live II, Live III, One, X, XL, Force). Unzip it into a `VST2 Plugins` folder on a USB stick or SD card. See [mpc/ChopKey/README.md](mpc/ChopKey/README.md). |

Every push to `main` builds both in GitHub Actions and updates the release named after the
version in `CMakeLists.txt` (`project(ChopKey VERSION 1.0.1 ...)`). Raise that number to start a new release.

**About VST2:** current Macs and DAWs use AU, VST3 and CLAP, and Steinberg no longer licenses
the VST2 SDK. So the desktop ChopKey ships as AU + VST3 + CLAP, which together cover every
current DAW.

## Chopping (live, like an MPC or Serato)

1. Drag a sample (or a record you sampled) onto ChopKey. It loads **unchopped** and the pads are empty.
2. Press **PLAY** - or just hit any pad or key, which starts it.
3. While it plays, hit **empty** pads or keys. Each hit drops a chop right where the playhead is and puts it on that pad.
4. Hit the pad again and it plays that chop. Don't want to tap? Press **AUTO CHOP**.

Pads, the 128 colour grid, the piano and your controller all share one map:
pad **A01 = C1 (MIDI note 36)**, A02 = 37 ... A16 = 51, **B01 = 52**, and so on.
So a MIDI keyboard, MPC Live III or MPC Key 37 (pads in bank A sending notes 36-51) chops and plays the same pads.
Change the starting note with **Pad A01 Note** in the settings (gear). Right-click a pad to clear it, drag pads to move them.

## What's on the screen

**Top bar**
- **Play / Record / STOP / LOAD.** Play runs the whole sample at the current tempo and key.
  REC waits for the input to pass the **Threshold**, then records. STOP ends recording and
  cuts off anything playing.
- **SAMPLE BPM** is detected automatically. Double-click it to type the right tempo, or use
  **x2** / **1/2** if it picked double or half time.
- **TIME STRETCH** changes the tempo without changing the pitch (e.g. -25% = slower). The
  tempo you'll hear is shown next to it, and you can double-click that number to type a tempo.
  **SYNC** follows the DAW / MPC tempo.
- **KEY SHIFT** changes the key in semitones without changing the tempo.
- **EXPORT** saves every chop as a WAV at the current tempo and key.
- **The squares on the right** show or hide parts of the window: the 128 chop pads, the MPC
  pads, the piano, and a panel with more controls.

**Second row:** Level, Filter (left = low-pass, right = high-pass, double-click to reset),
Attack, Release, Reverse, One Shot, Loop, Mono, and the stem controls (see below).

**Waveform:** coloured by sound. Red/magenta is bass, orange/yellow is mids, green/blue is
highs. Each chop gets the colour of its sound, and the pads use the same colours.
- Click a chop to hear it.
- Drag a line to move a cut, double-click to add one, right-click a line to remove it.
- Scroll to zoom. Click or drag the strip on top to move around.

**Chop bar**
- **KEYS PLAY** sets how the keyboard and pads play the chops:
  - **Slice:** one chop per key from **First Key**.
  - **Zones:** each chop on its own group of keys, pitched up across the group.
  - **Chromatic:** the selected chop across all keys.
  - **MPC Pads:** notes C1–D#2 (36–51) play the 16 pads of the selected bank, like an MPC.
- **CHOP BY:** Hits (finds the attacks) or Grid (equal pieces). Set **CHOPS** (up to 128)
  and **SENSITIVITY**, then press **CHOP**.

**128 chop pads:** click to play. **Drag a chop onto any MPC pad** to put it there.

**MPC pads:** 16 pads × banks **A–H** = 128 pads, with pad 1 bottom-left like on the MPC.
- Drop chops on them, or drag a pad onto another pad to swap them.
- Right-click a pad to clear it.
- **FILL** puts chops 1, 2, 3... on A01 onward. **CLEAR** empties all pads.
- A new sample fills the pads automatically.

**More controls (gear):** Decay, Sustain, Resonance, Tune, Fine, Velocity, Bend, Threshold,
First Key, Keys/Chop, Root Key, Pad 1 Note, Chop Tune (retunes just the selected chop), and Monitor.

## Build it on your Mac

1. Unzip this folder, e.g. to `~/Music/ChopKey`.
2. In Terminal: `cd ~/Music/ChopKey && ./build_mac.sh`

That installs Apple's command line tools and CMake if needed, builds, and installs:
- `ChopKey.component` (AU, for Logic)
- `ChopKey.vst3` (for the MPC desktop software and other DAWs)
- `ChopKey.app` (standalone)

## Turn on stem separation (one time)

In Terminal: `cd ~/Music/ChopKey && ./install_stems.sh`

This sets up Demucs, an open-source AI stem splitter, in its own private folder
(`~/Library/Application Support/ChopKey`). It downloads about 2 GB the first time.

After that, press **SPLIT STEMS** in ChopKey. A 3-minute song takes about 1–3 minutes on an
Apple Silicon Mac. When it's done, the **VOX / DRUMS / BASS / MELODY** buttons mute or bring
back each part. Chops, pads, tempo and key all follow what's left. Stems are cached, so a
project that already has them opens with them ready.

## Give ChopKey to someone else

On your Mac, in Terminal: `cd ~/Music/ChopKey && ./make_installer.sh`

That builds ChopKey if needed and makes **`dist/ChopKey-1.0.1.dmg`**. Send that one file.
Inside it are **ChopKey Installer.pkg** and **Read Me First.txt**. The other person
double-clicks the installer and gets:

- the Audio Unit in `/Library/Audio/Plug-Ins/Components` (Logic, GarageBand)
- the VST3 in `/Library/Audio/Plug-Ins/VST3` (MPC software, Ableton, FL Studio...)
- **Applications → ChopKey**: the standalone app, **Set Up Stems** (double-click for stem
  separation), **Uninstall ChopKey**, and the manual

They can untick any of the three parts in the installer. It runs on Apple Silicon and Intel
Macs with macOS 11 or newer, and they don't need Claude, Xcode or anything else.

**The "unidentified developer" warning:** without an Apple developer certificate, macOS
blocks the installer the first time. Read Me First.txt walks them through it: System Settings →
Privacy & Security → **Open Anyway**. To get rid of the warning completely, join the
Apple Developer Program ($99/year), then run:

```
export DEV_ID_APP="Developer ID Application: Your Name (TEAMID)"
export DEV_ID_INSTALLER="Developer ID Installer: Your Name (TEAMID)"
xcrun notarytool store-credentials chopkey-notary   # one time: Apple ID + app-specific password
export NOTARY_PROFILE=chopkey-notary
./make_installer.sh
```

The script signs everything, sends it to Apple for notarization, and the installer then opens
on any Mac with no warning.

## Using it with the MPC Key 37

- **Sample a record:** plug the Key 37 into the Mac over USB and connect the turntable or
  mixer to the Key 37's inputs. In the standalone app, choose the Key 37 under
  **Options → Audio/MIDI Settings**, then press **REC**.
- **MPC desktop software:** scan `~/Library/Audio/Plug-Ins/VST3` under Preferences → Plugins
  and load ChopKey on a plugin track. Set **KEYS PLAY** to **MPC Pads** so the Key 37's 16
  pads play the bank you pick (A–H) in ChopKey. Or leave it on **Slice** and play the chops
  from the keys.
- **Logic:** load it on a Software Instrument track. To record into it, pick the record's
  track in the plugin's **Side Chain** menu.
- **On the Key 37 with no computer:** Akai doesn't let outside plugins run on the hardware.
  ChopKey is plain C++, so it could be built for the Key 37's Linux system if that ever opens up.

## Notes

- Tempo and key changes are rendered in the background with Rubber Band, the same
  time-stretch engine used in many pro apps. A long sample takes a few seconds, and the
  progress shows top-right.
- Internally the on-screen pads use MIDI channel 16 and the Play button uses channel 15.
  Play ChopKey from channels 1–14.
- Licences: JUCE (AGPLv3 / commercial), Rubber Band (GPL / commercial), Demucs (MIT).
  Fine for personal use. Selling the plugin would need commercial licences for JUCE and
  Rubber Band.

## Project layout

```
Source/TimeStretch.*      tempo / key change (Rubber Band)
Source/StemSeparator.*    stem separation (runs Demucs), stem cache
Source/Chopper.*          hit detection, grid chops, BPM detection
Source/SamplerEngine.*    voices: pitch, envelope, filter, one-shot/loop/reverse/mono
Source/PluginProcessor.*  recording, chops, pads, tempo, stems, save/load, export
Source/SampleAnalysis.*   frequency colours for the waveform and pads
Source/WaveformView.*     overview + zoomable waveform
Source/PadGrids.*         128 chop pads, MPC pads with banks A-H, drag and drop
Source/PluginEditor.*     the window
Tests/RenderTest.cpp      offline tests (cmake -DCHOPKEY_BUILD_TESTS=ON)
```
