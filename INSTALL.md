# DigiPan Next 0.5 – Telepítési útmutató (Ubuntu / Debian)

## 1. Szükséges csomagok
```
sudo apt update
sudo apt install build-essential libx11-dev libasound2-dev libhamlib-utils curl
```
- `curl`: a PSK Reporter "Who heard me" lekérdezéshez és a HamQTH hívójel-kereséshez kell.
- `libhamlib-utils`: a rádióvezérléshez (CAT/PTT) kell (`rigctl`, `rigctld`). Ha csak VOX-szal adsz, nem szükséges.

## 2. Fordítás és telepítés
```
tar xzf digipan-next-0.5.tar.gz
cd digipan-next-0.5
make                 # létrejön a ./digipan
sudo make install    # opcionális: /usr/local/bin/digipan
```
Eltávolítás: `sudo make uninstall`. A fordításkor két figyelmeztetés (misleading indentation, draw_spectrum) ártalmatlan.

## 3. Indítás
```
digipan -c HG0MV        # a saját hívójeleddel (telepítés nélkül: ./digipan -c HG0MV)
```
Kapcsolók: `-c HÍVÓJEL`, `-l naplófájl` (alap: ~/digipan_log.adi), `-r host:port` külső rigctld-hez, `-r none` rádióvezérlés nélkül.
A beállítások a `~/.config/digipan/config` fájlba mentődnek.

## 4. Hang beállítása
1. Felül az **Audio input** mezőre kattintva válaszd ki a rádió hangkártyáját (pl. USB Audio CODEC, Digirig, SignaLink).
2. A program 8000 Hz-es hangot vár. Ha a listában `plughw:...` eszköz van, azt válaszd – az átkonvertálja a mintavételt.
3. Adás: a program a kiválasztott eszközre játssza a hangot. Hangerőt a rendszer keverőjével (`alsamixer`) állítsd úgy, hogy a rádió **ALC** kijelzője ne mozduljon. Túlvezérlés = sávszennyezés.
4. A rádión: USB (vagy DATA-USB) üzemmód, a hangfeldolgozás (kompresszor, EQ) kikapcsolva.

## 5. Rádióvezérlés (CAT / PTT)
1. Kattints a **Radio** gombra.
2. Írd be a hívójeledet, a PTT legyen **CAT (Hamlib rigctld)**.
3. A listában keresd meg a rádiótípust (gépeléssel szűr, pl. „ft-891"), válaszd ki.
4. Port: a rádió soros portja (pl. `/dev/ttyUSB0`, a **Next** gombbal lépkedhetsz), Baud: a rádió CAT sebessége (FT-891 gyárilag 4800, a menüben állítható).
5. **Apply**: a program elindítja a rigctld-t, és kiírja, hogy a rádió válaszol-e.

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
| „PTT FAILED" | rossz port/baud/rádiótípus, vagy a rádió CAT menüje nincs beállítva |
| Nincs vétel | hangbemenet kiválasztva? `alsamixer`-ben a felvételi szint? |
| Wayland alatt furcsa megjelenés | jelentkezz be „Ubuntu on Xorg" munkamenettel |

Hibát jelezz a TESTING.md szerint (disztró, rádió, interfész, leírás).
