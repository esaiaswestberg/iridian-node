# Iridian Node — Hardware Spec v0.2

Dec 7, 2026 · Esaias Westberg

Live version (with block diagram and comments): https://claude.ai/artifact/TeAPphnqqDcXq3XC1yquwu

v0.2 brings the spec in line with the schematic: RP2350B, transceivers on 3.3 V, DP9700-5V PoE module, new RJ45 jack, NC5FAH XLR, and the OLED as a plug-in module. The reason for each change is in [decisions.md](decisions.md).

## Purpose and scope

Iridian Node is a 5-universe DMX512 output interface with RDM. It connects to a computer over USB or Ethernet, one at a time, chosen by a switch. It is the companion hardware for our own lighting design software, and it also works with any Art-Net or sACN software in Ethernet mode.

Version 1 is a bare, assembled PCB for our own use. It is designed so it can be CE-marked and sold later without a redesign. An enclosure is out of scope for v1, but connector placement should suit a standard aluminium enclosure.

## Requirements

| Area | Decision | Notes |
| --- | --- | --- |
| DMX ports | 5 outputs, DMX512-A, 5-pin XLR female | Outputs only; no DMX input |
| RDM | Supported from day one (ANSI E1.20) | Every port needs a transceiver that can switch direction |
| Isolation | Each port galvanically isolated | A fault on one line cannot reach the others or the computer |
| Host link | USB-C or Ethernet, one at a time | Chosen by a slide switch, read at power-up |
| Network protocols | Art-Net 4 and sACN (E1.31) | Works with third-party lighting software |
| USB protocol | Our own protocol | All 5 universes plus RDM; not Enttec-compatible |
| Power | USB-C (1.5 A) in either mode, or PoE in Ethernet mode | PoE: IEEE 802.3af, 13 W class |
| Front panel | One status LED per port, 0.96 inch OLED display | OLED shows mode, IP address and universe mapping. The OLED is a plug-in module, on a Qwiic cable or a 4-pin socket |
| Firmware updates | Over USB from our software, and over the network | The chip's BOOTSEL drag-and-drop mode stays as a recovery fallback |
| Form factor | Bare PCB for v1 | About 125 × 90 mm: XLRs on the front edge, USB-C and RJ45 on the back. The status LEDs sit in a row about 43 mm behind the front edge and the OLED plugs in on a socket or cable, so neither is on the edge in v1 |
| Manufacturing | JLCPCB, fully assembled | Parts chosen from JLCPCB stock. Only the OLED module is bought and plugged in separately |

## Proposed architecture

```
 USB-C ──── USB data ─────────────────────────┐
   │ 5 V                                       │        isolation ┊
   │                                           ▼                  ┊
   │   RJ45 + PoE ──► W5500 ──── SPI ──►   ┌────────┐ ──► DMX 1 · RDM
   │       │ PoE 5 V                       │ RP2350 │ ──► DMX 2 · RDM
   └──► Power mux ──────── 3.3 V ───────►  │        │ ──► DMX 3 · RDM
        (USB or PoE 5 V,                   │        │ ──► DMX 4 · RDM
         3.3 V regulator)                  └────────┘ ──► DMX 5 · RDM
                                            │   ▲   │
                                         OLED  switch  5 status LEDs
```

The RP2350 sits between the two host links and the five ports. Each port has its own isolated RS-485 transceiver, and either USB-C or PoE powers the board.

