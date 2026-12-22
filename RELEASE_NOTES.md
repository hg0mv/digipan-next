# DigiPan Next 0.7

BPSK31 and PskDX transceiver for Linux and Windows: waterfall, multi-channel decoding, AFC, CAT PTT through Hamlib, macros, ADIF log, PSK Reporter.

## New in 0.7
- **TX level** button: sets the transmit audio level so that the radio's ALC does not act, automatically (needs CAT) or with a slider.
- **Map** of the stations that heard you (PSK Reporter window), drawn by the program itself, offline.
- **Interface size** 100 % / 150 %.
- **Auto RX** no longer opens channels on plain noise when the receiver filter is narrow.
- Phase scope points stay inside its frame; the Lookup window appears at once.

## Downloads
- `digipan-next-0.7-windows.zip` — Windows 10/11 (64 bit): `digipan.exe` with Hamlib for CAT/PTT. Unpack and run, see the wiki (Windows page).
- `digipan-next-0.7-linux-x86_64.tar.gz` — Linux x86_64, needs `libx11` and `libasound2`. Unpack and run `./digipan`.
- Source: `digipan-next-0.7.tar.gz`.

## Notes
- First transmit into a dummy load and set the audio level (**TX level** button) so that the ALC does not move.
- The automatic TX level search and the map with live PSK Reporter data have had little testing on real radios. Please report how they behave.
- The Windows version is verified under Wine with simulated audio; real Windows hardware testing is still limited. Please report problems.
- PskDX is a non-standard experimental mode and works only between two DigiPan Next programs.

License: GPL-3.0-or-later.
