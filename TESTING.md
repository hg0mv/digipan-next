# Visszajelzés és tesztlista / Feedback and test checklist

Kérlek jelezd / please report: Linux disztró+verzió, rádió típusa, hangkártya/interfész (pl. Digirig, SignaLink), mód.

## Alap (BPSK31)
- [ ] Lefordul, elindul, a hangbemenet kiválasztható
- [ ] Vétel: szöveg dekódolva, AFC követi az állomást, több csatorna (Add ch) működik
- [ ] Radio dialógus: a típusod szerepel, CAT frekvencia kiolvasható
- [ ] Adás: PTT be/ki rendben, a TX kikapcsol a szöveg végén (Auto TX), Esc leállít, a PTT SOHA nem ragad be
- [ ] Hangszint: ALC nem mozdul, a jel tiszta másik vevőn/waterfallon
- [ ] Makrók (F1–F8), törlés gombok, ADIF napló importálható a naplóprogramodba (frekvencia, mód, sáv helyes?)

## PskDX (csak két DigiPan Next között)
- [ ] Mode → PskDX; a másik oldal is ugyanabban a módban van, ugyanazon a hangfrekvencián (±12 Hz-en belül rázár)
- [ ] Adás: TX gomb, szöveg, Enter; a másik oldal dekódolja? Mennyi a kijelzett SNR (dB)?
- [ ] Gyenge jel: mekkora SNR-nél még dekódol a PskDX, és a PskDX-deep? Hasonlítsd BPSK31-hez ugyanazon az úton.
- [ ] Hibás keret `[?]` gyakorisága; téves rázárás zajra (kimenet üres kell legyen)

## Ismert korlátok
Esc-nél PskDX adás hirtelen áll le; nincs automatikus csatornakeresés; óraeltérés >±100 ppm nem tesztelt; csak 8 kHz-es hangeszköz (plughw: használható).

## PSK Reporter
- [ ] Lokátor megadva, Upload spots: ON; az első próbához kapcsold be a `pskrtest=1`-et a konfigban
- [ ] Néhány perc múlva az analysis oldalon (https://pskreporter.info/cgi-bin/psk-analysis.pl) megjelennek a jelentéseid? Helyes hívójel, frekvencia (dial + hangfrekvencia), SNR?
- [ ] Éles üzemben (pskrtest=0) a pskreporter.info térképén látszol vevőként?
- [ ] Who heard me: megjelenik a lista, reálisak a távolságok?
- [ ] Téves hívójelek (hibásan dekódolt szöveg miatt)? Jelezd, milyen volt.


## Windows-specifikus ellenőrző lista / Windows checklist
- [ ] A `digipan.exe` elindul (SmartScreen: További információ → Futtatás mégis)
- [ ] Mikrofon-hozzáférés bekapcsolva; az Audio input listában megjelenik a rádió hangkártyája; a vízesés él
- [ ] Vétel: BPSK31 jelek dekódolása, Auto RX csatornák nyílnak
- [ ] Adás műantennára: a hang a **helyes** kimenetre megy (rádió ALC/teljesítmény reagál); ha nem: `txdevice=` a konfigban (%APPDATA%\digipan\config)
- [ ] Az adás vége nincs elvágva (az utolsó betű is kimegy a PTT elengedése előtt)
- [ ] Radio: a modelllista betöltődik, a COM-port megtalálható (Next gomb), Apply után „CAT OK", PTT működik, kilépéskor a rigctld.exe nem marad a Feladatkezelőben
- [ ] A kép éles/olvasható a saját képernyőfelbontásodon és nagyításán (kis laptop: az ablak elfér-e)
- [ ] Windows verzió, a hangeszköz neve, a COM-port típusa (Silicon Labs, FTDI…) a visszajelzésben


## 0.5 újdonságok / New in 0.5
- [ ] Hívójelre kattintás a vett szövegben kitölti a Call mezőt; a rossz szavakra (nem hívójel) nem történik semmi
- [ ] Lookup: jobb kattintás a gombon, HamQTH-felhasználó + jelszó (vagy API-kulcs) → Name és QTH kitöltődik (sárga), kiírja az országot és a távolságot
- [ ] Hibás jelszó / nincs hálózat / ismeretlen hívójel érthető üzenetet ad
- [ ] Fázisszkóp: tiszta BPSK31 jelnél két pont-felhő a vízszintes tengelyen; az AFC-sáv a jel körül kicsi
- [ ] Colors gomb: a három színskála váltható, újraindítás után megmarad
- [ ] Szövegmezők: nyilak, Home/End, Delete, kattintás a mezőben
