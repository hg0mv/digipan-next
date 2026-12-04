# DigiPan Next 0.5 – Windows

**Magyar leírás / English summary below.**

## Mit kapsz
- `digipan.exe` – a program (egyetlen fájl, nem kell telepíteni, nincs hozzá DLL).
- `hamlib\bin\` – a Hamlib 4.6.5 Windowsos programjai (`rigctl.exe`, `rigctld.exe` és DLL-ek) a rádióvezérléshez (CAT/PTT). A program ezeket magától megtalálja és indítja/leállítja.
- Windows **10 vagy 11** (64 bites) kell. Windows 7/8.1-en nem próbáltam.

## Indítás
1. Csomagold ki a zip-et egy mappába (pl. `C:\Radio\DigiPan`), majd indítsd a `digipan.exe`-t.
2. Ha a Windows SmartScreen azt írja, hogy „A Windows megvédte a számítógépet": kattints a **További információ → Futtatás mégis** gombra. A program nincs digitálisan aláírva (ez egy hobbiprojekt, az aláírás pénzbe kerül). Víruskereső ritkán téves riasztást adhat az ilyen aláíratlan, egyfájlos programokra.
3. A hívójelet a **Radio** gombbal adhatod meg (vagy parancssorból: `digipan.exe -c HG0MV`).

## Hang
1. **Windows beállítások → Adatvédelem és biztonság → Mikrofon**: kapcsold be, hogy *az asztali alkalmazások hozzáférhetnek a mikrofonhoz*. Ha ez ki van kapcsolva, a program csak csendet kap (a vízesés üres marad)! A rádió USB hangkártyája a Windowsnak mikrofon.
2. A program felső sorában kattints az **Audio input** mezőre, és válaszd ki a rádió hangbemenetét, pl. `Microphone (USB Audio CODEC)`.
3. **Adáskor** a program automatikusan a hozzá tartozó kimenetre játszik: a `Microphone (USB Audio CODEC)` bemenethez a `Speakers (USB Audio CODEC)` kimenet tartozik (a zárójeles név alapján párosít). Ha rossz kimenetre menne, add meg a konfigfájlban: `txdevice=USB Audio CODEC` (a kimeneti eszköz nevének egy részlete).
4. **Hangszint**: Windows hangbeállítások → a rádió hangkártyája (kimenet) → hangerő; úgy állítsd, hogy a rádió **ALC** kijelzője ne mozduljon (túlvezérlés = sávszennyezés). Érdemes kikapcsolni a „Hanghatások / Audio enhancements" funkciót az eszköz tulajdonságaiban.
5. A program 8000 Hz-es mono hangot kér; a Windows a hangkártya saját mintavételére átkonvertálja.

## Rádióvezérlés (CAT/PTT) – pl. Yaesu FT-891
1. Csatlakoztasd a rádiót USB-vel. A Windows általában magától telepíti a soros portot (Silicon Labs CP210x). Az **Eszközkezelő → Portok (COM és LPT)** alatt látod a portszámot, pl. `COM5`.
2. A programban **Radio**: PTT = *CAT (Hamlib rigctld)*; a modell mezőbe gépeld, hogy `891`, válaszd ki a **Yaesu FT-891**-et (a Hamlib-ben 1036); **Port**: pl. `COM5` (a *Next* gomb a talált portokat lépteti); **Baud**: egyezzen a rádió menüjével (FT-891: `05-06 CAT RATE`, gyári 4800, gyorsabb pl. 38400). Nyomd meg az **Apply** gombot. Siker esetén kiírja: „CAT OK, 14.0700 MHz".
3. Ha a Windows tűzfal rákérdez a `rigctld.exe`-re: csak a saját gépeden belül (127.0.0.1) kommunikál, engedélyezheted vagy elutasíthatod, mindkét esetben működik.
4. Adás: **TX** gomb vagy F1…F8 makró, **Esc** = azonnali leállítás. Az első próbát műantennán végezd!

## PSK Reporter
Ugyanúgy működik, mint Linuxon (README.md). A „Who heard me" lekérdezéshez és a HamQTH hívójel-kereséshez a Windows 10/11 saját `curl.exe`-jét használja (`C:\Windows\System32\curl.exe`), külön telepíteni nem kell. A feltöltés (UDP) nem igényel semmit.

## Hol vannak a fájlok
- Beállítások: `%APPDATA%\digipan\config` (szövegfájl, Jegyzettömbbel szerkeszthető)
- ADIF napló: `%USERPROFILE%\digipan_log.adi` (vagy a `-l fájl` kapcsolóval megadott hely)

## Hibaelhárítás
| Tünet | Teendő |
|---|---|
| A vízesés üres, „Audio OK" látszik | Mikrofon-hozzáférés kikapcsolva (Hang 1. pont), vagy másik eszközt választottál |
| „capture setup failed" / nincs hangeszköz | Másik program (pl. WSJT-X, fldigi) használja kizárólagosan az eszközt – zárd be, vagy kapcsold ki a kizárólagos módot (Hang tulajdonságai → Speciális) |
| Adáskor nincs hang a rádióban | Rossz kimenet: `txdevice=` a konfigban; vagy a rendszer-hangerő nulla |
| „rigctld.exe not found" | A `hamlib\bin` mappa a `digipan.exe` mellett legyen, vagy tedd a Hamlib `bin` mappáját a PATH-ba |
| „rigctld failed: …" | Rossz COM-port / baud / modell, vagy másik program (pl. a rádió saját szoftvere) tartja nyitva a portot |
| A betűk kicsik/elmosódottak | A Windows nagyításnál (125–150 %) a program képe a rendszerrel együtt nagyított; ez normális |

## Fordítás forrásból
Linuxon (mingw-w64 vagy llvm-mingw): `sudo apt install mingw-w64 make` majd `make windows`.
Windowson (MSYS2 MinGW64): `pacman -S mingw-w64-x86_64-gcc make`, majd `make windows WINCC=gcc WINDRES=windres`.

## Állapot – őszintén
A Windows-változat **valódi Windowson még nem volt tesztelve** hangkártyával és rádióval. Wine alatt, szimulált hanggal (fájlból/fájlba) igazoltan működik: indulás, ablak és kinézet, vízesés, BPSK31/PskDX vétel, Auto RX, adás (a kimenő hang visszadekódolva helyes), rigctld indítás/leállítás és PTT, modelllista a valódi Hamlib 4.6.5-ből, PSK Reporter UDP feltöltés. A **valódi hangkártya-kezelés (WinMM)** és a **soros port** az, amit a tesztelők első körben ellenőrizzenek – lásd TESTING.md.

---

# English summary
**What you get:** `digipan.exe` (single file, no install) and `hamlib\bin\` (Hamlib 4.6.5 Windows tools for CAT/PTT, found and started automatically). Needs Windows 10/11 64-bit.

**Start:** unzip anywhere, run `digipan.exe`. SmartScreen: *More info → Run anyway* (the exe is not code-signed).

**Audio:** allow *desktop apps to access the microphone* in Windows Settings → Privacy, otherwise only silence arrives. Pick the radio's sound card as *Audio input*. Transmit audio goes automatically to the output device with the same name in parentheses (e.g. `Speakers (USB Audio CODEC)`); override with `txdevice=<part of the output name>` in the config file. Set the output volume so the radio's ALC does not move.

**CAT:** *Radio* → PTT = CAT, type `891`, pick Yaesu FT-891, port `COMx` (see Device Manager), baud as in the radio menu, *Apply*.

**Files:** config `%APPDATA%\digipan\config`, log `%USERPROFILE%\digipan_log.adi`.

**Build:** `make windows` (mingw-w64 / llvm-mingw on Linux, or MSYS2 MinGW64: `make windows WINCC=gcc WINDRES=windres`).

**Status:** verified under Wine with simulated audio (file in/out), mock and real Hamlib tools, and a local PSK Reporter listener; **not yet tested on real Windows with a sound card and radio** – testers please check audio (WinMM) and the serial port first.

## Hamlib
The `hamlib` folder contains an unmodified copy of Hamlib 4.6.5 for Windows (LGPL/GPL, see the license files there). Source code and newer versions: https://hamlib.github.io/ and https://github.com/Hamlib/Hamlib
