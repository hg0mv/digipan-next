# DigiPan Next 0.5

Linuxos és Windowsos BPSK31 és PskDX adó-vevő program: vízesés, többcsatornás dekódolás, AFC,
CAT PTT (beépített Hamlib rigctld kezelés), makrók, ADIF napló, PSK Reporter, hívójel-keresés (HamQTH), fázisszkóp.
Linux and Windows BPSK31 / PskDX transceiver program: waterfall, multichannel decoding, AFC,
CAT PTT (Hamlib rigctld managed internally), macros, ADIF log, PSK Reporter, callsign lookup (HamQTH), phase scope.

## Fordítás / Build
Szükséges / needs: gcc, make, libx11-dev, libasound2-dev. Futtatáshoz / at runtime: `hamlib` (rigctl, rigctld) ha CAT PTT kell.

    sudo apt install build-essential libx11-dev libasound2-dev libhamlib-utils
    make
    ./digipan -c HA1ABC          # saját hívójel / your callsign

Kapcsolók / options: `-c CALL`, `-l naplófájl`, `-r host:port|none` (külső rigctld / none = nincs PTT vezérlés).
Konfig: `~/.config/digipan/config`, napló / log: `~/digipan_log.adi` (ADIF).

**Windows:** kész `digipan.exe` + Hamlib a külön zipben, leírás: WINDOWS.md. / **Windows:** ready-made `digipan.exe` + Hamlib in the separate zip, see WINDOWS.md. Forrásból / from source: `make windows`.

## Újdonságok a 0.5-ben / What's new in 0.5
- **Kattintás a hívójelre** a vett szövegben: kitölti a naplósor *Call* mezőjét. / **Click a callsign** in the received text: it fills the *Call* field of the log bar.
- **Hívójel-keresés (HamQTH)**: a *Lookup* gomb (vagy automatikusan a kattintás után) kitölti a *Name* és *QTH* mezőt, és kiírja a távolságot. Ingyenes HamQTH-fiók kell; beállítás: jobb gomb a *Lookup*-on. / **Callsign lookup (HamQTH)**: fills *Name* and *QTH* and shows the distance. Needs a free HamQTH account; settings: right-click *Lookup*.
- **Fázisszkóp és hangolásjelző** a vízesés jobb felső sarkában (BPSK31): tiszta jelnél két pont-felhő a vízszintes tengelyen; alatta az AFC eltérés. / **Phase scope and tuning indicator** in the corner of the waterfall (BPSK31): a clean signal gives two clusters on the horizontal axis; below it the AFC offset.
- **Színesebb vízesés**, három színskála (*Colors* gomb): Vivid, Classic, Heat. / **More colourful waterfall**, three colour maps (*Colors* button).
- **Szövegmezők szerkesztése** kurzorral (nyilak, Home/End, Delete, kattintás), és az ablakok már csak a saját területüket rajzolják újra. / **Text fields with a cursor** (arrows, Home/End, Delete, click); dialogs repaint only their own area.

## Használat röviden / Quick start
1. Hangbemenet kiválasztása (felül), vízesésre kattintva hangolás.
2. **Radio** gomb: rádiótípus, soros port, sebesség → a program indítja a rigctld-t. Nélküle VOX/kézi PTT.
3. **TX** gomb (vagy F-billentyű makró) adás, gépelés a TX sorba, **Esc** = azonnali leállítás. Auto TX: a szöveg végén magától kikapcsol.
4. **Mode** gomb: BPSK31 → PskDX → PskDX-deep. PskDX-nél a szöveget **Enter** küldi el.
5. **Auto RX** gomb (BPSK31 módban): a program 500–3000 Hz között magától megkeresi a BPSK31 jeleket, és mindegyiknek csatornát nyit; ami elhallgat, azt 1 perc után bezárja.
6. Log QSO gomb / ADIF napló; a hívójel, név, QTH a vett szövegből kitölthető. Egy hívójelre kattintva az bekerül a Call mezőbe; a **Lookup** a HamQTH-ból hozza a nevet és a QTH-t. / Click a callsign in the text to put it in *Call*; **Lookup** fetches name and QTH from HamQTH.
Hangszint: a program hangerejét a keverővel állítsd úgy, hogy az ALC ne reagáljon (PSK-nál túlvezérlés = sávszennyezés!).

