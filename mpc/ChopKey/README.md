# ChopKey for MPC

ChopKey running right on your MPC, with no computer needed. It chops WAV samples
automatically and plays the chops from the pads and keys.

Works on MPC OS **3.10.1 or newer**:
- 32-bit MPCs: Key 37, Key 61, Live, Live II, One, One+, X, Force
- 64-bit MPCs: Live III, XL

## Install

1. Update your MPC to **MPC OS 3.10.1 or newer**.
2. On the MPC, open **Preferences → Enhancements (Beta)** and turn on **Enable Enhancements**
   and **External Plugin Support**.
3. On a USB stick or SD card (or the MPC's internal drive), make a folder named exactly
   `VST2 Plugins` at the top level.
4. Copy the whole **`JR Audio - VST - ChopKey`** folder into `VST2 Plugins`. Don't put it in
   another folder inside there; the MPC only looks one level deep.
5. Plug the drive into the MPC. ChopKey shows up in the plugin browser under **External Plugins**.
   Load it as a plugin program.

## Your own samples

Put your WAV files in **`JR Audio - VST - ChopKey/Content/Samples/`**, then reload the plugin.
Every WAV there appears in the **Sample** menu, sorted by name. Two demo loops come with it,
and you can delete them.

- Any WAV works: 16/24/32-bit or float, mono or stereo, any sample rate.
- Each file can be up to 90 seconds, and up to about 4 minutes in total. Each copy of the plugin
  loads its own samples, so shorter files save memory on the MPC.
- A project remembers which sample it used by its file name.

## Controls

**CHOP page**

| Column | Controls |
|---|---|
| 1 | **Sample** (pick a WAV), **Chop By** (Hits = at each attack, Grid = equal pieces), **Chops** (up to 64), **Sensitivity** (higher = more, quieter hits) |
| 2 | **Key Mode** (Slice = one chop per pad or key, Chromatic = one chop across all keys), **Pad Map**, **First Note**, **Chop** (which chop Chromatic plays) |
| 3 | **Root Note** (Chromatic's original pitch), **Tune**, **Fine**, **Velocity** |
| 4 | **Volume**, **One Shot** (plays to the end, pad style), **Reverse**, **Mono** (a new hit cuts the last one) |

**SOUND page:** Attack, Decay, Sustain, Release, **Filter** (left = low-pass, right = high-pass,
center = off), Resonance, Loop.

**Pad Map:** on **Keys**, chop 1 is on First Note (C1 by default) and each note up plays the next
chop. That covers the keyboard and pads that send consecutive notes. If your pads play the
chops out of order, switch to **MPC Pads**: then pads A01–A16 (classic MPC pad notes) play
chops 1–16.

**Programs:** Init, MPC Pad Notes, Chop On Keys, Dusty Lo-Fi, Reverse Hits, Grid 32. Picking
a program also sets Sample back to the first file.

## What's different from the desktop ChopKey

The MPC only lets plugins do certain things, so this version leaves out:
- **Recording:** MPC instrument plugins get no audio input. Sample on the MPC, export the WAV,
  and drop it in `Content/Samples`.
- **Tempo stretch, key shift and stem separation:** too heavy for the MPC's processor.
- **The 128 colour pads, waveform and drag-and-drop:** the MPC draws plugin screens itself from
  knobs and switches. Your MPC's own 16 pads and Q-Link knobs play and control ChopKey instead.

CPU use is low: a few percent per instance on 32-bit MPCs.

Built with Akai's MPC Plugin SDK (MIT licence).
