# UR-C mixer control protocol and parameter mappings

Maintainer notes for urcontrol-qt. Everything here was observed on a
**Steinberg UR22C** (USB `0499:172f`) under Linux on 2026-12-01 unless marked
otherwise. "Library" means the `third-party/urcontrol-c` parameter catalog.
Treat any statement marked *unverified* as a hypothesis.

## 1. Transport

| Item | Finding |
|---|---|
| ALSA device | One rawmidi device with two subdevices: `hw:N,0,0` = **"MIDI 1"**, the 5-pin DIN port; `hw:N,0,1` = **"MIDI 2"**, the internal DSP mixer control port. |
| Wrong port | Queries sent to MIDI 1 go out the DIN MIDI OUT jack. Nothing answers, and every read times out. This was the cause of the "Unable to read … error -4" storm on first connect. The GUI now verifies the port before reading or writing anything. |
| Exclusive access | Raw MIDI subdevices are exclusive. PipeWire's ALSA MIDI bridge holds both ports while it runs, and only PipeWire can drop its own subscription, so stop PipeWire, or disable its MIDI bridge, while the mixer is in use. `snd_rawmidi_open` then fails with EBUSY ("ALSA raw MIDI error"). |
| Active Sensing | The device sends `0xFE` about every 200 ms on an open port. The receiver ignores realtime bytes (`>= 0xF8`). |
| Latency | A query is answered in under 1 ms after the first one, which takes about 4 ms. The CLI's ~55 ms per call is process start-up. |
| Settings file gotcha | In the QSettings INI file `~/.config/urcontrol-qt/lasts`, `Port=hw:5,0,1` must be quoted (`Port="hw:5,0,1"`). Unquoted, the commas make it a string list and the saved port is silently ignored. The app writes it quoted, so only hand-edited files hit this. |

## 2. Message format (Yamaha SysEx)

Common header bytes: `F0 43 <dd> 3E 14 …` (`43` = Yamaha; `3E 14` = UR-C model/group bytes).

| Message | Bytes | Len |
|---|---|---|
| Change (host→device, and device→host on front-panel changes) | `F0 43 10 3E 14 01 01 00 pH pL 00 00 cc v4 v3 v2 v1 v0 F7` | 19 |
| Query (host→device) | `F0 43 30 3E 14 01 04 02 00 pH pL 00 00 cc F7` | 15 |
| Reply (device→host) | `F0 43 10 3E 14 01 04 02 00 pH pL 00 00 cc v4 v3 v2 v1 v0 F7` | 20 |
| Keepalive | `F0 43 10 3E 14 00 04 02 F7` | 9 |
| Meters on / off | `F0 43 30 3E 14 02 03 32 7F F7` / `… 32 00 F7` | 10 |
| Meter frame | `F0 43 10 3E 14 02 03 …` | 364 |

* `pH pL`: parameter ID as two 7-bit bytes, `id = pH*128 + pL` (0..16383).
* `cc`: zero-based channel (input / DSP slot), 0..5.
* `v4..v0`: signed 32-bit two's-complement value in five 7-bit digits, most significant first. `v4` carries only the top 4 bits.
  Example: 2400 → `00 00 00 12 60`; -16 → `0F 7F 7F 7F 70`.
* The second header byte is `30` for host requests (query, meters) and `10` for data (change, reply, keepalive).
* The device does **not** acknowledge a Change. Confirm with a Query.
* Meter streaming stops by itself about 3 s after the last keepalive. A crashed client therefore doesn't leave the device streaming, and a leftover stream doesn't disturb query replies.
* Captured examples are in `tests/tst_protocol.cpp`.

### 2.1 Additional messages seen from dspMixFx (macOS capture, 2026-12-02)
Captured from dspMixFx_UR-C talking to the UR22C (see section 8 for the method). Meanings are *unverified* unless the effect was observed.