## FIGYELEM / WARNING
- Az adás-vezérlést (PTT, hangszint) először műantennára próbáld.
  First try transmitting into a dummy load. Use at your own risk.
- A **Windows-változat** Wine alatt, szimulált hanggal igazolt; valódi Windowson (hangkártya, soros port) még kevesen próbálták – jelezd, ha gond van. / The **Windows version** is verified under Wine with simulated audio; testing on real Windows hardware is still limited – please report problems.
- A **PskDX nem szabványos mód**: csak DigiPan Next-tel (azonos verzió) dekódolható. A protokoll teljesen nyilvános (PSKDX_SPEC.md), titkosítás nincs. Ellenőrizd a saját országod rádióamatőr szabályait a használatáról.
- PskDX nagyon lassú (12 karakter/22 s, deep: /44 s) – DX és gyenge jel esetére való, rövid üzenetekhez.

## Visszajelzés / Feedback
Telepítés: INSTALL.md. Visszajelzés: TESTING.md. / Install: INSTALL.md. Feedback: TESTING.md.

## PSK Reporter
A felső **PSK Reporter** gombbal nyíló ablakban:
- **Upload spots**: a program a dekódolt szövegből kiszedi a "... de HÍVÓJEL" mintákat, és (ha ugyanazt a hívójelet kétszer is dekódolta) feltölti a vételi jelentést a pskreporter.info-ra (UDP/IPFIX, legfeljebb 5 percenként egy csomag, ugyanaz a hívójel 10 percenként egyszer). Csak BPSK31 módban; a PskDX nem szabványos mód, azt nem jelenti.
- Kell hozzá a saját **lokátor** (pl. JN97 vagy JN97ab); a hívójel a Radio ablakból jön. A frekvencia a rádióból (CAT) olvasódik, CAT nélkül a "Dial MHz" mezőbe írd be (USB).
- **Who heard me**: lekérdezi, hogy az elmúlt 30–360 percben kik hallottak (hívójel, lokátor, távolság km-ben, SNR, frekvencia). Ehhez `curl` kell (`sudo apt install curl`). A PSK Reporter kérése szerint legfeljebb 5 percenként egyszer kérdezhető le; a **Contact** mezőbe (opcionális) írhatod az e-mail-címedet, amit a lekérdezésben a szolgáltató elérhetőségként kap.
- Teszt: a konfigfájlban `pskrtest=1` esetén a jelentések tesztjelzéssel (informationSource 0x81) mennek a report.pskreporter.info:4739 címre, az adatbázisba nem kerülnek be, az eredmény itt látható: https://pskreporter.info/cgi-bin/psk-analysis.pl

## Hívójel-keresés / Callsign lookup (HamQTH)
- Ingyenes HamQTH-fiók kell (www.hamqth.com). A **Lookup** gombra jobb kattintással nyíló ablakban add meg a HamQTH-felhasználót és a jelszót, vagy egy API-kulcsot (`hqk_...`, a fiók beállításaiban készíthető; ezzel a jelszót nem kell eltárolni).
- Az adatot a program `curl`-lel kéri le (Windows 10/11-en a beépített `curl.exe`). A jelszó nem kerül a parancssorba, csak egy ideiglenes, azonnal törölt fájlba.
- A beállítások a konfigfájlba mentődnek (Linuxon csak te olvashatod: `chmod 600`).
- You need a free HamQTH account. Right-click **Lookup** to enter your HamQTH login and password, or an API key (`hqk_...`, which avoids storing the password). The program runs `curl`; the password never appears on a command line.

## Licenc / License
GNU General Public License v3 vagy újabb / or later. Lásd / see `LICENSE`.
