# Feedback and test checklist

Please report: Linux distro + version, rig type, sound card/interface (e.g. Digirig, SignaLink), mode.

## Basics (BPSK31)
- [ ] Builds and starts; the audio input can be selected
- [ ] Receive: text is decoded, AFC follows the station, multiple channels (Add ch) work
- [ ] Radio dialog: your rig type is listed, the CAT frequency can be read
- [ ] Transmit: PTT on/off works, TX switches off at the end of the text (Auto TX), Esc stops, PTT NEVER sticks on
- [ ] Audio level: ALC does not move, the signal is clean on another receiver/waterfall
- [ ] **TX level**, first into a dummy load: Manual moves the radio's ALC and power; Automatic finds a level where the ALC meter on the radio stays still; Apply keeps it after a restart
- [ ] **TX level** safety: Esc and Stop end the tone, PTT is released; closing the window during the tone releases PTT
- [ ] Macros (F1–F8), clear buttons, ADIF log imports into your logging program (are frequency, mode, band correct?)
- [ ] **Band** menu on a real radio: each band tunes the radio; a band the radio does not have gives a message; the log shows the right MHz; without CAT the message asks you to tune by hand

## PskDX (only between two DigiPan Next stations)
- [ ] Mode → PskDX; the other side is in the same mode on the same audio frequency (locks within ±12 Hz)
- [ ] Transmit: TX button, text, Enter; does the other side decode it? What SNR (dB) is shown?
- [ ] Weak signal: at what SNR do PskDX and PskDX-deep still decode? Compare with BPSK31 over the same path.
- [ ] Frequency of bad frames `[?]`; false locks on noise (output must stay empty)

## Known limitations
On Esc a PskDX transmission stops abruptly; no automatic channel search for PskDX; clock offset beyond ±100 ppm is untested; only 8 kHz audio devices (use plughw:).

## PSK Reporter
- [ ] Locator entered, Upload spots: ON; for the first test enable `pskrtest=1` in the config
- [ ] After a few minutes, do your reports appear on the analysis page (https://pskreporter.info/cgi-bin/psk-analysis.pl)? Correct callsign, frequency (dial + audio frequency), SNR?
- [ ] In live operation (pskrtest=0) do you show up as a receiver on the pskreporter.info map?
- [ ] Who heard me: does the list appear, are the distances realistic?
- [ ] Who heard me → Map: are the dots in the right place? Zoom, drag, world map, Esc; on Windows too
- [ ] Wrong callsigns (caused by badly decoded text)? Tell us what they looked like.


## Windows checklist
- [ ] `digipan.exe` starts (SmartScreen: More info → Run anyway)
- [ ] Microphone access is enabled; the radio's sound card appears in the Audio input list; the waterfall is alive
- [ ] Receive: BPSK31 signals are decoded, Auto RX channels open
- [ ] Transmit into a dummy load: audio goes to the **correct** output (radio ALC/power reacts); if not, set `txdevice=` in the config (%APPDATA%\digipan\config)
- [ ] The end of the transmission is not cut off (the last letter is sent before PTT is released)
- [ ] Radio: the model list loads, the COM port is found (Next button), "CAT OK" after Apply, PTT works, rigctld.exe does not stay in Task Manager after exit
- [ ] The picture is sharp/readable at your screen resolution and scaling (small laptop: does the window fit?)
- [ ] Include the Windows version, the audio device name and the COM port type (Silicon Labs, FTDI…) in your feedback


## New in 0.7: TX level, map, interface size
- [ ] TX level, Automatic (CAT): stops below the point where the ALC acts; Apply keeps the level after restart
- [ ] TX level, Manual: the slider changes the level while the tone is on; Esc stops the tone
- [ ] Map: live "Who heard me" results appear; hover, zoom, drag and Fit work
- [ ] Size button: 100 % and 150 % both fit your screen
- [ ] Auto RX with a narrow receiver filter: no channels on plain noise

## New in 0.6: audio output, PTT and CAT
- [ ] *Audio input* menu: the OUTPUT (TX) column lists the playback devices; Linux: HDMI is not in the INPUT column
- [ ] Same as input: TX goes to the same sound card as before; a chosen output is used for TX and shown as "TX out: …"; it survives a restart
- [ ] Unplug the chosen output: "Not found: …" in the menu, TX does not key the radio
- [ ] Radio: CAT On + PTT CAT, Apply → "CAT OK"; Test PTT (1 s) keys the rig for one second
- [ ] CAT On + PTT RTS (or DTR): Test PTT keys the rig through the line
- [ ] CAT Off + PTT RTS/DTR (simple PTT interface): the line is low after Apply, high only while transmitting, low again after TX and after exit
- [ ] Keep on DTR +V with a DTR-powered CAT interface: the rig answers
- [ ] Baud Default and a fixed baud both work
- [ ] A radio that does not answer: the window stays responsive during Apply
- [ ] SNAP saves a BMP of the waterfall in the home folder and it opens in an image viewer

## New in 0.5
- [ ] Clicking a callsign in the received text fills the Call field; nothing happens for non-callsign words
- [ ] Lookup: right-click the button, enter HamQTH user + password (or API key) → Name and QTH are filled (yellow), country and distance are shown
- [ ] Wrong password / no network / unknown callsign give an understandable message
- [ ] Phase scope: for a clean BPSK31 signal, two clusters on the horizontal axis; the AFC bar stays small around the signal
- [ ] Colors button: the three colour maps can be switched and persist after restart
- [ ] Text fields: arrows, Home/End, Delete, click in the field
