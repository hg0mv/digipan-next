# Changelog

## Unreleased
- **Band** button (title strip): a dropdown with the usual BPSK31 USB dial frequencies (IARU Region 1), 160 m to 6 m. With CAT the radio is tuned; without CAT the frequency only goes to the log and the PSK Reporter dial field. The radio's mode is never changed, and there is no band change while transmitting. Without CAT, tune the radio right away: stations heard before you do are reported with the new frequency.

## 0.7
- **Phase scope**: points far from the circle no longer appear outside its frame, on the waterfall.
- **Map** of the stations that heard you (**Map** button in the PSK Reporter window): the program's own offline map, azimuthal around your locator with distance rings, or a world map; one dot per receiver coloured by SNR, details on hover, wheel zoom and drag. Map data: Natural Earth (public domain).
- **Auto RX** no longer opens channels on plain noise when the receiver filter is narrower than 500-3000 Hz: a candidate must also stand out from the noise within 250 Hz around it.
- **TX level** button (title strip): sets the transmit audio level so that the radio's ALC does not act. **Automatic** (needs CAT) raises a steady tone step by step while it reads ALC, power and SWR; **Manual** is a slider with the same meters. Range -40 .. +6 dB, 0 dB = the earlier fixed level; config `txlevel`.
- The **Lookup** window appears at once when it is opened from the log bar.
- **Interface size**: the **Size** button in the title strip switches between 100 % and 150 % (larger font, buttons and waterfall); the default is 150 % on a screen of at least 1400x1000. Config `uiscale`.
- No compiler warnings on the Linux and Windows builds; removed the unused spectrum view code.
- Windows: fixed a link error with the MinGW-w64 of Ubuntu 24.04.

## 0.6
- **SNAP** button: saves the waterfall picture as a BMP file (`digipan_snap_<date>_<time>.bmp`) in your home folder.
- The whole main window is now drawn off-screen and copied in one step, so full redraws (e.g. after pressing a macro button) no longer flicker.
- Separate TX audio output. The *Audio input* menu has two columns: **INPUT (RX)** and **OUTPUT (TX)**. The first output row, **Same as input**, is the default and works as before; any playback device can be chosen instead (config `audio_out`, empty = same as input). A chosen output is shown under the button as "TX out: …"; if it is unplugged the menu shows "Not found: …" and TX does not start (the radio is not keyed without audio).
- Linux: the sound card lists are built per device and direction (`plughw:N,D` with the card name), so playback-only devices such as HDMI are not offered as input.
- The *Refresh* button reads the sound card lists again (e.g. a USB interface plugged in after start).
- Radio window: **PTT** (VOX / CAT / RTS / DTR) and **CAT** (Off / On) are separate settings, as in FreeDV:
  - PTT = CAT: rigctld `T 1` / `T 0` (needs CAT On).
  - PTT = RTS or DTR with CAT On: rigctld gets `-P RTS|DTR`; Hamlib switches that line on the CAT port.
  - PTT = RTS or DTR with CAT Off: the program opens the serial port itself and switches the line (+V while transmitting). The line is pulled low right after opening and on close/exit.
  - PTT = VOX with CAT On: CAT only reads the frequency.
  - Config `ptt` (0 VOX, 1 CAT, 2 RTS, 3 DTR); an older config with `cat=1` becomes PTT = CAT.
- **Baud: Default** (`baud=0`, the default for new setups): no `-s` is passed, Hamlib uses the rig's own maximum rate. A saved baud rate is kept and must match the rig's CAT RATE menu.
- **Keep on: DTR +V / RTS +V** (config `force_dtr`, `force_rts`) for CAT interfaces powered from DTR/RTS: rigctld gets `-C dtr_state=ON` / `rts_state=ON`, or the program raises the line itself when it keys the port without CAT. The PTT line can never be kept on.
- **Apply** and the new **Test PTT (1 s)** button run in the background: a radio that does not answer no longer freezes the window. TX waits until Apply has finished.
- New look ("front panel" theme): warm graphite panels with an amber accent instead of the generic blue. The tuning frequency is shown on an amber seven-segment display, like a transceiver's VFO, and a small amber pointer marks it on the frequency scale. On/off keys (Auto RX, AFC, Auto TX, Radio, PSK Reporter, Keep on DTR/RTS, Upload spots, Auto lookup) have a lamp that lights green when on; the header shows mode and RX/TX as status lamps. Waterfall time marks are short ticks on the edges instead of lines across the signals; macro keys show the F-number in amber; dialogs have a title strip; selected list rows are marked in amber. No change in layout or behaviour: every button is where it was.

## 0.5
- Click a callsign in the received text: it fills the *Call* field of the log bar.
- Callsign lookup in the HamQTH callbook (API v2): fills *Name* and *QTH*, shows country and distance. Login or API key in a settings window (right-click *Lookup*). The password goes to curl through a private temporary file, never on a command line; the config file is `chmod 600` on Linux.
- Phase scope (symbol decision points of the active BPSK31 channel) with an AFC offset bar in the corner of the waterfall.
- New, more colourful waterfall colour map and a *Colors* button with three maps (Vivid, Classic, Heat); the choice is saved.
- Small redesign: gradient accent line in the header, version tag.
- All input fields (Radio, Macros, PSK Reporter, Lookup windows and the log bar) are real text fields: Left/Right, Home/End, Delete, Backspace at the cursor, click to place the cursor.
- The Radio, Macros, Log list and Lookup windows repaint only their own rectangle (buffered, no flicker); the waterfall is no longer redrawn on every key press.
- Windows: Home, End and Delete keys; the Windows exe now includes the lookup module.
- Removed the unused menu text from the header. ADIF `PROGRAMVERSION` and the window title show the real version.

## 0.2 (test release)
- First public test release: BPSK31 and PskDX, CAT PTT through Hamlib, macros, ADIF log, PSK Reporter, Windows port.
