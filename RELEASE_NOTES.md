# DigiPan Next 0.5

BPSK31 and PskDX transceiver for Linux and Windows: waterfall, multi-channel decoding, AFC, CAT PTT through Hamlib, macros, ADIF log, PSK Reporter.

## New in 0.5
- Click a callsign in the received text to put it into the log bar.
- Callsign lookup in the HamQTH callbook (name, QTH, country, distance). Needs a free HamQTH account.
- Phase scope and AFC indicator in the corner of the waterfall.
- More colourful waterfall with three colour maps.
- Real text fields everywhere (cursor, Home/End, Delete, click to place the cursor).
- Dialogs repaint only their own area, no flicker.

## Downloads
- `digipan.exe` — Windows 10/11 (64 bit). For CAT/PTT put the Hamlib `bin` folder next to it, see the wiki (Windows page). The ready-made zip with Hamlib is attached when published by the author.
- `digipan` — Linux x86_64, needs `libx11` and `libasound2`.
- Source: `digipan-next-0.5.tar.gz`.

## Notes
- First transmit into a dummy load and set the audio level so that the ALC does not move.
- The Windows version is verified under Wine with simulated audio; real Windows hardware testing is still limited. Please report problems.
- PskDX is a non-standard experimental mode and works only between two DigiPan Next programs.

License: GPL-3.0-or-later.
