# DigiPan Next 0.7

**How DigiPan Next is made:** HG0MV designs the program and tests it on the air. Much of the
code is written by an AI coding assistant (Anthropic's Claude) under his direction; the
commits show it as co-author. Every change is checked with simulated and recorded signals
and by testers in real QSOs. The full source is here under the GPLv3, so anyone can review
it.

**Így készül az DigiPan Next:** A programot HG0MV tervezi, és éles adáskörülmények között teszteli. A forráskód jelentős részét – az ő irányítása alatt – egy mesterséges intelligencián alapuló kódoló asszisztens (az Anthropic Claude nevű rendszere) írta; a verziókezelő rendszer bejegyzései (commitjai) ezt társzerzőként tüntetik fel. Minden módosítást ellenőriznek szimulált, illetve rögzített jelekkel, valamint tesztelők segítségével, valós rádióösszeköttetések (QSO-k) során. A teljes forráskód elérhető itt, a GPLv3 licenc alatt, így bárki áttekintheti.

[Magyar nyelvű leírás (Hungarian)](README.hu.md)

A BPSK31 and PskDX transceiver program for Linux and Windows: waterfall, multichannel decoding, AFC,
CAT PTT (Hamlib rigctld managed internally), macros, ADIF log, PSK Reporter, callsign lookup (HamQTH), phase scope.

## Build
Needs: gcc, make, libx11-dev, libasound2-dev. At runtime: `hamlib` (rigctl, rigctld) if you want CAT PTT.

    sudo apt install build-essential libx11-dev libasound2-dev libhamlib-utils
    make
    ./digipan -c HA1ABC          # your callsign

Options: `-c CALL`, `-l logfile`, `-r host:port|none` (external rigctld; `none` = no PTT control).
Config: `~/.config/digipan/config`, log: `~/digipan_log.adi` (ADIF).

**Windows:** the release zip contains `digipan.exe` and Hamlib, see WINDOWS.md. From source: `make windows`.

## Not yet released
- **Band** button: tunes the radio to the usual BPSK31 dial frequency of the chosen band (CAT). Without CAT it only sets the frequency for the log and PSK Reporter. The radio's mode (USB / DATA) is not changed. Without CAT, tune the radio right after choosing.

## What's new in 0.7
- **TX level** button: sets the transmit audio level so that the radio's ALC does not act, automatically (needs CAT) or with a slider.
- **Map** of the stations that heard you, in the PSK Reporter window: the program's own offline map.
- **Interface size**: the **Size** button switches between 100 % and 150 %.
- **Auto RX** no longer opens channels on plain noise with a narrow receiver filter; phase scope and Lookup window fixes. All changes: CHANGELOG.md.

## Quick start
1. Select the audio input (top) and click on the waterfall to tune.
2. **Radio** button: **CAT** On (rig type, serial port, speed; the program starts rigctld) and **PTT**: VOX, CAT, or the RTS/DTR line of the serial port (also without CAT). **Test PTT (1 s)** checks it. The TX output can be a different sound card than the input (*Audio input* menu, OUTPUT column).
3. **TX** button (or an F-key macro) to transmit; type into the TX line; **Esc** stops immediately. Auto TX switches off by itself at the end of the text.
4. **Mode** button: BPSK31 → PskDX → PskDX-deep. In PskDX the text is sent with **Enter**.
5. **Auto RX** button (BPSK31 mode): the program scans 500–3000 Hz for BPSK31 signals and opens a channel for each; a channel that goes silent is closed after 1 minute.
6. *Log QSO* button / ADIF log; callsign, name and QTH can be filled from the received text. Click a callsign to put it in *Call*; **Lookup** fetches name and QTH from HamQTH.

Audio level: the radio's ALC must not act (overdriving PSK means a splattering signal!). Open **TX level** in the title strip:
- **Automatic** (needs CAT): a steady tone on the tuned frequency, raised step by step while the program reads the radio's ALC, power and SWR; it stops just below the point where the ALC acts. Press **Apply** to keep the level.
- **Manual**: set the level with the slider, `<` `>`, the arrow keys or the mouse wheel while the tone is on. Without CAT watch the ALC meter on the radio.

The range is -40 .. +6 dB (0 dB is the normal level). Esc stops the tone, an SWR above 3 stops the tone, and the tone ends after 60 s at the latest. If even +6 dB is not enough, or -40 dB is too much, change the sound card's volume with the system mixer.

## WARNING
- First try transmitting into a dummy load. Use at your own risk.
- The **Windows version** is verified under Wine with simulated audio; testing on real Windows hardware (sound card, serial port) is still limited – please report problems.
- **PskDX is not a standard mode**: it can only be decoded by DigiPan Next (same version). The protocol is fully public (PSKDX_SPEC.md), there is no encryption. Check your own country's amateur radio regulations before using it.
- PskDX is very slow (12 characters / 22 s, deep: / 44 s); it is meant for DX and weak signals, with short messages.

## Feedback
Installation: INSTALL.md. Feedback: TESTING.md.

## PSK Reporter
In the window opened by the **PSK Reporter** button at the top:
- **Upload spots**: the program picks "... de CALLSIGN" patterns out of the decoded text and, if it decoded the same callsign twice, uploads a reception report to pskreporter.info (UDP/IPFIX, at most one packet per 5 minutes, the same callsign once per 10 minutes). BPSK31 only; PskDX is non-standard and is not reported.
- You need your own **locator** (e.g. JN97 or JN97ab); the callsign comes from the Radio dialog. The frequency is read from the rig (CAT); without CAT, enter it in the "Dial MHz" field (USB).
- **Who heard me**: queries who heard you in the last 30–360 minutes (callsign, locator, distance in km, SNR, frequency). This needs `curl` (`sudo apt install curl`). PSK Reporter asks for at most one query per 5 minutes; you may enter your e-mail address in the optional **Contact** field, which the service receives as contact information.
  - **Map**: shows those receivers on an offline map (no web page needed): azimuthal around your locator with distance rings, or a world map. One dot per receiver, coloured by SNR; point at it for distance, bearing, SNR, frequency and time. Wheel zooms, drag moves, **Fit** shows everything, Esc closes. Map data: [Natural Earth](https://www.naturalearthdata.com) (public domain).
- Test: with `pskrtest=1` in the config file, reports are sent with a test flag (informationSource 0x81) to report.pskreporter.info:4739; they do not enter the database, and the result is visible at https://pskreporter.info/cgi-bin/psk-analysis.pl

## Callsign lookup (HamQTH)
- You need a free HamQTH account (www.hamqth.com). Right-click **Lookup** to open the dialog where you enter your HamQTH user and password, or an API key (`hqk_...`, created in your account settings; with it the password need not be stored).
- The program fetches the data with `curl` (the built-in `curl.exe` on Windows 10/11). The password never appears on a command line, only in a temporary file that is deleted immediately.
- Settings are saved in the config file (on Linux readable only by you: `chmod 600`).

## License
GNU General Public License v3 or later. See `LICENSE`.
