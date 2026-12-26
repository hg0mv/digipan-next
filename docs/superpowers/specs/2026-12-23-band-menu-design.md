# Band menu: BPSK31 dial frequencies

## Intent
Choose a band from a dropdown and have the radio go to the usual BPSK31 dial frequency, without turning the dial.

## Design (approved)
- A `Band` button in the title strip, left of `TX level`, opens a dropdown.
- Fixed list, USB dial in MHz (IARU Region 1): 160m 1.838, 80m 3.580, 40m 7.040, 30m 10.142, 20m 14.070,
  17m 18.100, 15m 21.070, 12m 24.920, 10m 28.120, 6m 50.290.
- Only the frequency is set, never the radio's mode (USB or DATA depends on the audio wiring).
- With CAT: the radio is tuned (`F <hz>`). A failure is shown to the operator.
- Without CAT: the frequency goes to the log and PSK Reporter dial fields, and the program says that the radio has to be
  tuned by hand.
- No change while transmitting.
- After a change, reports must not use the old dial frequency (cached CAT frequency, pending calls).

## Approaches
- Fixed list (chosen): no settings screen, nothing to set up.
- Editable list: more flexible, but needs an editor and storage. Not until somebody asks.

## Non-goals
Own frequencies, other regions, setting the radio mode.
