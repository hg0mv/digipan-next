# DigiPan Next 0.6

BPSK31 and PskDX transceiver for Linux and Windows: waterfall, multi-channel decoding, AFC, CAT PTT through Hamlib, macros, ADIF log, PSK Reporter.

## New in 0.6
- Separate TX audio output (OUTPUT column in the *Audio input* menu).
- PTT (VOX / CAT / RTS / DTR) and CAT are separate settings; Test PTT button; Keep on DTR/RTS.
- Baud *Default* uses the rig's own rate.
- SNAP button saves the waterfall as a BMP file.
- New "front panel" look with amber frequency display and status lamps.
- No more flicker on full redraws.

## Downloads
- `digipan.exe` — Windows 10/11 (64 bit). For CAT/PTT put the Hamlib `bin` folder next to it, see the wiki (Windows page). The ready-made zip with Hamlib is attached when published by the author.
- `digipan` — Linux x86_64, needs `libx11` and `libasound2`.
- Source: `digipan-next-0.6.tar.gz`.

## Notes
- First transmit into a dummy load and set the audio level so that the ALC does not move.
- The Windows version is verified under Wine with simulated audio; real Windows hardware testing is still limited. Please report problems.
- PskDX is a non-standard experimental mode and works only between two DigiPan Next programs.

License: GPL-3.0-or-later.
