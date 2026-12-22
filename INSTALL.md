# DigiPan Next 0.7 – Telepítési útmutató (Ubuntu / Debian)

## Kész program (x86_64), fordítás nélkül
```
sudo apt install libhamlib-utils curl
tar xzf digipan-next-0.7-linux-x86_64.tar.gz
cd digipan-next-0.7-linux-x86_64
./digipan -c HG0MV        # a saját hívójeleddel
```
Ha nem indul el (pl. régebbi disztribúción), fordítsd le a forrásból az alábbiak szerint.

## 1. Szükséges csomagok
```
sudo apt update
sudo apt install build-essential libx11-dev libasound2-dev libhamlib-utils curl
```
- `curl`: a PSK Reporter "Who heard me" lekérdezéshez és a HamQTH hívójel-kereséshez kell.
- `libhamlib-utils`: a rádióvezérléshez (CAT/PTT) kell (`rigctl`, `rigctld`). Ha csak VOX-szal adsz, nem szükséges.

## 2. Fordítás és telepítés
```
tar xzf digipan-next-0.7.tar.gz
cd digipan-next-0.7
make                 # létrejön a ./digipan
sudo make install    # opcionális: /usr/local/bin/digipan
```
Eltávolítás: `sudo make uninstall`. A fordításkor megjelenő figyelmeztetések (misleading indentation, draw_spectrum, format-truncation) ártalmatlanok.

## 3. Indítás
```
digipan -c HG0MV        # a saját hívójeleddel (telepítés nélkül: ./digipan -c HG0MV)
```
Kapcsolók: `-c HÍVÓJEL`, `-l naplófájl` (alap: ~/digipan_log.adi), `-r host:port` külső rigctld-hez, `-r none` rádióvezérlés nélkül.
A beállítások a `~/.config/digipan/config` fájlba mentődnek.

## 4. Hang beállítása
1. Felül az **Audio input** mezőre kattintva válaszd ki a rádió hangkártyáját (pl. USB Audio CODEC, Digirig, SignaLink).
2. A program 8000 Hz-es hangot vár. Ha a listában `plughw:...` eszköz van, azt válaszd – az átkonvertálja a mintavételt.
3. Adás: alapból ugyanarra a hangkártyára megy a hang, mint amiről a vétel jön (**Same as input**). Ha másik kimenet kell, az *Audio input* menü jobb oldali, **OUTPUT (TX)** oszlopában válaszd ki; ilyenkor a gomb alatt „TX out: …” látszik. A **Refresh** gomb újraolvassa a hangkártyák listáját. Hangerőt a rendszer keverőjével (`alsamixer`) állítsd úgy, hogy a rádió **ALC** kijelzője ne mozduljon. Túlvezérlés = sávszennyezés.
4. A rádión: USB (vagy DATA-USB) üzemmód, a hangfeldolgozás (kompresszor, EQ) kikapcsolva.

## 5. Rádióvezérlés (CAT / PTT)
1. Kattints a **Radio** gombra.
2. Írd be a hívójeledet, a **CAT** legyen **On** (ez kell a frekvenciához).
3. A listában keresd meg a rádiótípust (gépeléssel szűr, pl. „ft-891"), válaszd ki.
4. Port: a rádió soros portja (pl. `/dev/ttyUSB0`, a **Next** gombbal lépkedhetsz). Baud: **Default** esetén a Hamlib a rádió saját sebességét használja; ha megadsz egy számot, annak egyeznie kell a rádió CAT RATE menüjével.
5. **PTT**: mivel kapcsoljon adásba a rádió – **VOX**, **CAT** (paranccsal), **RTS** vagy **DTR** (a soros port vonalával; ez CAT nélkül is megy, ilyenkor a program maga nyitja meg a portot).
6. **Keep on: DTR +V / RTS +V**: ha a CAT-illesztő a DTR- vagy RTS-vonalról kapja a tápot, kapcsold be.
7. **Apply**: a program a háttérben elindítja a rigctld-t, és kiírja, hogy a rádió válaszol-e. **Test PTT (1 s)**: egy másodpercre adásba kapcsol.

Ha a port „Permission denied":
```
sudo usermod -aG dialout $USER     # utána ki- és bejelentkezés kell
```
CAT nélkül is használható: a PTT-t VOX-szal vagy kézzel oldd meg.

## 6. Első próba
1. Műantennán próbálj először adni (TX gomb, szöveg, Esc = azonnali leállítás).
2. Vételhez kattints a vízesésen a jelre; az AFC követi az állomást.
3. Mode gomb: BPSK31 → PskDX → PskDX-deep (a PskDX csak másik DigiPan Next-tel működik).

## 7. Hibakeresés
| Tünet | Teendő |
|---|---|
| `alsa/asoundlib.h: No such file` | `sudo apt install libasound2-dev` |
| `X11/Xlib.h: No such file` | `sudo apt install libx11-dev` |
| „Device runs at ... Hz, need 8000" | válassz `plughw:` eszközt |
| „No model list: rigctl not found" | `sudo apt install libhamlib-utils` |
| „PTT FAILED" | rossz port/baud/rádiótípus, vagy a rádió CAT menüje nincs beállítva; próbáld a **Test PTT** gombbal |
| A rádió nem válaszol, pedig minden jónak tűnik | a CAT-illesztő a DTR-ről kap tápot: **Keep on: DTR +V**; Baud: **Default** vagy a rádió menüjében beállított érték |
| Nincs vétel | hangbemenet kiválasztva? `alsamixer`-ben a felvételi szint? |
| Wayland alatt furcsa megjelenés | jelentkezz be „Ubuntu on Xorg" munkamenettel |

Hibát jelezz a TESTING.md szerint (disztró, rádió, interfész, leírás).
