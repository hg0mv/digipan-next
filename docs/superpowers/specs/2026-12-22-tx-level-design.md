# TX level (ALC): automatic and manual

Status: approved on 2026-12-22.

## Intent
Set the transmit audio level so that the radio's ALC does not act (clean signal, no
splatter) at nearly full power, without using the system mixer. Same behaviour as the
TX level wizard of SSTV Next (taken over from FT-8 Next).

## Behaviour
- **TX level** button in the title strip next to **Size**; opens a dialog.
- **Automatic** (needs CAT): steady tone on the tuned frequency, raised in 1 dB steps
  while ALC, RF power and SWR are read through rigctld; stops just below the point
  where the ALC acts.
- **Manual**: slider, `<` `>` buttons, arrow keys, mouse wheel, live meters when CAT
  is available. Works without CAT (watch the radio's meter).
- Range -40 .. +6 dB; 0 dB = the present fixed level (half of full scale). Default 0.
- **Apply** saves one value (config `txlevel`), used for PSK31 and PskDX.
- Safety: Esc stops the tone at once, SWR above 3 stops, the tone has a time limit,
  and the PTT release rules of a normal transmission apply.

## Approaches
1. Take over the SSTV Next wizard (chosen): `txlevel.c/h` unchanged, dialog written
   for DigiPan's UI. Uniform across the programs.
2. Slider only: less than asked (no automatic setting).
3. Drive the system mixer: separate code for ALSA and Windows, changes a setting
   outside the program.

## Non-goals
RX level / AGC, per-band or per-mode levels, mixer control.

## Left to the builder
Dialog layout, internal naming, test structure.