| Block | Candidate part | Why |
| --- | --- | --- |
| Processor | RP2350B (QFN-80, 48 GPIOs) with 16 MB W25Q128 flash | PIO drives five DMX lines in hardware; flash holds two firmware images and the web page. The design uses 38 GPIOs, eight more than the RP2350A has |
| Ethernet | WIZnet W5500, Link-PP LPJG0926HENL RJ45 jack with PoE magnetics | Hardware TCP/IP stack, proven in open-source Art-Net nodes. The jack brings out the four raw PoE connections the module needs |
| PoE | SDAPO DP9700-5V module, 5 V 2 A out, rectifiers built in | Isolated, and in JLCPCB stock so they can fit it. Its datasheet is thin, so PoE is unproven until the first board; a 0 Ω link lets the module be disconnected, leaving a USB-powered board |
| Power path | TPS2116 power mux, 3.3 V buck regulator | Switches cleanly between USB and PoE 5 V. PoE is used whenever its 5 V is above about 3.7 V |
| DMX ports | ADM2587E isolated RS-485 on the 3.3 V rail, SM712 TVS, Neutrik NC5FAH XLR, a TPS22919 power switch per port | Built-in isolated supply per port; half-duplex for RDM. Each port's supply is switched and off by default, so firmware turns on only as many ports as the power source allows. Two ferrite beads per port filter the isolated supply, as the ADM2587E datasheet recommends for radio emissions. On 3.3 V because the chip's logic inputs need 70 % of its supply, which a 3.3 V processor cannot reach at 5 V |
| RDM line | Bias and termination network per ANSI E1.20: 330 Ω / 150 Ω / 330 Ω | RDM requires the controller to bias the line. Values are scaled for the 3.3 V isolated supply |
| USB | USB-C receptacle, USBLC6-2 ESD protection on the data and CC lines, SMF5.0A TVS diode on VBUS | Native USB on the RP2350; ESD protection for CE. The CC lines go to two ADC inputs so firmware can read the offered current, and a third ADC input reads the VBUS voltage (halved) |
| MAC address | 24AA02E48 EEPROM | Pre-assigned, globally unique MAC |
| Display | 0.96 inch SSD1306 OLED module, 128×64, I²C, on a Qwiic / STEMMA QT connector or a 4-pin socket (GND, VCC, SCL, SDA) | Common and cheap, and plugs in without soldering. Reference module: Soldered 333099 |

Every part above is in JLCPCB stock as of 7 Dec 2026, with LCSC numbers in [decisions.md](decisions.md). Two stocks are small: the DP9700-5V (128) and the NC5FAH (249).

## Firmware and protocols

Firmware is written in C on the Raspberry Pi Pico SDK. One core handles the host link and the other handles DMX and RDM timing, so network or USB traffic never disturbs the output.

- **DMX output:** five PIO state machines generate the signal at 250 kbaud, with a break of at least 92 µs and a mark-after-break of at least 12 µs. A full 512-channel frame refreshes at about 44 Hz per universe.
- **RDM:** discovery, GET and SET per port. RDM is reachable over the USB protocol and over Art-Net (ArtTodRequest, ArtTodData and ArtRdm).
- **USB protocol:** a vendor-specific USB class with bulk endpoints. Frames carry a universe number, DMX data, RDM requests and replies, status, and update commands. Full load is about 113 KB/s, well inside USB full-speed.
- **Ethernet:** DHCP with a static-IP fallback, Art-Net 4 (ArtPoll, ArtDmx, ArtAddress) and sACN with multicast subscription per universe. A small built-in web page shows status and settings.
- **Signal loss:** if the host goes silent, each port holds the last frame, fades to blackout, or stops sending DMX. This is a setting, and the default is to hold.
- **Updates:** a new image is written to a spare flash slot and only activated once its checksum passes, so a failed update can't leave the board unusable.

### First flash and recovery

The first firmware goes in over the same USB-C port. With blank flash, the RP2350's built-in boot ROM starts in USB boot mode, and the board appears as a drive and to `picotool`. No extra chip or programmer is needed. The hardware must allow for this:

- USB-C data lines wired straight to the RP2350's USB pins, never routed through the USB/Ethernet switch or any other part.
- A BOOTSEL button that pulls the flash chip-select low during reset, so a board with bad firmware can be forced back into USB boot mode.
- A RESET button on the RP2350's RUN pin.
- A 3-pin SWD header (SWCLK, SWDIO, GND) for debugging and as a second way in.
- Test pads on 3.3 V, GND, the USB data lines, VBUS, the 5 V rail and the PoE output, for checking boards on arrival.
- A blank board must start safely from a 0.5 A USB port: every DMX port has its own power switch that is off until firmware turns it on (a pull-down on every enable pin), and the DMX drivers stay disabled as well (a pull-down on every driver-enable pin). The W5500 is held in reset and deselected by resistors until firmware takes over. With all ports off, only the processor, flash and the idle W5500 draw current.

## Manufacturing, verification and compliance

The first order is 5 fully assembled boards from JLCPCB, on 4 layers. The design is code in atopile, with layout and checks in KiCad.

Before ordering, the design must pass:

