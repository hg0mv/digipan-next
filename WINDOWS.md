# DigiPan Next 0.6 – Windows

## What you get
- `digipan.exe` – the program (a single file, no installation, no DLLs needed).
- `hamlib\bin\` – the Windows tools of Hamlib 4.6.5 (`rigctl.exe`, `rigctld.exe` and DLLs) for rig control (CAT/PTT). The program finds, starts and stops them automatically.
- Windows **10 or 11** (64-bit) is required. Not tried on Windows 7/8.1.

## Starting
1. Unzip into a folder (e.g. `C:\Radio\DigiPan`), then run `digipan.exe`.
2. If Windows SmartScreen says "Windows protected your PC": click **More info → Run anyway**. The program is not digitally signed (it is a hobby project; signing costs money). Antivirus software may occasionally raise a false alarm on unsigned single-file programs like this.
3. Set your callsign with the **Radio** button (or from the command line: `digipan.exe -c HG0MV`).

## Audio
1. **Windows Settings → Privacy & security → Microphone**: turn on *Let desktop apps access your microphone*. If this is off, the program only receives silence (the waterfall stays empty)! The radio's USB sound card is a microphone to Windows.
2. Click the **Audio input** field in the top row and select the radio's audio input, e.g. `Microphone (USB Audio CODEC)`.
3. **When transmitting**, by default (**Same as input**) the program plays to the matching output: for the input `Microphone (USB Audio CODEC)` the output is `Speakers (USB Audio CODEC)` (paired by the name in parentheses). To use another output, choose it in the **OUTPUT (TX)** column of the *Audio input* menu (exact device name; "TX out: …" appears under the button). The old config key `txdevice=` still works when *Same as input* is selected.
4. **Audio level**: Windows sound settings → the radio's sound card (output) → volume; set it so that the radio's **ALC** meter does not move (overdrive = splatter). It is worth turning off "Audio enhancements" in the device properties.
5. The program requests 8000 Hz mono audio; Windows converts it to the sound card's own sample rate.

## Rig control (CAT/PTT) – e.g. Yaesu FT-891
1. Connect the rig by USB. Windows usually installs the serial port by itself (Silicon Labs CP210x). In **Device Manager → Ports (COM & LPT)** you can see the port number, e.g. `COM5`.
2. In the program, **Radio**: CAT = *On*; type `891` in the model field and select **Yaesu FT-891** (1036 in Hamlib); **Port**: e.g. `COM5` (the *Next* button steps through the ports found); **Baud**: *Default* lets Hamlib use the rig's own rate, a number must match the rig's menu (FT-891: `05-06 CAT RATE`, default 4800, faster e.g. 38400); **PTT**: *CAT*. Press **Apply**. On success it reports: "CAT OK, 14.0700 MHz". **Test PTT (1 s)** keys the rig for one second.
   - PTT can also be the **RTS** or **DTR** line of the serial port: with CAT On Hamlib switches it, with CAT Off the program opens the COM port itself (e.g. a simple PTT interface without CAT).
   - **Keep on: DTR +V / RTS +V** for CAT interfaces that take their power from DTR/RTS (e.g. FT-857 with such a modem: model 1022, COM11, baud 9600, CAT On, PTT RTS, Keep on DTR +V).
3. If the Windows firewall asks about `rigctld.exe`: it only communicates within your own machine (127.0.0.1); you may allow or deny it, it works either way.
4. Transmit: **TX** button or an F1…F8 macro, **Esc** = immediate stop. Do the first test into a dummy load!

## PSK Reporter
Works the same as on Linux (README.md). For "Who heard me" and HamQTH callsign lookup it uses the built-in `curl.exe` of Windows 10/11 (`C:\Windows\System32\curl.exe`); nothing extra needs to be installed. Uploading (UDP) needs nothing.

## Where the files are
- Settings: `%APPDATA%\digipan\config` (a text file, editable with Notepad)
- ADIF log: `%USERPROFILE%\digipan_log.adi` (or the place given with the `-l file` option)

## Troubleshooting
| Symptom | What to do |
|---|---|
| The waterfall is empty, "Audio OK" is shown | Microphone access is off (Audio, point 1), or you selected another device |
| "capture setup failed" / no audio device | Another program (e.g. WSJT-X, fldigi) uses the device exclusively – close it, or turn off exclusive mode (sound device properties → Advanced) |
| No audio into the radio when transmitting | Wrong output: set `txdevice=` in the config; or the system volume is zero |
| "rigctld.exe not found" | The `hamlib\bin` folder must be next to `digipan.exe`, or add Hamlib's `bin` folder to PATH |
| "rigctld failed: …" | Wrong COM port / baud / model, or another program (e.g. the radio's own software) holds the port open |
| Text is small/blurry | With Windows scaling (125–150 %) the program's picture is scaled together with the system; this is normal |

## Building from source
On Linux (mingw-w64 or llvm-mingw): `sudo apt install mingw-w64 make`, then `make windows`.
On Windows (MSYS2 MinGW64): `pacman -S mingw-w64-x86_64-gcc make`, then `make windows WINCC=gcc WINDRES=windres`.

## Status – honestly
The Windows version has **not yet been tested on real Windows** with a sound card and a radio. Under Wine with simulated audio (from/to a file) it is verified to work: startup, window and appearance, waterfall, BPSK31/PskDX reception, Auto RX, transmission (the outgoing audio decodes back correctly), rigctld start/stop and PTT, the model list from the real Hamlib 4.6.5, PSK Reporter UDP upload. The **real sound card handling (WinMM)** and the **serial port** are what testers should check first – see TESTING.md.

## Hamlib
The `hamlib` folder contains an unmodified copy of Hamlib 4.6.5 for Windows (LGPL/GPL, see the license files there). Source code and newer versions: https://hamlib.github.io/ and https://github.com/Hamlib/Hamlib
