# Iridian Node — project notes for Claude

Iridian Node is a 5-universe DMX512/RDM interface (USB-C or Ethernet, per-port isolated outputs), designed as code in atopile and laid out in KiCad.

**`docs/spec.md` is the source of truth.** Read it before any design work. If the design has to deviate from it (a part swap, a pin change, a new constraint), record the change and the reason in `docs/decisions.md` and tell the user.

## Toolchain

- atopile **0.15.9**, installed with `uv tool install atopile`. Upgrade with `uv tool upgrade atopile`.
  - Do not use the Homebrew tap: it is stuck on 0.15.7, which calls a parts server (`components.atopileapi.com`) that no longer exists.
  - The CLI prints that it is in maintenance mode (replaced by app.atopile.io, 0.16+). It still works. If it starts asking for login, run `ato auth login`.
- KiCad **9** (9.0.9, in `/Applications/KiCad`). Do not upgrade to KiCad 10: atopile 0.15.9 reads and writes the KiCad 9 board format, and a board saved from KiCad 10 makes `ato build` fail ("UnexpectedType in kicad.pcb.Layer field 'tenting'"). The warning "Couldn't install plugin: Could not find KiCad plugin path" is harmless.
- `ato build` builds; `ato build --open` also opens the board in KiCad. The parts picker needs internet access.

## How to work

- Build after every module and fix all errors before moving on. Never leave the project in a non-building state.
- One module per subsystem, in its own `.ato` file, wired together in `main.ato`. Suggested files: `power.ato`, `mcu.ato`, `ethernet.ato`, `dmx_port.ato` (instantiated 5 times), `ui.ato`.
- Check atopile's package registry (`ato add <package>`) before writing a part or reference circuit from scratch, e.g. for the RP2350, W5500 or USB-C.
- Parts must be in JLCPCB stock; prefer JLCPCB Basic/Preferred parts. Note the LCSC part number of every main part in `docs/decisions.md`.
- Follow each chip's datasheet reference circuit, and Raspberry Pi's "Hardware design with RP2350" guide for the processor.

## Design rules that are easy to miss

- USB D+/D− go straight from the USB-C connector (through ESD protection only) to the RP2350. Never through the mode switch. A blank board must enumerate in USB boot mode.
- BOOTSEL button (pulls flash CS low), RESET button on RUN, 3-pin SWD header, test pads on 3.3 V, GND, D+ and D−.
- Every DMX driver-enable (DE) pin has a pull-down so the drivers are off until firmware enables them. A blank board must run from a 0.5 A USB port.
- The firmware must detect the USB-C current advertisement (default / 1.5 A / 3 A), so route the CC lines (with their 5.1 kΩ Rd pull-downs) to RP2350 ADC inputs, via protection if needed. Check the CC voltage thresholds in the USB Type-C specification.
- Every port is isolated on its own (ADM2587E has a built-in isolated supply). Keep the isolation gap clear in the layout.
- RDM needs line bias and termination at the controller end (ANSI E1.20).
- The power mux (TPS2116) chooses between USB 5 V and PoE 5 V. Ethernet mode must run from either.