| Message | Bytes | Notes |
|---|---|---|
| Direct read (host→device) | `F0 43 30 3E 14 01 01 00 pH pL 00 00 cc F7` (14) | Same address block as Change. The device answers in Change format (19 bytes). dspMixFx uses it only at startup (IDs 184 ch0–5, 185–189 ch0). |
| Bulk dump request | `F0 43 20 3E 14 01 01 00 00 00 00 03 F7` | Sent at startup. The device answers with about 5 KB split over several USB packets, starting `F0 43 00 3E 2E 67 14 01 01 00 00 00 00 03` followed by the name `F_All` in 8→7-bit packed form. `2E 67` is probably a byte count. |
| Unknown status query | `F0 43 30 3E 14 00 03 F7` | Reply: `F0 43 10 3E 14 00 03 00 02 09 09 00 01 39 00 01 31 00 02 11 11 F7`. |
| Firmware version | `F0 43 30 3E 14 00 70 02 F7` | Reply carries ASCII `BOOT V1.00` and `MAIN V3.20`. |
| Scene write (host→device) | `F0 43 00 3E 2D 7F 14 01 01 00 00 00 00 01 …` (~6 KB) | Name `F_CurrentScene`, followed by `F0 43 20 3E 14 01 02 02 00 00 00 00 01 F7` and `F0 43 30 3E 14 03 02 01 00 00 01 F7`. The device echoes the scene back (`F0 43 00 3E 2E 08 14 01 02 02 …`) and replies `F0 43 10 3E 14 03 02 01 00 00 01 F7`. Seen once, while REV-X was being edited; what triggered it is unknown (possibly the Store button). |
| ID 189 | Change to `0` on exit | At startup dspMixFx read 189 = 2; on quit it writes 189 ch0 = 0 and reads it back. It is the only write on quit; no scene is saved. Not in the urcontrol-c catalog; urcontrol-qt never touches it. Meaning unknown. |

dspMixFx sends one Change per UI step (a knob sweep is a run of single-step writes), and confirms every Change with the `01 04 02` Query, as urcontrol-qt does. On a ReverbType change it writes only ID 65 and reads back only ID 65; it does not re-query 66–76, so it presumably knows the presets itself.

## 3. Parameter behaviour

### Ranges and clamping
The REV-X ranges were measured by writing min, max, max+1 and min-1 and reading back (`tests/tst_protocol.cpp: catalogRangesMatchDevice`):

| ID | Name | Range | Unit / resolution |
|---|---|---|---|
| 65 | ReverbType | 0..3 | 0 Hall, 1 Room, 2 Plate, 3 **Delay** (accepted by the UR22C) |
| 66 | ReverbTime | 0..69 | 70-step table, seconds depend on type **and** RoomSize (see 4.2) |
| 67 | Diffusion | 0..10 | integer |
| 68 | InitialDelay | 0..127 | library labels: 0 = 0.1 ms, 2 = 3.2 ms, 127 = 200 ms (*unverified*) |
| 69 | HPF | 0..52 | library labels: 0 = 20 Hz … 52 = 8 kHz (*unverified*) |
| 70 | LPF | 34..60 | library labels: 34 = 1 kHz … 60 = 20 kHz (*unverified*) |
| 71 | RoomSize | 0..31 | integer |
| 72 | HiRatio | 1..10 | ×0.1 (library, *unverified*) |
| 73 | LowRatio | 1..14 | ×0.1 (library, *unverified*) |
| 74 | Decay | 0..63 | integer |
| 76 | LowFreq | 1..59 | library labels: 1 = 22 Hz, 32 = 800 Hz, 59 = 18 kHz (*unverified*) |
| 259 | Delay DelayTime | 1..13000 | library: ×0.1 ms |
| 260 | Delay HighRatio | 1..10 | ×0.1 (library) |
| 261 | Delay Feedback | 64..127 | library labels: 64 = 0, 127 = 63 |

**Confirmed against dspMixFx (2026-12-02):** sweeping every REV-X control to both ends in dspMixFx produced exactly these IDs and ranges, all on channel 0, for Hall, Room, Plate and Delay. dspMixFx never wrote ID 75 or ID 258 (Delay Stereo).

