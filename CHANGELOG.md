# Changelog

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
- The whole main window is now drawn off-screen and copied in one step, so full redraws (e.g. after pressing a macro button) no longer flicker.

## 0.2 (test release)
- First public test release: BPSK31 and PskDX, CAT PTT through Hamlib, macros, ADIF log, PSK Reporter, Windows port.