1. KiCad's electrical rules check (ERC) and design rules check (DRC) with zero errors.
2. JLCPCB's manufacturing limits, and a check of every footprint against its datasheet.
3. SPICE simulation of the power stages and the DMX line drivers with termination.
4. Host-side tests of the protocol parsing and the DMX timing logic.

On arrival, each board is tested for:

1. Correct supply voltages before the processor is powered.
2. DMX timing, checked with a logic analyser.
3. All 5 ports driving a real fixture.
4. RDM discovery.
5. Both host modes.

Plan for a second board revision.

CE marking is not done for v1, but the design follows the rules it will need: the EMC Directive (with EN 55032 and EN 55035), RoHS, and ESD protection on every connector. All parts must be RoHS-compliant.

## Power budget and decisions

Typical draw with all five ports on is about 0.54 A at 5 V in USB mode and 0.63 A in Ethernet mode (the ADM2587E datasheet gives typical figures only at 3.3 V, so measure the real maximum on the first boards). That fits a 1.5 A USB-C port and the PoE module, but not a 0.5 A USB 2 port. Each port can be switched off, at about 90 mA per port at the 5 V rail, so firmware can run fewer ports from a weaker source.

Everything runs from the 3.3 V rail, through a buck regulator taken as 90 % efficient. The table gives each load as current drawn from the 5 V rail.

| Load (at the 5 V rail) | USB mode | Ethernet mode | Basis |
| --- | --- | --- | --- |
| 5 × ADM2587E at full load | 460 mA | 460 mA | 125 mA each at 3.3 V into 54 Ω ([datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/adm2582e-2587e.pdf)), 625 mA in total |
| W5500 | ~10 mA | ~100 mA | 132 mA at 3.3 V, 13 mA powered down ([WIZnet](https://docs.wiznet.io/Product/ioModule/W5500-io)) |
| RP2350 and flash | ~40 mA | ~40 mA | Estimate, to measure on the prototype |
| OLED and 5 LEDs | ~35 mA | ~35 mA | Estimate |
| **Total** | **~0.54 A** | **~0.63 A** | |
| Available | 1.5 A (USB-C) | 2 A (DP9700-5V, 10 W at 25 °C) or 1.5 A (USB-C) | |

The 3.3 V regulator (TLV62569, 2 A) carries about 0.86 A at worst.

With RDM the controller end of the line is terminated too, so the load is close to the datasheet's 54 Ω case.

- **USB power:** for all five ports the board needs a USB-C source that offers 1.5 A. Firmware reads the advertised current, turns on only the ports the source can feed, and warns on the OLED and in our software when only 0.5 A is offered.
- **Ethernet power:** Ethernet mode runs from PoE or from USB-C. With both connected, the board runs from PoE.
- **Layout:** about 125 × 90 mm. Five [Neutrik NC5FAH](https://neutrik.com/product/nc5fah) XLRs sit at 23 mm centres on the front edge; USB-C and RJ45 go on the back. The status LEDs are in a row behind the port circuits (about 43 mm from the front edge), and the OLED is a plug-in module on its socket or on a Qwiic cable. An enclosure would need light pipes or a window for the LEDs and would carry the OLED in its front panel. The NC5FAH is used because JLCPCB does not list its successor, the NC5FAH1; check that the two share a footprint before a later switch. The PoE module takes 56 × 19 mm of board, so the 125 × 90 mm outline is to be confirmed in layout.
- **OLED:** 0.96 inch SSD1306 module at I²C address 0x3C, on the Qwiic connector (keyed, 3.3 V) or the 4-pin socket. For the socket, check the module's pin order (GND, VCC, SCL, SDA) first; some swap GND and VCC. Fit one display only.
- **Default universes:** 1–5 for both Art-Net and sACN, changeable from our software and the web page.
- **Merging:** single source per port in v1. HTP/LTP merging of two sources can come later as a firmware update.
- **USB IDs:** a free product ID from [Raspberry Pi](https://github.com/raspberrypi/usb-pid) under vendor ID 0x2E8A.
- **Other identifiers:** an [Art-Net OEM code](https://art-net.org.uk/) from Artistic Licence, an ESTA manufacturer ID for RDM (process still to check), and a pre-assigned MAC address from a 24AA02E48 EEPROM.