**Out-of-range writes are clamped** to the nearest limit, not rejected. Because the device never NAKs, the GUI must range-check before writing.

### Type switching loads presets
Writing ReverbType makes the device load that type's preset into the **shared** IDs 66–76. Hall, Room and Plate use the same IDs, and any custom TIME etc. is replaced. After a type change the GUI must re-read 66–76. Presets as loaded by the UR22C:

| | Time | InitDly | Decay | RoomSize | Diffusion | HPF | LPF | HiRatio | LowRatio | LowFreq |
|---|---|---|---|---|---|---|---|---|---|---|
| Hall | 23 | 2 | 27 | 29 | 10 | 4 | 50 | 8 | 12 | 32 |
| Room | 6 | 2 | 15 | 15 | 8 | 6 | 47 | **7** | **11** | 32 |
| Plate | 21 | 2 | 5 | 18 | 8 | 12 | 52 | 9 | 10 | 32 |

Delay (IDs 258 Stereo, 259 DelayTime 1..13000, 260 HighRatio, 261 Feedback) read 0 / 2400 / 8 / **79**.

Catalog discrepancies (urcontrol-c): Room HiRatio/LowRatio defaults are listed as 8/12, and Delay Feedback as 80. The tests mark these as expected failures.

### Shared DSP slots
The Ducker (`PCFX3*`) uses two shared DSP slots for three sources. The device does not report which source was assigned first. The GUI used to reset all three on every connect, which was an unrequested write. It now writes nothing on connect and marks the mapping uncertain if any ducker is active (see section 5).

## 4. Value conversions

Source data are pairs of (dspMixFx display, raw value read on Linux) for the **same hardware state**. The unit was moved straight from the Mac to Linux, and unchanged values were cross-checked across sessions. REV-X conversions are implemented in `paramconvert.cpp` and tested in `tests/tst_paramconvert.cpp`. Volume and pan calibration findings are retained here for future implementation.

### 4.1 Volume table "V" (faders, REV-X sends, REV-X return), raw 0..127

| raw | dspMixFx | source |
|---|---|---|
| 47 | -18.00 dB | Input 2 send |
| 59 | -12.00 dB | REV-X return |
| 79 | -6.00 dB | Input 1 send |
| 80 | -5.75 dB | Voice fader |
| 88 | -3.75 dB | Music fader |
| 103 | 0.00 dB | unity (library anchor) |

**Not linear.** A straight line through 79 and 103 predicts -14 dB at 47, but dspMixFx shows -18 dB. Candidate model (not implemented in the GUI):

| raw | dB | status |
|---|---|---|
| 63..127 | -10 + 0.25·(raw-63) → 103 = 0, 127 = +6 | **inferred**: pinned by 79/80/88/103 |
| 43..63 | -20 + 0.5·(raw-43) | **inferred** for 47..63: pinned by 47/59. 63 is the only integer break point consistent with both slopes |
| 13..43 | -50 + 1·(raw-13) | *unverified* |
| 1..13 | -74 + 2·(raw-1) | *unverified* (chosen to meet library anchor 1 = -74 dB) |
| 0 | -inf | library |

The volume conversion is not implemented in the GUI. The lower range still requires calibration.

### 4.2 REV-X TIME
Yamaha's REV-X displays reverb time as a function of type **and room size**, as consoles of the same family document. Verified points so far are (type, RoomSize, raw → seconds):

| type | RoomSize | raw | seconds |
|---|---|---|---|
| Room | 15 | 6 | 0.780 |
| Room | 15 | 11 | 1.21 |

All other combinations display as `step N`. The library's per-type labels (for example "0:0.289; 23:2.51; 40:4.15; 69:29.0") don't say which room size they apply to, and some carry wrong units ("0.103ms"), so they aren't used.

