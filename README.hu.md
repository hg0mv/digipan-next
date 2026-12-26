# DigiPan Next 0.7 (magyar / bilingual)

[English README](README.md)

**How DigiPan Next is made:** HG0MV designs the program and tests it on the air. Much of the
code is written by an AI coding assistant (Anthropic's Claude) under his direction; the
commits show it as co-author. Every change is checked with simulated and recorded signals
and by testers in real QSOs. The full source is here under the GPLv3, so anyone can review
it.

**Így készül az DigiPan Next:** A programot HG0MV tervezi, és éles adáskörülmények között teszteli. A forráskód jelentős részét – az ő irányítása alatt – egy mesterséges intelligencián alapuló kódoló asszisztens (az Anthropic Claude nevű rendszere) írta; a verziókezelő rendszer bejegyzései (commitjai) ezt társzerzőként tüntetik fel. Minden módosítást ellenőriznek szimulált, illetve rögzített jelekkel, valamint tesztelők segítségével, valós rádióösszeköttetések (QSO-k) során. A teljes forráskód elérhető itt, a GPLv3 licenc alatt, így bárki áttekintheti.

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

**Windows:** a kiadás zip fájljában a kész `digipan.exe` és a Hamlib, leírás: WINDOWS.md. / **Windows:** the release zip contains `digipan.exe` and Hamlib, see WINDOWS.md. Forrásból / from source: `make windows`.

## Még nem kiadott / Not yet released
- **Band** gomb: a választott sáv szokásos BPSK31 frekvenciájára hangolja a rádiót (CAT). CAT nélkül csak a napló és a PSK Reporter frekvenciáját állítja be. Az üzemmódot (USB / DATA) nem változtatja. CAT nélkül választás után rögtön tekerd át a rádiót. / Tunes the radio to the usual BPSK31 dial frequency (CAT); without CAT it only sets the log and PSK Reporter frequency.

## Újdonságok a 0.7-ben / What's new in 0.7
- **TX level** gomb: az adás hangszintjét úgy állítja be, hogy a rádió ALC-je ne szabályozzon, automatikusan (CAT kell hozzá) vagy csúszkával. / **TX level** button: sets the transmit audio level so that the ALC does not act, automatically (needs CAT) or with a slider.
- **Map** a téged halló állomásokról a PSK Reporter ablakban: a program saját, offline térképe. / **Map** of the stations that heard you: the program's own offline map.
- **Felület mérete**: a **Size** gomb 100 % és 150 % között vált. / **Interface size**: the **Size** button switches between 100 % and 150 %.
- Az **Auto RX** szűk vevőszűrőnél már nem nyit csatornát puszta zajra; a fázisszkóp és a Lookup ablak javítása. Minden változás: CHANGELOG.md. / **Auto RX** no longer opens channels on plain noise; phase scope and Lookup window fixes.

## Használat röviden / Quick start
1. Hangbemenet kiválasztása (felül), vízesésre kattintva hangolás.
2. **Radio** gomb: **CAT** On (rádiótípus, soros port, sebesség; a program indítja a rigctld-t) és **PTT**: VOX, CAT vagy a soros port RTS/DTR vonala (CAT nélkül is). A **Test PTT (1 s)** ellenőrzi. A TX hangkimenet lehet más hangkártya, mint a bemenet (*Audio input* menü, OUTPUT oszlop). / **Radio**: **CAT** On and **PTT**: VOX, CAT, or RTS/DTR (also without CAT); **Test PTT (1 s)** checks it. The TX output can be a different sound card (*Audio input* menu, OUTPUT column).
3. **TX** gomb (vagy F-billentyű makró) adás, gépelés a TX sorba, **Esc** = azonnali leállítás. Auto TX: a szöveg végén magától kikapcsol.
4. **Mode** gomb: BPSK31 → PskDX → PskDX-deep. PskDX-nél a szöveget **Enter** küldi el.
5. **Auto RX** gomb (BPSK31 módban): a program 500–3000 Hz között magától megkeresi a BPSK31 jeleket, és mindegyiknek csatornát nyit; ami elhallgat, azt 1 perc után bezárja.
6. Log QSO gomb / ADIF napló; a hívójel, név, QTH a vett szövegből kitölthető. Egy hívójelre kattintva az bekerül a Call mezőbe; a **Lookup** a HamQTH-ból hozza a nevet és a QTH-t. / Click a callsign in the text to put it in *Call*; **Lookup** fetches name and QTH from HamQTH.
Hangszint: a rádió ALC-je nem szabályozhat vissza (PSK-nál túlvezérlés = sávszennyezés!). Nyisd meg a felső sávban a **TX level** ablakot:
- **Automatic** (CAT kell hozzá): folyamatos hangot ad a hangolt frekvencián, lépésenként emeli, közben olvassa a rádió ALC-, teljesítmény- és SWR-műszerét; ott áll meg, ahol az ALC még éppen nem szabályoz. Az **Apply** menti el a szintet.
- **Manual**: a szintet a csúszkával, a `<` `>` gombokkal, a nyilakkal vagy az egérgörgővel állítod, miközben a hang szól. CAT nélkül a rádió ALC-műszerét figyeld.

A tartomány -40 … +6 dB (0 dB a normál szint). Az Esc leállítja a hangot, 3 feletti SWR leállítja a hangot, és a hang legkésőbb 60 s után elhallgat. Ha a +6 dB is kevés, vagy a -40 dB is sok, a hangkártya hangerejét a rendszer keverőjével állítsd át.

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
  - **Map**: a téged halló vevők saját, offline térképen (nem kell hozzá weboldal): a lokátorod köré rajzolt azimutális nézet távolsági körökkel, vagy világtérkép. Vevőnként egy pont, a színe az SNR; fölé víve az egeret látod a távolságot, irányt, SNR-t, frekvenciát és időt. Görgő: nagyítás, húzás: mozgatás, **Fit**: mindent mutat, Esc: bezárás. Térképadat: [Natural Earth](https://www.naturalearthdata.com) (public domain).
- Teszt: a konfigfájlban `pskrtest=1` esetén a jelentések tesztjelzéssel (informationSource 0x81) mennek a report.pskreporter.info:4739 címre, az adatbázisba nem kerülnek be, az eredmény itt látható: https://pskreporter.info/cgi-bin/psk-analysis.pl

## Hívójel-keresés / Callsign lookup (HamQTH)
- Ingyenes HamQTH-fiók kell (www.hamqth.com). A **Lookup** gombra jobb kattintással nyíló ablakban add meg a HamQTH-felhasználót és a jelszót, vagy egy API-kulcsot (`hqk_...`, a fiók beállításaiban készíthető; ezzel a jelszót nem kell eltárolni).
- Az adatot a program `curl`-lel kéri le (Windows 10/11-en a beépített `curl.exe`). A jelszó nem kerül a parancssorba, csak egy ideiglenes, azonnal törölt fájlba.
- A beállítások a konfigfájlba mentődnek (Linuxon csak te olvashatod: `chmod 600`).
- You need a free HamQTH account. Right-click **Lookup** to enter your HamQTH login and password, or an API key (`hqk_...`, which avoids storing the password). The program runs `curl`; the password never appears on a command line.

## Licenc / License
GNU General Public License v3 vagy újabb / or later. Lásd / see `LICENSE`.
