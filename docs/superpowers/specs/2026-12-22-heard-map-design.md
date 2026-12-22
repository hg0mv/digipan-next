# Map of the stations that heard me

## Intent
The "Who heard me" list shows calls and distances; a map shows at a glance where the signal went.
The user knows FT-8 Next's own offline map and wants the same kind of thing here (approved 2026-12-22).

## Goals
- **Map** button in the PSK Reporter window opens a map view inside the program window.
- Own drawing, offline; data: Natural Earth (public domain), the file FT-8 Next uses, compiled into the program.
- Azimuthal equidistant projection centred on the own locator (true bearing and distance), with distance rings; a button switches to a plain world map.
- One dot per receiver (its newest report) with its call; colour shows the SNR. Hovering shows call, locator, km, bearing, SNR, UTC, kHz.
- Wheel zooms, drag pans, **Refresh** (PSK Reporter's 5 minute limit applies), time range button, Esc / Close returns to the PSK Reporter window.

## Non-goals (first version)
Filled continents, day/night shading, stations I hear, opening pskreporter.info.

## Approaches
1. Open the pskreporter.info map in a browser: little code, but not an own map and needs the web page.
2. **Own outline map (chosen):** works the same on Linux and Windows with the existing line drawing.
3. Own filled map with day/night: needs polygon filling in the Windows layer; left for later.

## Left to the builder
Colours, label decluttering, ring spacing, initial zoom (fit the receivers). Without a locator the world map is shown with a hint.