## 5. GUI rules (do not regress)
1. **Connect verifies the port first.** It sends one query and requires a reply within 500 ms; otherwise it closes without writing.
2. **Connecting never writes.** All startup traffic is queries. A failed initial read locks the mixer until reconnect, so a control showing an unread default can't overwrite hardware state.
3. **Read-back never writes.** Every value applied from the device goes through `QSignalBlocker`; writes come only from user interaction, and not while the initial read runs (`reader` guard).
4. **Range-check before writing**, because the device clamps silently.
5. After a REV-X type change, re-query IDs 66–76.
6. Delay Stereo (ID 258) is display-only. dspMixFx never writes it on the UR22C (see 2.1).

## 6. Tools and known tool bugs
* `urcontrol-cli --set-id ID VALUE` **always writes 0** (urcontrol-c `urcontrol_cli.c`: the value is parsed only when a named parameter is known). Use `--set-parameter` with `-u UNIT`. Reported upstream.
* For protocol debugging, `strace -f -e trace=read,write` on the GUI shows the raw MIDI bytes. `/proc/asound/cardN/midi0` shows which subdevice (and PID) owns each port.
* To see what dspMixFx sends, capture it on macOS (section 8).

## 7. Open calibration list

Do these in dspMixFx (macOS) with the **guitar unplugged and monitors down**. Then move the UR22C to Linux and read the raw values. One session can calibrate many controls at once because each fader or knob is an independent parameter.

**Session A (volume table, one Mix 1 setup).** Set each control near the target, record the exact displayed value, and leave it there:
- Input 1 fader ≈ -20 dB
- Input 2 fader ≈ -24 dB
- Music fader ≈ -30 dB
- Voice fader ≈ -40 dB
- REV-X return ≈ -50 dB
- Input 1 SEND ≈ -60 dB
- Input 2 SEND: the lowest value above -inf
- In the **Mix 3** tab: Input 1 fader ≈ -36, Input 2 ≈ -46, Music ≈ -56, Voice ≈ -66, REV-X return ≈ +6 dB (maximum)

**Session B (editor values, three screenshots).** For each type Hall → Room → Plate:
- select the type
- open the REV-X pencil editor
- screenshot it

The raw values are the presets above, so no Linux read is needed. dspMixFx's type menu does offer **Delay** (confirmed 2026-12-02). Still to record: what the TIME knob shows for it.

**Session C (TIME table).** Screen-record dspMixFx while stepping REV-X TIME from minimum to maximum one step at a time (arrow key or scroll wheel). Do this for Room at RoomSize 15 first, then Hall (29) and Plate (18). Frames are mapped to raw 0..69 by order, and the final value is read back on Linux to confirm alignment. Then repeat a few TIME steps at RoomSize 5 and 25 to measure how room size scales the time.

**Session D (pan).** Set the Music pan fully left and record the label.

Afterwards restore your previous settings (keep a read-back of IDs 65–76 and the sends/returns before starting).

## 8. Capturing dspMixFx traffic on macOS

dspMixFx_UR-C does not talk to the mixer port through a visible CoreMIDI device. It loads Yamaha's `YamahaSteinbergUSBBulk.bundle` (inside `/Library/Extensions/YamahaSteinbergUSBAudio.kext/Contents/PlugIns/`) into its own process. That bundle sends with `MIDISend` and receives through a `MIDIInputPortCreate` callback on a hidden endpoint. Wireshark USB capture, MIDI monitors and hooking IOKit calls don't show the SysEx.

What works (no root, no SIP or Developer Mode changes; the installed app is untouched):
1. Copy `/Applications/dspMixFx_UR-C.app` and re-sign the copy ad hoc (`codesign --force --deep -s -`). This removes the hardened runtime, so `DYLD_INSERT_LIBRARIES` is honoured.
2. Build a small dylib that interposes `MIDISend` and `MIDIInputPortCreate` (wrapping the read proc) with `__DATA,__interpose`, and logs every packet with a timestamp and direction. Drop pure realtime packets (`0xFE`).
3. Quit the real dspMixFx and start the copy with `open -n --env DYLD_INSERT_LIBRARIES=<dylib> <copy>.app`.

Every byte to and from the device passes through those two calls, so the log is complete. Meter frames (`F0 43 10 3E 14 02 03`) and keepalives dominate it and should be filtered out before reading.
