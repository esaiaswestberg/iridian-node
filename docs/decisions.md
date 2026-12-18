# Design decisions and deviations

Log of decisions made while implementing `docs/spec.md`, newest first. Record part numbers (with LCSC numbers), deviations from the spec, and the reason for each.

| Date | Area | Decision | Reason |
| --- | --- | --- | --- |
| 2026-12-07 | UI | Added a Qwiic / STEMMA QT connector (JST SM04B-SRSS-TB: GND, 3.3 V, SDA, SCL) beside the 4-pin OLED socket, on the same I²C bus | Lets a ready-made display plug in on a ready-made cable with no soldering, and the connector is keyed so the pin-order risk of the socket goes away. Reference display: Soldered 333099 (0.96" 128×64 SSD1306, address 0x3C, 3.3 V over Qwiic). Fit a display on one connector only |
| 2026-12-07 | Spec | `docs/spec.md` updated to v0.2 to match every deviation below | Asked for by the owner. The live artifact linked from the spec was updated to match |
| 2026-12-07 | Power | **Deviation:** PoE module is SDAPO DP9700-5V (5 V, 2 A, 802.3af, 1.5 kV isolated, through-hole SIP 56 × 19 mm, 14 mm tall), not the Silvertel Ag9905 | The Ag9905 has no JLCPCB stock in any variant, and the owner wants JLCPCB to fit the module without waiting for sourcing. The DP9700-5V is in stock (128). Its datasheet is thin: no minimum load, PoE class or noise figures, so PoE is unproven until the first board |
| 2026-12-07 | Power | 0 Ω 1206 link (`power.poe.link`) between the DP9700 output and the TPS2116 | If the module misbehaves, removing the link leaves a board that runs from USB only (Ethernet data still works). The mux gives PoE priority, so a bad PoE supply would otherwise be chosen over USB |
| 2026-12-07 | Power | DP9700 output: 330 µF 16 V electrolytic at the module, 10 µF ceramic after the link. No series inductor, no input TVS | Values from the datasheet's filter figure; the inductor is optional. The SMAJ58A was removed: the module input is now unrectified (either polarity), and the datasheet claims built-in surge protection |
| 2026-12-07 | Ethernet | RJ45 is Link-PP LPJG0926HENL (replaces HanRun HY931147C) | The DP9700 has its own bridge rectifiers and needs the raw cable-side centre taps (VC1–VC4), which this jack brings out. The HY931147C only gave rectified V+ / V−. It is a gigabit jack: pairs 1 and 2 carry 10/100, pairs 3 and 4 are left open on the chip side. The 75 Ω / 1 nF termination is inside the jack. Pair polarity is marked in its datasheet, which settles the old open point |
| 2026-12-07 | DMX | **Deviation:** the ADM2587E runs from 3.3 V, not 5 V | Its logic thresholds are 0.3 / 0.7 × VCC. At 5 V a high needs 3.5 V, which a 3.3 V RP2350 output cannot give. Datasheet supply current is about 125 mA per port at 3.3 V with a 54 Ω load (98 mA at 5 V), so the 3.3 V rail now carries about 0.9 A worst case; the TLV62569 is rated 2 A. See "Power budget" below |
| 2026-12-07 | DMX | RDM bias and termination: 330 Ω to the isolated 3.3 V, 150 Ω across the pair, 330 Ω to isolated ground | E1.20's example values assume 5 V. These give 122 Ω termination and about 303 mV idle bias (273 mV at 3.0 V), above the 245 mV minimum |
| 2026-12-07 | DMX | DE and /RE tied together on one `dir` pin with a 4.7 kΩ pull-down; RxD has a 10 kΩ pull-up | Driver off until firmware enables it. 4.7 kΩ (not 10 kΩ) keeps margin against RP2350-A2 pad leakage (erratum E9). RxD floats while the receiver is disabled |
| 2026-12-07 | DMX | **Deviation:** XLR is Neutrik NC5FAH, not NC5FAH1 | NC5FAH1 is not in the JLCPCB library. Neutrik lists NC5FAH1 as the successor with the same PCB pattern; confirm before ordering. Stock is low (249) |
| 2026-12-07 | DMX | XLR pin 1 goes to the port's isolated ground; the shell contact goes to a `chassis` net shared with the RJ45 shield | Keeps each port isolated. `chassis` joins logic ground through 1 nF / 2 kV ‖ 1 MΩ at the RJ45 |
| 2026-12-07 | Ethernet | *(Superseded by the LPJG0926HENL entry above.)* RJ45 is HanRun HY931147C (magnetics, LEDs and both PoE bridges built in). **The two MB6S bridges are removed** | One part instead of jack + 2 bridges. The jack's V+ / V− pins feed the Ag9905 directly |
| 2026-12-07 | Ethernet | W5500 circuit copied from WIZnet "W5500-Ref-RJ45WithMag" rev C; PMODE pins left open (auto-negotiation) | Datasheet reference circuit |
| 2026-12-07 | Ethernet | MAC EEPROM is 24AA02E48T-I/OT (SOT-23-5) on the OLED's I²C bus, address 0x50 | Same chip as the spec, in the package JLCPCB stocks |
| 2026-12-07 | UI | **Deviation:** the OLED is a plug-in 0.96" SSD1306 I²C module on a 4-pin socket (GND, VCC, SCL, SDA), not a bare panel | JLCPCB has no bare SSD1306 panel it can assemble; a bare panel also needs a FPC connector and charge-pump parts. Some modules swap GND and VCC: check before plugging in |
| 2026-12-07 | UI | Mode switch MSK12C02 to ground with a 10 kΩ pull-up, read on GPIO31. It carries no USB signal | CLAUDE.md rule: USB D+/D− never go through the mode switch |
| 2026-12-07 | MCU | GPIO map fixed (see the header of `main.ato`): DMX on GPIO0–14 (TX, DIR, RX per port), W5500 on SPI0 GPIO16–21, I²C0 on GPIO24–25, LEDs GPIO26–30, mode GPIO31, `poe_active` GPIO32 | Three consecutive pins per port suit one PIO program per port. GPIO15, 22, 23, 33–39 and 42–47 are free |
| 2026-12-07 | Toolchain | Ethernet module is named `EthernetW5500` | `Ethernet` clashes with an atopile standard-library name and the build fails |
| 2026-12-07 | Toolchain | `parts/WIZNET_W5500` and `parts/SEMTECH_SM712_TCT` hand-edited | The generated W5500 tied all reserved pins together (pin 23 must be grounded, 38–42 left open); the generated SM712 tied both line pins together |
| 2026-12-07 | MCU | **Deviation:** processor is RP2350B (QFN-80, 48 GPIOs), not RP2350A | The spec's signals need 31–32 GPIOs and the RP2350A has 30. Same core, flash, crystal and regulator circuit; leaves about 16 GPIOs spare |
| 2026-12-07 | Toolchain | After swapping a part that keeps its designator, rebuild from an empty board file and compare pad nets | Changing U5 from QFN-60 to QFN-80 in place left wrong nets on the MCU pads in `layouts/default/default.kicad_pcb`; a clean build was correct. The board file was regenerated (it had no placement or routing) |
| 2026-12-07 | MCU | QSPI_SS 10 kΩ pull-up is fitted (the Raspberry Pi guide marks it do-not-fit) | Harmless with the 1 kΩ BOOTSEL resistor, and lets a second-source flash power up deselected |
| 2026-12-07 | MCU | CC1 → GPIO40 (ADC0), CC2 → GPIO41 (ADC1) | Only GPIO40–47 are ADC-capable on the RP2350B |
| 2026-12-07 | MCU | Core regulator, crystal, USB and BOOTSEL circuits copied from "Hardware design with RP2350" release 3 (Aug 2026) | Raspberry Pi says to use exactly these parts and values |
| 2026-12-07 | Power | CC lines reach the ADC through 10 kΩ series resistors; second USBLC6-2SC6 on CC1/CC2 | Limits clamp-diode current if CC is shorted to VBUS; ESD on every connector pin |
| 2026-12-07 | Power | TPS2116 in priority mode: PoE on VIN1 (priority), USB on VIN2, PR1 divider 33 kΩ / 10 kΩ (switch at ≈ 4.3 V; changed to 12.4 kΩ, ≈ 3.7 V, in the review rework below) | With both connected the board runs from PoE and takes nothing from the computer |
| 2026-12-07 | Power | TPS2116 ST pin exposed as `poe_active` (10 kΩ pull-up to 3.3 V), on GPIO32 | Lets firmware skip the "0.5 A only" warning when on PoE |
| 2026-12-07 | Power | *(Superseded by the DP9700-5V entry above.)* PoE module is Ag9905-MT, not Ag9905M | Same footprint and ratings (5 V, 9 W, 1.8 A). MT adds thermal protection and is the only gull-wing 5 V variant with an LCSC listing. **JLCPCB stock is 0 for every Ag9905 variant** — must be consigned, pre-ordered or hand-fitted |
| 2026-12-07 | Power | *(Superseded.)* Ag9905 external parts per datasheet V3.5: SMAJ58A, 100 µF + 10 µF output. (The 2 × MB6S bridges first fitted were removed, see the Ethernet entry above) | Required by the module |
| 2026-12-07 | Power | 3.3 V buck is TLV62569 (2 A), 2.2 µH, FB 453 kΩ / 100 kΩ → 3.32 V, 6.8 pF feed-forward | Datasheet reference values. Load is now about 0.9 A worst case (was 0.25 A before the DMX ports moved to 3.3 V) |
| 2026-12-07 | Toolchain | Passives are pinned with `lcsc_id` instead of value + package | The 0.15.9 parts picker ignores the requested package (asked for 0402, got 0201/0603/1206) |
| 2026-12-07 | Toolchain | No registry packages used; every part is local under `parts/` | `ato add` fails: the registry host `packages.atopileapi.com` no longer resolves |
| 2026-12-07 | Toolchain | atopile 0.15.9 via uv, not Homebrew | Homebrew tap is stale; its parts server is gone |

## Main parts

Stock checked on jlcpcb.com on 2026-12-07. "Basic" means no extended-part fee.

| Part | Use | LCSC | JLCPCB type | Stock |
| --- | --- | --- | --- | --- |
| Raspberry Pi RP2350B (QFN-80) | Processor | C42415655 | Extended | 6 751 |
| Winbond W25Q128JVSIQ | 16 MB QSPI flash | C97521 | Basic | 78 204 |
| Abracon ABM8-272-T3 | 12 MHz crystal | C20625731 | Extended | 3 136 |
| Abracon AOTA-B201610S3R3-101-T | 3.3 µH core-regulator inductor | C42411119 | Extended | 1 652 |
| Korean Hroparts TYPE-C-31-M-12 | USB-C receptacle, 16 pin | C165948 | Extended | 352 109 |
| ST USBLC6-2SC6 (× 2) | ESD on D+/D− and on CC1/CC2 | C7519 | Extended | 19 986 |
| SDAPO DP9700-5V | PoE module, 5 V 2 A (through-hole) | C5380091 | Extended | **128** |
| UNI-ROYAL 1206W4F0000T5E | 0 Ω link, PoE output | C17888 | Basic | 1 785 110 |
| jieerrui RVT16V330M6X8 | 330 µF 16 V electrolytic, PoE output | C47023104 | Extended | 121 748 |
| TI TPS2116DRLR | Power mux | C3235557 | Extended | 46 928 |
| TI TLV62569DBVR | 3.3 V buck, 2 A | C141836 | Extended | 296 921 |
| Sunlord SWPA4030S2R2MT | 2.2 µH buck inductor | C36409 | Extended | 15 026 |
| XKB TS-1187A-B-A-B (× 2) | BOOTSEL and RESET buttons | C318884 | Basic | 430 762 |
| BOOMELE 2.54-1*3P | SWD header (through-hole) | C49257 | Extended | 387 293 |
| WIZnet W5500 | Ethernet controller | C32843 | Extended | 22 771 |
| Link-PP LPJG0926HENL | RJ45 with magnetics, LEDs, PoE centre taps (through-hole) | C22457393 | Extended | 1 033 |
| YXC X322525MOB4SI | 25 MHz crystal, 12 pF load | C9006 | Basic | 334 000 |
| Murata BLM18PG121SN1D | Ferrite bead, W5500 analogue supply | C14709 | Basic | 1 481 888 |
| Microchip 24AA02E48T-I/OT | MAC address EEPROM | C38987 | Extended | 2 589 |
| Analog Devices ADM2587EBRWZ-REEL7 (× 5) | Isolated RS-485 transceiver | C12081 | Extended | 11 710 |
| Semtech SM712.TCT (× 5) | DMX line TVS | C12067 | Extended | 14 489 |
| TI TPS22919DCKR (× 5) | Power switch per DMX port | C2149796 | Extended | 38 900 |
| Murata BLM15HD182SN1D (× 10) | Ferrite beads on each ADM2587E isolated supply, 1.8 kΩ at 100 MHz | C76888 | Extended | 184 000 |
| MDD SMF5.0A | TVS diode on USB VBUS | C193402 | Extended | 406 000 |
| UNI-ROYAL 1206W4F1004T5E (× 2) | 1 MΩ 1206 (200 V), shield networks | C17927 | Basic | 2 083 117 |
| Neutrik NC5FAH (× 5) | 5-pin XLR female (through-hole) | C368501 | Extended | **249** |
| NationStar NCD0603G1 (× 5) | Green status LED, 0603 | C84267 | Extended | 697 780 |
| BOOMELE 2.54-1*4P female | OLED module socket (through-hole) | C2718488 | Extended | 129 267 |
| SHOU HAN MSK12C02 | Mode slide switch | C431540 | Extended | 247 633 |
| JST SM04B-SRSS-TB(LF)(SN) | Qwiic display connector | C160404 | Extended | 17 705 |

Passives (all Basic unless noted): 0402 1 % resistors C25744 (10 kΩ), C25905 (5.1 kΩ), C11702 (1 kΩ), C25741 (100 kΩ), C25779 (33 kΩ), C26083 (1 MΩ), C25105 (33 Ω), C25100 (27 Ω, extended), C27009 (453 kΩ, extended); capacitors C1525 (100 nF 0402), C23733 (4.7 µF 0402), C52923 (1 µF 0402), C1548 (15 pF 0402), C1576 (6.8 pF 0402, preferred extended), C1779 (4.7 µF 0805), C15850 (10 µF 0805), C45783 (22 µF 0805), C53987 (4.7 nF 0603). Added for Ethernet, DMX and UI: resistors C25104 (330 Ω 0402), C25900 (4.7 kΩ 0402), C25120 (49.9 Ω 0402), C25077 (10 Ω 0402), C11692 (12.4 kΩ 0402, extended), C23138 (330 Ω 0603), C17471 (150 Ω 0805); capacitors C15195 (10 nF 0402), C1532 (22 nF 0402), C1549 (18 pF 0402), C93654 (6.8 nF 0402, extended), C9196 (1 nF 2 kV 1206).

## Power budget (revised estimate)

The spec's budget assumed the DMX ports on 5 V. With them on 3.3 V everything except the mux runs through the buck. Datasheet figures, buck efficiency taken as 90 %:

| Load on 3.3 V | Current |
| --- | --- |
| 5 × ADM2587E, driving a terminated line | 5 × 125 mA = 625 mA |
| W5500, 100BASE-TX | 132 mA |
| RP2350, flash, OLED, LEDs | about 100 mA |
| **Total** | **about 0.86 A at 3.3 V → about 0.63 A at 5 V** |

The spec (v0.2) carries the same figures per mode. This is close to the original 0.66 A estimate, so the PoE module (2 A) and a 1.5 A or 3 A USB-C source are fine. From a 0.5 A USB port the firmware must limit how many ports drive at once.

## Open points for review

- **Blank-board current (must be measured):** the ADM2587E's isolated converter runs whenever VCC is present, even with the driver off, and the datasheet gives no figure for that state. Five idle ports plus the W5500 in reset must stay under 0.5 A. If the first board fails this, the fix is a load switch on the DMX supply.
- **DP9700-5V is unproven:** its datasheet gives no minimum load, PoE class or noise data. Check on the first board: does a PoE switch detect and power it, does it stay powered with the DMX drivers idle, and is the 5 V ripple acceptable (the datasheet allows 200 mV p-p; add the optional 0.33–3.3 µH inductor if needed). Fallback: remove the 0 Ω link and power from USB.
- **DP9700-5V stock is 128** from one small maker; fine for prototypes, thin for production.
- **LPJG0926HENL is rated 0–70 °C.**
- **Status LED brightness:** the green LED's forward voltage is 2.6–3.6 V; from 3.3 V through 330 Ω it may be dim.
- **No USB current limit** between VBUS and the mux other than the TPS2116's own limit.
- **Core-regulator inductor rotation:** the footprint is right, but JLCPCB decides how the part is rotated when placed. Before ordering, check in their placement preview that the AOTA inductor's dot is at pad 2 (the +1V1 end).
- **Isolation keep-outs to draw in layout:** around DP9700 pins 1–4 and the jack's VC1–VC4 pins, and under each ADM2587E.

## Footprint checks

Checked on 2026-12-07 against each manufacturer's drawing. Pad positions were compared number by number; no errors were found and no footprint was changed.

| Part | Checked | Result |
| --- | --- | --- |
| JST SM04B-SRSS-TB (Qwiic) | Pin 1 position, pad pitch, mounting tabs | Matches JST's drawing: circuit 1 at the left with the solder tails up. Pin order on the board is GND, 3.3 V, SDA, SCL |
| SHOU HAN MSK12C02 (mode switch) | Pin spacing (3.0 / 1.5 mm), common pin, pegs, shell pads | Matches. Pin 2 is the common, as wired. Shell pad pitch is 0.1 mm off the drawing, within pad size |
| Neutrik NC5FAH (XLR) | All 8 holes against the "PCB layout (component side)" drawing | All positions match to 0.01 mm, not mirrored. Pads 6 and 7 are the two Ø1.6 mm retention pegs and stay unconnected |
| Link-PP LPJG0926HENL (RJ45) | All 20 pins, 2 pegs, hole sizes, LED polarity | All positions and drill sizes match the suggested layout. LED anodes are pins 15 and 17, as wired |
| SDAPO DP9700-5V (PoE) | Pin pitch, 30.48 mm gap between the pin groups, hole size | Matches. The 6 + 4 pin grouping means it cannot be fitted backwards |
| XKB TS-1187A (buttons) | Pad positions, which pads are joined inside | Matches. A–B and C–D are joined; the switch is between the pairs, and the design uses A and D |
| Abracon AOTA-B201610S3R3 (inductor) | Land pattern, dot position | Land pattern matches exactly. The dot is at pad 2, which is wired to +1V1 as in Raspberry Pi's layout (hardware guide figure 4) |
| Abracon ABM8-272-T3 (12 MHz crystal) | Pad numbering, crystal on pads 1 / 3 | Matches. Pads 2 and 4 are ground. Pad pitch is 0.1 mm wider than recommended, within pad size |
| YXC X322525MRB4SI (25 MHz crystal; replaced by X322525MOB4SI in the review rework, same 3.2 × 2.5 mm pad pattern and pad numbering) | Pad numbering, crystal on pads 1 / 3 | Matches. Pads 2 and 4 are ground. Pad pitch is 0.2 mm wider than recommended, still covering the part's terminals |

### ICs and remaining parts

Checked on 2026-12-07. For each part: the pin numbers in the design against the datasheet's pin table, the direction the pins are numbered in the footprint, and the pad sizes against the package drawing. No errors were found and nothing was changed.

| Part | Checked | Result |
| --- | --- | --- |
| RP2350B (QFN-80) | Raspberry Pi's recommended footprint (datasheet figure 146) | Matches: 0.4 mm pitch, 20 pads a side, 3.4 mm centre pad on ground. Pads are 0.66 × 0.20 mm against the recommended 0.78 × 0.18 mm; they still cover the chip's contacts |
| W5500 (LQFP-48) | Package drawing (datasheet figure 27) | Matches: 9.0 mm across the leads, 0.5 mm pitch, pads cover the 0.6 mm feet |
| ADM2587E (SOIC-20 wide) | Outline drawing, pin table | Matches: 1.27 mm pitch, 10.0–10.65 mm across the leads. Pins 1–10 logic side, 11–20 isolated side |
| W25Q128JVSIQ (SOIC-8, 208 mil) | Pin table, package size | Matches: /CS 1, DO 2, IO2 3, GND 4, DI 5, CLK 6, IO3 7, VCC 8, wired to the matching QSPI pins |
| TPS2116DRLR (power mux) | Pin table, TI land pattern | Pinout matches (GND 1, VOUT 2 and 7, VIN1 3, PR1 4, MODE 5, VIN2 6, ST 8). The pad rows are 0.1 mm closer together than TI's example; the pads still cover the leads |
| TLV62569DBVR (3.3 V regulator) | Pin table | Matches: EN 1, GND 2, SW 3, VIN 4, FB 5 |
| 24AA02E48T-I/OT (MAC EEPROM) | Pin drawing for the 5-pin SOT-23 | Matches: SCL 1, VSS 2, SDA 3, VCC 4, pin 5 not connected |
| USBLC6-2SC6 (USB ESD, two fitted) | Pin drawing, ST footprint | Matches: I/O1 on 1 and 6, GND 2, I/O2 on 3 and 4, VBUS 5 |
| SM712 (DMX line protection) | Pin drawing | Matches: the two lines on pins 1 and 2, ground on pin 3 |
| TYPE-C-31-M-12 (USB-C socket) | Every pad and hole against the recommended layout | All positions match, not mirrored. Pin names match the datasheet table (CC1 = A5, CC2 = B5) |
| NCD0603G1 (status LEDs) | Polarity, pad size | Matches: pad 1 is the cathode (to ground), pad 2 the anode |
| RVT16V330M6X8 (330 µF capacitor) | Polarity, pad size | Matches: pad 1 is the positive side (the side with the cut corners) and is wired to the PoE module's 5 V output |
| SWPA4030S2R2MT (3.3 V regulator inductor) | Land pattern | Pads cover the part's contacts. Sunlord's drawing could not be downloaded from LCSC; the numbers come from a copy of the series datasheet found by web search, so treat this one as less certain. The part has no polarity |

Not checked against a drawing: the 0402 / 0603 / 0805 / 1206 resistors, capacitors and ferrite bead, the 2.54 mm pin headers and the test pads. These are standard shapes straight from the parts library.

## PCB layout

Started on 2026-12-07. First pass only: the parts are placed, nothing is routed.

- **Board:** 125 × 90 mm, 4 copper layers. Front edge at the top of the KiCad view, back edge at the bottom.
- **Front edge:** five XLRs at 23 mm centres (Neutrik's minimum), panel face 0.5 mm in front of the board edge. Behind each XLR: line protection and bias resistors, then the ADM2587E across the isolation gap, then its logic-side parts.
- **Back edge:** USB-C on the left, RJ45 on the right, PoE module between them with its input pins towards the jack. Mode switch in the back right corner.
- **Middle:** power (mux, 3.3 V regulator) on the left, RP2350B and flash in the centre, W5500 on the right in front of the jack.
- **Isolation keep-out:** a 4.8 mm strip with no copper on any layer runs across the board under the five ADM2587Es (rule area "DMX isolation barrier").
- **Small parts** were placed by script next to the pin they connect to. Treat their positions as a starting point.

Deviation from the spec: the status LEDs and the OLED socket are not on the front edge. The XLRs take the whole 125 mm, so each LED sits behind its port and the OLED connectors are further back.

Open points for the layout:

- **Layout is done in KiCad 9, not KiCad 10** (decided 2026-12-07). atopile 0.15.9 reads and writes the KiCad 9 board format. Once KiCad 10 saves the board, `ato build` fails with "UnexpectedType in kicad.pcb.Layer field 'tenting'". KiCad 10 was removed and KiCad 9.0.9 installed in its place. Tested: a board saved from KiCad 9.0.9 builds, and placement, nets, layers and the keep-out are unchanged afterwards.
- No mounting holes yet (they depend on the enclosure).
- Six mounting-style holes in the USB-C, mode switch and RJ45 footprints are drawn as plated holes with no copper ring, which KiCad reports as "annular width" errors. They are harmless; change them to non-plated holes before ordering.
- The RJ45 jack's shield pins sit 0.38 mm from its PoE pins. That spacing is inside the part and cannot be changed in the layout.

Added on 2026-12-07, second pass:

- **Connector positions checked against the drawings.** USB-C: board edge 5.79 mm in front of the rear shell pegs, as placed. RJ45: front face 10.8 mm in front of the two large pegs, flush with the board edge. Mode switch: moved to the back edge so the knob (on the side away from its three pins) overhangs it.
- **Design rules** set for JLCPCB's 4-layer process: 0.15 mm minimum track and gap (0.2 mm used by default), vias 0.6 mm with 0.3 mm holes, copper 0.3 mm from the board edge. Power nets use 0.5 mm tracks, PoE 0.6 mm.
- **Isolation rules** (`layouts/default/default.kicad_dru`): 1.2 mm between the PoE input nets and everything else, 1.5 mm between each DMX port's isolated side and everything else. These replace the planned PoE keep-out drawing.
- **Planes:** inner layer 1 is ground, inner layer 2 is 3.3 V, the bottom layer is also filled with ground. Each DMX port has its own isolated ground fill on inner layer 1 and the bottom layer, in front of the barrier.

### Routing, second draft (2026-12-07)

Routed with the Freerouting 2.6.0 autorouter, then checked in KiCad 9. Every connection is routed and KiCad's design rule check reports no errors apart from the six plated-hole nits listed above. It is still a draft: read "Still weak" before ordering.

Floorplan (changed from the first placement pass, to suit the RP2350B's pinout):

- RJ45 jack, W5500 and mode switch on the left; USB-C, power mux and 3.3 V regulator on the right; PoE module between them along the back edge with its input pins towards the jack.
- The RP2350B is turned so GPIO0–14 (DMX) face the XLRs, USB and flash pins face right, and the crystal and W5500 pins face left.
- Both crystals sit next to their chip's crystal pins. Small parts keep clear of the RP2350B, flash and W5500 so traces can get out.
- The 3.3 V regulator's inductor sits beside its switch pin (switch-node trace 2.6 mm, no vias).

Layers and rules:

- Top and bottom carry all signals. Inner layer 1 is a solid ground plane and inner layer 2 a solid 3.3 V plane; no tracks on either. The bottom layer is also filled with ground. Each DMX port has its own isolated ground fill on inner layer 1 and the bottom layer.
- 5 V nets (USB 5 V, PoE module output, 5 V rail) are 0.8 mm wide, narrowing only where they enter small pads.
- The chassis connection (XLR shells to the RJ45 shield) runs along the front edge and down the left edge, outside the isolated port areas. The isolation barrier stops 2.5 mm short of each board edge to let it past.
- **PoE spacing rule lowered from 1.2 mm to 0.8 mm.** The PoE traces have to pass between the jack's own pins, where 0.8 to 1.2 mm is all there is, and the jack's shield pins are only 0.38 mm from its PoE pins. To revisit before any CE high-voltage (hipot) test.
- Via hole spacing set to 0.25 mm (JLCPCB's limit), not the 0.5 mm first entered.

Still weak, to improve by hand or accept for the first board:

- **USB data pair:** 70 mm and 94 mm, not routed side by side, 2 and 4 vias. Likely fine at full speed (12 Mbit/s), but it should be a matched pair. (Re-routed since, see "Pair clean-up" below.)
- **Ethernet pairs:** 15 to 23 mm each, 1 to 3 vias, not routed as matched pairs. (Reworked since, see "Pair clean-up" below.)
- **Crystal traces:** RP2350B about 10 mm each without vias; W5500 14 mm and 22 mm, one with 2 vias. Shorter would be better.
- The chassis trace on the left edge has a short unused tail (KiCad "dangling track" warning). Harmless.
- Silkscreen is not tidied (text overlaps pads and other text).
- The autorouter had usage analytics on by default; it was switched off in its settings file after the first three runs.

### Pair clean-up (2026-12-07)

Net names: KiCad only treats two nets as a differential pair when their names end in `_P` / `_N` (upper case). The pair nets are now named `USB_D_P/N` (connector to the 27 Ω resistors), `USB_MCU_P/N` (resistors to the chip), `ETH_TX_P/N`, `ETH_RX_P/N` (chip side of the 6.8 nF capacitors) and `ETH_RXJ_P/N` (jack side). In the code the USB signals are `usb_d_p` / `usb_d_n`, and the names are set with `override_net_name` in `mcu.ato` and `ethernet.ato`. Names only; the circuit is unchanged.

USB data pair, re-routed:

- The long run from the test pads at the USB-C connector to the 27 Ω resistors is now one side-by-side pair on the bottom layer (0.2 mm tracks, 0.25 mm gap), about 31 mm coupled, passing east of the PoE module's output pins.
- Long-run lengths: D− 38 mm, D+ 46 mm. The 8 mm difference is where the pair splits to reach the two resistors, which sit 6.5 mm apart. At full speed (12 Mbit/s) this is far inside the limit.
- Not changed: the short connections around the USB-C connector (joining the two D+ pins and the two D− pins, ESD diode, test pads). The link to the second D+ pin loops around the connector (about 25 mm). Harmless at full speed; a tidier link needs the connector area re-placed.

Ethernet area, reworked (same day):

- Seen from the W5500, both Ethernet pairs and the crystal pins are in the opposite left/right order to the jack pins and crystal pads they connect to. That is why neither the autorouter nor KiCad's pair router could make clean pairs. The fix is one layer change on one trace of each pair right at the jack (the jack pins are through-hole, so the bottom layer reaches them), and turning the crystal by 180°.
- Parts moved: the receive terminations (R30, R31) and series capacitors (C45, C46) now sit in line below the W5500's receive pins; the transmit pull-ups (R33, R34) sit beside the transmit pair; two decoupling capacitors (C57, C52) sit directly at supply pins 3/4 and 8/9; the centre-tap parts (R26, C43) sit between the pairs; the 10 uF bulk capacitor (C42) and the receive-termination capacitor (C44) moved to the free space left of the chip. Crystal X1 turned 180°, with R35 and C51 moved next to it.
- Transmit pair: side by side on the top layer from the chip to the jack. TX+ 12.7 mm with no via, TX- 15.3 mm with one via (lengths include the short stubs to the pull-ups).
- Receive pair: 4.1 mm each from chip to capacitors; from the capacitors to the jack RX+ 8.7 mm with no via, RX- 11.9 mm with one via.
- W5500 crystal: 4.5 mm and 7.9 mm including the links to the load capacitors, no vias (was 14 mm and 22 mm with 2 vias).
- The small supply and bias nets around them (3.3 VA, centre tap, receive termination, EXRES) were re-run with the autorouter with all other traces locked.
- The 2 to 3 mm length differences inside each pair are from the layer swap at the jack. At 100 Mbit/s that is far inside the limit.

### Pre-order clean-up (2026-12-07)

- **Six mounting holes made non-plated** in the USB-C, mode switch and RJ45 footprints (in `parts/` and on the board). The rule check now reports no errors.
- **Chassis trace tail removed** (the trace on the left edge now ends at its via).
- **Silkscreen tidied:**
  - Part numbers of all resistors, capacitors, small inductors, diodes, LEDs, test pads and XLRs are hidden. There is no room for them between 0402 parts. Use the fabrication layer or the placement file to find a part.
  - Part numbers of chips, connectors, buttons, the crystal and the PoE module are kept, 0.8 mm high.
  - Added labels: `IRIDIAN NODE`, `v0.2`, `DMX 1` to `DMX 5`, LED numbers `1` to `5`, `BOOT`, `RESET`, `SWD` with `CLK GND DIO`, `OLED` with `GND 3V3 SCL SDA`, `QWIIC`, test pads `3V3 GND D+ D-`, and `USB` / `ETH` at the mode switch.
  - **Mode switch convention (new, for the firmware):** slider towards pin 1 (the `USB` label, GPIO31 low) selects USB; towards pin 3 (`ETH`, GPIO31 high) selects Ethernet. The spec does not say which side is which; this fixes it on the board.
  - Remaining silkscreen warnings (40) are part outlines from the footprints: connector outlines that reach past the board edge, and outlines of closely packed parts touching each other. They do not affect manufacture; JLCPCB clips silkscreen at pads and edges.

### 3D model positions (2026-12-07)

In KiCad's 3D view several connectors sat beside or below their pads. Each model's pins were measured against the pads on the board (from a 3D export). In every case **the pads were right and only the picture was shifted**; nothing was moved or re-routed. The models' offsets were corrected in `parts/` and on the board:

| Part | What was wrong in the view | Model offset now (x, y, z mm) |
| --- | --- | --- |
| RJ45 jack (RJ1) | 13.5 mm too low (body inside the board) | 0, −2.59, 13.52 |
| USB-C (USBC1) | 2.5 mm too far in, 0.85 mm too high (legs on top of the board) | 0, −2.47, 0 |
| SWD header (H1) | One pin pitch (2.54 mm) to the left | 2.54, 0, 0 |
| Qwiic connector (CN1) | 1.5 mm along its pin row | −1.5, 0, 0 |
| Mode switch (SW3) | 0.2 mm off its pegs | 0, −0.55, 0 |
| PoE module (U13) | 5.2 mm towards the back edge | 0.80, 4.78, 0 |
| XLR (five) | Not shown at all: the model file was named `10`, with no extension. Renamed to `NC5FAH.step`. It was also 4.8 mm too far forward and 12.6 mm too low | 0.64, −1.42, 12.64 |
| Ferrite bead (L1), power mux (U12) | Slightly sunk into the board | z 0.25 / 0.13 |

- After the correction every model pin is within 0.05 mm of its pad or hole, and no two bodies overlap. Neighbouring XLR bodies have 1.0 mm of air between them.
- The 0402 / 0603 / 0805 / 1206 capacitors are still drawn half sunk into the board. Their footprints come from the parts picker and are rewritten on every build, so a fix does not stick. It is cosmetic.
- What the corrected view shows, for the enclosure: the USB-C shell reaches 1.0 mm past the back edge, the mode switch knob 0.9 mm, the RJ45 is flush. The front of the XLR model is 4.8 mm in front of the board edge and its top is 29.8 mm above the board. Check these against Neutrik's drawing when the enclosure is designed.
- `ato build` keeps these offsets. If `parts/` is ever re-fetched, they have to be set again.

### Logo (2026-12-07)

- `IRIDIAN NODE` (now 1.3 mm high) and `v0.2` moved from the middle of the board to the free corner above and right of the USB-C connector.
- A logo was added above them: an `IN` monogram (the letters I and N as one bold mark, the N with pointed corners reaching past the letter height), 7.7 mm wide, 7.0 mm letter height and 11.2 mm over the points, with 1.2 mm strokes. It is drawn directly on the front silkscreen as two filled shapes. It sits over one trace and no pads. (A five-blade iris was tried first and dropped.)

### Mounting holes (2026-12-07)

- **Four M3 mounting holes added** for a future enclosure (the enclosure itself is not designed yet). New part `parts/MountingHole_M3`: a 3.2 mm non-plated hole with no copper, not connected to ground or chassis, not in the BOM. Instantiated as `mount[0..3]` in `main.ato` (MH1 to MH4).
- **Positions** (hole centres, measured from the board's front-left corner; front = XLR edge):

  | Hole | x (mm) | y (mm) |
  | --- | --- | --- |
  | MH1 front left | 4.0 | 23.5 |
  | MH2 front right | 121.0 | 23.5 |
  | MH3 back left | 4.0 | 79.0 |
  | MH4 back right | 121.0 | 79.0 |

  They form a 117.0 × 55.5 mm rectangle, 4 mm in from the side edges.
- The holes are not in the corners themselves: the XLR bodies fill the front corners, and the mode switch and the USB-C area fill the back ones. The front pair sits just behind the XLR row, the back pair 11 mm in from the back edge.
- Each hole has 3.2 mm or more of clear board around its centre (a 6 mm screw head or standoff needs 3.0 mm). Exception: at MH1 the chassis trace on the left edge passes 2.6 mm from the centre, so a screw head there sits over that trace (under solder mask). It is the chassis net, so contact would do no harm.
- No traces were moved. The ground fill was refilled around the holes.

### Pre-order checks: inductor, stock, OLED (2026-12-07)

- **3.3 V regulator inductor (L3, Sunlord SWPA4030S2R2MT) footprint: fine, no change.** Sunlord's SWPA series datasheet (revision 2016/09/05) gives the part's two terminals as 0.95 mm wide with a 2.1 mm gap, and recommends pads 1.1 × 3.7 mm with a 1.9 mm gap. The board's pads (from a Murata LQH44 footprint) are 1.5 × 4.0 mm with a 2.1 mm gap. They cover the full terminal and extend 0.55 mm beyond the part on each side, which gives a normal solder fillet. The inner pad edges are 0.1 mm further out than Sunlord's. The meaning of the datasheet's letters was worked out from the numbers (terminal + gap + terminal = 4.0 mm body), since the drawing itself could not be read.
  - The inductor's 3D model is 1.65 mm high; the real part is up to 3.0 mm. Picture only.
- **JLCPCB stock: all 56 part numbers in stock** (looked up 2026-12-07, against the quantity for five boards). 29 are Basic parts, 27 are Extended (JLCPCB charges a set-up fee per Extended part type). Lowest stock, to look at again on the day of ordering:

  | Part | Needed for 5 boards | In stock |
  | --- | --- | --- |
  | DP9700-5V PoE module (C5380091) | 5 | 128 |
  | Neutrik NC5FAH XLR (C368501) | 25 | 249 |
  | LPJG0926HENL RJ45 jack (C22457393) | 5 | 1,033 |
  | AOTA-B201610S3R3-101-T inductor (C42411119) | 5 | 1,551 |
  | 24AA02E48T MAC EEPROM (C38987) | 5 | 2,466 |
- **OLED pin order: matches the spec.** The 4-pin socket (H2) is GND, 3.3 V, SCL, SDA, read from the board's nets, and the silkscreen labels sit on the right pins. The Qwiic connector (CN1) is GND, 3.3 V, SDA, SCL, the Qwiic standard. The spec's reference module (Soldered 333099) has Qwiic connectors and address 0x3C, so it plugs into CN1 with a standard cable. For a generic module on the 4-pin socket, check its printed pin order first: some have VCC and GND swapped, and plugging one of those in would reverse its supply.

### LED and OLED position accepted for v1 (2026-12-07)

- **Change to the spec:** the spec put the OLED and the five status LEDs on the front edge with the XLRs. On the board the LEDs are in a row about 43 mm behind the front edge and the OLED is a plug-in module (4-pin socket about 47 mm back, or a Qwiic cable).
- **Why:** the XLR bodies and each port's isolated circuit fill the front of the board; there is 1 mm of air between XLR bodies. Edge LEDs would need right-angle parts or a wider board.
- **Decision:** accepted for v1, which is a bare board. The spec is updated. With an enclosure, the LEDs need light pipes or a window and the OLED goes in the front panel on its cable.

## Review rework (2026-12-07)

Two outside reviews of the v0.2 schematic pack found no wiring errors but a list of weak points. These were changed; the reviewers' other points are listed at the end.

### Fixes

| Change | Why |
| --- | --- |
| PoE priority divider: lower resistor 10 kΩ → 12.4 kΩ (C11692). Threshold about 3.7 V instead of 4.3 V | With tolerances the old threshold could reach 4.5 V, close to a loaded 5 V PoE output; the mux could have dropped back to USB under load |
| W5500 crystal: 18 pF-load part → X322525MOB4SI, 12 pF load (C9006, Basic, same footprint). The two 18 pF capacitors stay | 18 pF in series is 9 pF, plus about 3 pF of stray capacitance = 12 pF. The old crystal wanted 18–20 pF and would have run about 40 ppm fast |
| W5500: 10 kΩ pull-up on chip-select, 4.7 kΩ pull-down on reset | The RP2350's pins float in reset and in USB boot mode. The W5500 now stays deselected and in reset until firmware starts it |
| CC-line ESD diode array (D6): pin 5 left unconnected instead of on VBUS | Tied to VBUS, the array's upper diodes let a powered CC line leak into VBUS while VBUS is off |
| Both shield networks are now 1 nF / 2 kV (C9196, 1206) in parallel with 1 MΩ in 1206 (C17927, 200 V). Before: the USB shell had 4.7 nF 50 V and both had 0402 resistors rated 50 V | The resistor was the weak point beside a 2 kV capacitor; one network type for all shields |
| Comments corrected: the 5 V rail feeds only the 3.3 V buck (not the ports); the 0.9 A figure is typical, not worst case | They were wrong |

Notes added to the code: the MAC EEPROM answers on every I²C address from 0x50 to 0x57; the RJ45 jack is rated 0–70 °C; `poe_active` means "the mux has selected PoE", not "PoE is healthy".

### Additions

| Addition | Why | Notes |
| --- | --- | --- |
| A TPS22919 power switch on each port's 3.3 V supply (GPIO33–37, 1 kΩ pull-down, off by default; 1 µF at the input, output discharge on) | Each ADM2587E draws about 100 mA as soon as it has power, even with its driver off. Five ports would take a blank board over 0.5 A. Now a board starts with all ports off and firmware turns on what the supply allows | 1 kΩ, not 10 kΩ: the switch is off below 0.35 V and the RP2350-A2 pad can leak 120 µA (erratum E9). The receive-line pull-up moved to the switched supply. Firmware must keep TX and DIR low while a port is off |
| Two ferrite beads per port (BLM15HD182SN1D): VISOOUT (pin 12) → VISOIN (pin 19), and converter ground (pins 11, 14) → bus ground (pins 16, 20) | Datasheet Rev. H, pin table and figure 35: the built-in converter switches at 180 MHz and radiates through the DMX cable without them. The datasheet also says not to join pin 16 directly to pins 11 and 14, which the old design did | The ADM2587E part file is now hand-edited (two ground signals). The 10 µF + 100 nF sit on the chip side of the beads; no copper fill under the beads. The beads have 2.2 Ω each, so the bias network sees about 0.2 V less while driving: check the RDM bias margin on the first boards |
| VBUS / 2 divider (2 × 10 kΩ) to GPIO42 (ADC2) | Firmware can tell whether a USB supply is present while running from PoE | |
| SMF5.0A TVS diode on VBUS | Clamps plug-in spikes and static on the supply pin | |
| Empty 1206 footprint per port from isolated ground to chassis, on the bottom, not fitted | Place for a 1 nF / 2 kV capacitor (C9196) if EMC tests ask for it | Hand-made part `CapPad_1206_unfitted`, not in the BOM |
| Test pads on VBUS, the 5 V rail and the PoE output | For measuring the power path on the first boards | |

The 1 MΩ 1206 part is a hand-made copy of the 0 Ω 1206 part (same footprint): atopile could not download its 3D model.

### Layout

- Each port's power switch, its 1 µF capacitor and its pull-down sit on the logic side below the ADM2587E (port 2's is to the right of the chip, clear of the OLED header labels). The switched 3.3 V runs as a 0.3 mm track to the chip's supply pins.
- The beads sit beside the 10 µF capacitor above each chip. There is no copper fill under them on any layer (keep-out areas), and VISOOUT is a track, not a plane, as the datasheet asks. Pins 11 and 14 are joined under the chip.
- The enable line of port 1 leaves the RP2350 towards the inside of its pad ring, because the outside of that pad was fenced in by existing tracks.
- The outlines of the beads and of the unfitted capacitor pads are removed from the silkscreen in their footprint files.
- New silkscreen labels: `VBUS`, `5V`, `POE` at the three test pads.
- Rule check after the rework and the spacing change below: 0 errors, 0 unconnected. Warnings as before the rework: 7 silkscreen at the board edge, 7 silkscreen over a mask opening, 26 silkscreen overlaps, 1 footprint differs from library.

### Net names

The main nets now have fixed names in `main.ato` (`GND`, `CHASSIS`, `P3V3`, `GND_ISO1`–`5`, `VISO1`–`5`, `VISO_OUT1`–`5`, `GND_CONV1`–`5`, `VCC_DMX1`–`5`, `DMX_EN1`–`5`, `BUCK_FB`). Without them atopile derived new names when the design changed, and the layout's zones ended up on the wrong nets. After a footprint is swapped, build twice: the first build leaves the new footprint's pads without nets.

### Review pack

`docs/review/iridian-node-v0.2-schematic-review.pdf` was regenerated from the reworked board, with the points to check and the pin map updated. It replaces the first pack.

### Not changed, to measure on the first boards

Plug-in current on USB, the PoE → USB handover, RDM bias margin, 3.3 V regulator stability, LED brightness, heat. Strict USB 2.0 compliance (suspend current, inrush) is not a v1 goal.

Left out for v1: a fuse or eFuse on VBUS, higher-power bias resistors, a separate receiver-enable pin, series damping resistors on the Ethernet SPI lines, a bleed resistor on the PoE output, stitching capacitors across the isolation gap, bonding the chassis at the mounting holes.

## Pre-order checks after the rework (2026-12-07)

| Check | Result |
| --- | --- |
| TPS22919DCKR footprint against TI drawing DCK0006A | Pin numbering and 0.65 mm pitch match. Pads are 0.42 × 0.6 mm at ±0.95 mm; TI's example is 0.4 × 0.9 mm at ±1.1 mm. The pads cover the lead feet (toe 0.05–0.35 mm) |
| X322525MOB4SI footprint against YXC's YSX321SL sheet | Exact match: pads 1.4 × 1.2 mm, 0.8 mm and 0.5 mm gaps; crystal on pads 1 and 3 (diagonal), pads 2 and 4 ground. The sheet covers the whole series; the 12 pF load is from the part number as JLCPCB lists it. ESR 50 Ω max at 25 MHz |
| BLM15HD182SN1D footprint against Murata's reference specification | Body 1.0 × 0.5 mm, electrodes 0.25 mm. Murata's land: 0.5 mm wide, 0.4 mm gap, 1.2–1.4 mm overall. Ours: 0.54 mm wide, 0.3 mm gap, 1.38 mm overall. Fine. Also confirmed: 1800 Ω at 100 MHz, 2700 Ω at 1 GHz, 200 mA, 2.2 Ω max |
| SMF5.0A footprint against MDD's sheet | Suggested pads 1.2 × 1.2 mm, 2.0 mm gap, 4.4 mm overall. Ours: 1.2 × 1.2 mm, 2.06 mm gap, 4.46 mm overall. Fine. The sheet marks polarity on the body but does not number the pads; pad 1 = cathode follows the JLCPCB library footprint. Check the diode's direction in the placement preview (cathode towards VBUS) |
| JLCPCB stock | TPS22919DCKR 38 929, BLM15HD182SN1D 184 682, SMF5.0A 406 322, X322525MOB4SI 334 136 (Basic), 12.4 kΩ C11692 344 596, 1 nF 2 kV C9196 1 601 423 (Basic), 1 MΩ 1206 C17927 2 083 002 (Basic). The switch, bead, TVS and 12.4 kΩ are Extended parts |
| Routing of ports 1–3 | Looked over on the top and bottom layers: bead wiring, pin 11–14 link and switched supply as intended, nothing in the isolation gap |
| Manufacturing files (`ato build -t mfg-data`) | Gerbers for 4 copper layers, drill files, parts list (59 lines) and placement file (228 placements) are generated in `build/builds/default/`. Every part in the parts list has a placement. The five unfitted pads (C91, C93, C95, C97, C99) are in the placement file but not in the parts list, so JLCPCB will show them as unmatched: leave them unplaced |

The `mfg-data` build rewrites some text angles in the board file (90° → 270°). That change is not kept.

### Switch spacing (2026-12-07)

JLCPCB's placement preview showed each port's power switch very close to its 1 µF capacitor and 1 kΩ pull-down: 0.18 mm and 0.14 mm pad to pad. The close pads are on the same net, so it was not a fault, but there was no room for solder mask between them. The capacitor and resistor were moved 0.6 mm away from the switch on all five ports, in two steps (gaps now 0.78 mm and 0.74 mm), and their ground pads were reconnected to the ground via beside them. This also removed the 20 extra silkscreen warnings. The Gerbers and the placement file were regenerated; the parts list did not change.

## First order (2026-12-07)

The v0.2 board was ordered from JLCPCB on 2026-12-07, from commit `572e447`.

| Item | Value |
| --- | --- |
| Bare boards | 5, 4 layers, 1.6 mm, green, OSP finish |
| Assembled | 2 of the 5, top side, Standard PCBA, through-hole parts included in the parts list |
| Edge rails and fiducials | Added by JLCPCB (two 5 mm rails on the short sides) |
| Files | `iridian-node-v0.2-gerbers.zip`, `iridian-node-v0.2-bom.csv`, `iridian-node-v0.2-placement.csv` (the five unfitted pads C91–C99 removed from the placement file) |
| Cost | €316.91 goods (boards €30.23, assembly €286.68) + €27.48 shipping = €344.39 |
| Estimated shipping date | 2026-12-15 |

Notes:

- OSP was chosen over the suggested ENIG. Open pads (test pads, SWD header, unfitted footprints) will be harder to solder and probe later.
- JLCPCB flags the 25 MHz crystal X1 (C9006) as "difficult to process" and leaves it unticked by default; it has to be ticked by hand. It gets an "advanced option review", which may add a fee.
- To check on JLCPCB's placement drawing before production: L2 dot at pad 2 (+1V1 end); U14–U18 pin 1 at the corner next to the 1 µF capacitor; D8 cathode band towards VBUS.
- Checked on JLCPCB's placement picture (2026-12-09, top side): all 86 pin-1 and polarity marks were matched by position against the board file. Every pin-1 dot sits on pad 1. L2's polarity dot is at pad 2 (+1V1). D8's band is at pad 1 (VBUS). LED cathodes are at pad 1 (GND). C87's plus is at pad 1 (PoE 5 V). Nothing is placed on the bottom side. Not checkable from the picture: parts without polarity, and solder quality.

## Firmware protocol core (2026-12-07)

`firmware/core/` was checked against Art-Net 4 release 1.4, revision 1.4dp (23 Oct 2025), and ANSI E1.20-2010 (RDM).

sACN was checked against ANSI E1.31-2025 on 2026-12-08. The packet layout, field checks, late-packet rule and multicast addresses all match. Three things came out of it:

- A silent sACN source counts as lost after 2.5 s (`SACN_LOSS_TIMEOUT_MS`), not the 10 s used for Art-Net.
- Section 10.2.2 requires a setting that stops DMX output when all sources are lost. The spec had only hold and fade, so "stop" was added as a third choice (decided 2026-12-08, and `spec.md` updated). The default is still hold. A stopped port starts again only when data returns.
- When several sources send the same universe, the highest priority wins. How ties are handled must be stated in the user documentation (section 6.2.3). The rule is below, under "Firmware Ethernet logic"; the user documentation is not written yet.

Differences from the spec:

| Topic | Spec | Firmware | Reason |
| --- | --- | --- | --- |
| DMX break | At least 92 µs | 180 µs | E1.20 table 3-1 requires 176–352 µs for every packet an RDM controller sends, ordinary DMX included. It still meets the spec's minimum |
| Time between packets | Not given | 176 µs | E1.20 table 3-2. With the longer break, a full frame refreshes at 43.6 Hz, still "about 44 Hz" |

Default Art-Net universes are 1–5, not 0–4 (decided 2026-12-08, and `spec.md` updated). Art-Net now calls universe 0 deprecated (valid range 1–32 767) to match sACN, and both protocols now use the same numbers. The firmware has no defaults in code yet.

Choices the spec leaves open:

| Topic | Choice | Reason |
| --- | --- | --- |
| Signal-loss timeout (Art-Net) | 10 s | An Art-Net source may repeat unchanged data as seldom as every 4 s |
| Fade to blackout | 2 s | Our choice; a setting |
| Frames shorter than 512 channels | The rest become 0 | Nothing stale stays on the output |
| Data with other start codes | Not put on the DMX output | Fixtures could take it for light levels |
| ArtPollReply | One reply per port, with bind index 1–5 | A reply holds at most four ports |
| RDM discovery on a noisy line | Gives up, and says so | Noise looks like a collision everywhere, so the search would never end |

## Firmware live DMX output (2026-12-08)

| Topic | Choice | Reason |
| --- | --- | --- |
| Ports on a 0.5 A USB source | Ports 1–3 in USB mode, 1–2 in Ethernet mode | The spec's typical figures (85 or 175 mA for the board, 92 mA per port) with a tenth of the supply kept in reserve. Measure on the first boards and adjust in `core/power_budget.c` |
| Unknown USB source | Treated as 0.5 A | Safe guess |
| Change in the USB offer | Must last 50 ms | USB power messages use the same CC lines and could look like a lower offer, which would turn lights off |
| Turning ports on | One per 100 ms; 1 s wait after ports had to go off | Spreads the inrush; stops a supply at its limit from flickering |
| Too little power | Ports go off at once, in mid-frame | An overloaded supply would take the whole board down |
| Break and mark-after-break | 180 and 16 µs | A little above E1.20's minimums (176 and 12 µs), to allow for clock error and slow edges |
| Port stopped by signal loss | Driver off, line left to the bias resistors | Looks to fixtures like an unplugged cable |

## Firmware Ethernet logic (2026-12-08)

| Topic | Choice | Reason |
| --- | --- | --- |
| Several senders on one universe | The highest sACN priority wins; Art-Net counts as 100. On a tie sACN beats Art-Net, then the lowest sender ID (sACN) or IP address (Art-Net) wins | v1 has no merging. E1.31 strongly advises against "first come" rules, because the result then depends on what was switched on first |
| Universe number | One per port, for both protocols | Both default to 1–5, and Art-Net 4 uses one number for both |
| Protocol | Each port listens to both; Art-Net's own commands can limit it to one | Works without any set-up |
| Address without DHCP | Art-Net's 2.x.y.z, made from the MAC address, mask 255.0.0.0 | What the Art-Net standard asks for |
| Settings changed over Art-Net | Lost at power-off for now | Saving settings is not written yet |
| OEM code and ESTA ID | 0x00FF ("unknown") and 0x7FF0 (prototype) | Placeholders until we have our own |

**The W5500 is used as a plain network card (MACRAW mode), with lwIP doing the networking**, instead of its built-in TCP/IP. The spec chose the chip partly for its built-in networking, but that handles only eight connections. Art-Net, DHCP, sACN on five ports and direct (unicast) sACN would use all eight, with none left for the web page. The spec's result is the same; only the method differs.

- Every frame on the cable reaches the driver, which reads only the address of those that are not for us. WIZnet's material is not clear on whether the chip's own filter lets multicast through, so it is not used.
- SPI runs at 25 MHz (the chip is rated for 33 MHz).
- The fixed address comes after 15 s without DHCP. DHCP keeps trying behind it, so a router that starts late still wins.
- The mode switch takes effect while running. In USB mode the chip is held in reset.

## Firmware USB link (2026-12-08)

`docs/usb-protocol.md` describes the messages between the node and our software.

| Topic | Choice | Reason |
| --- | --- | --- |
| Kind of USB device | Our own (vendor) interface, next to a serial port for the console | Needs no driver on macOS and Linux, and our software already works with USB devices this way |
| USB IDs | Raspberry Pi's 2e8a:0009, with our own product name | Placeholder until we have our own. Must change before selling |
| Silent computer | Counts as lost after 2.5 s | The software must repeat the levels every second, so this allows for one or two missed |
| USB mode | Levels are taken only with the mode switch at USB. Status and settings work in both | The switch decides who controls the lights |
| Windows | Not supported yet | Needs one more descriptor; our software starts on macOS |
| Mode switch | Followed while running. The spec says it is read at power-up | No restart needed to change mode |

## Enclosure, first version (2026-12-08)

The spec says v1 is a bare board. An enclosure is now being designed as an addition; nothing on the board changes.

- **Source:** `enclosure/case.py` (build123d, run with `.venv-case/bin/python enclosure/case.py`). It writes STEP and STL files to `enclosure/out/`. Pictures are in `enclosure/preview/`.
- **Realistic pictures:** `enclosure/render.py` makes path-traced pictures in Blender (Cycles) with the lid as frosted resin: `enclosure/preview/render-front.png`, `render-back.png` and `render-top.png`. The frost level is a guess, and the board comes out dark where the real one is green.
- **Two parts:** a bottom tray and a top lid, 130.6 × 95.6 mm, 38.4 mm high plus 1.5 mm feet. They meet 3.0 mm above the board's bottom face with a 1.5 mm overlapping lip.
- **Fixing:** the board is held by four M3 × 6 screws through its mounting holes into M3 heat-set inserts in the tray's bosses. The lid has no screws (changed the same day at the user's request): four tabs on the tray, two on each side, click into slots in the lid's side walls.
  - Each tab is 8 mm wide and 1.2 mm thick with a 0.5 mm hook, and only 6 mm of it shows above the joint (made smaller at the user's request; it was 14 mm wide and 15.5 mm tall). To keep the bend gentle, the tab is cut free of the tray wall for another 5 mm below the joint, with 0.8 mm slits beside it and a 0.4 mm gap behind it. The tray wall behind each tab is 0.8 mm thick there. The bend is about 1 %, which PLA and PETG both allow.
  - The tabs are on the tray, not the lid, because the tray is PLA or PETG and can flex; clear resin is brittle.
  - The tabs sit on the outside of the lid, so the lid is released by pulling the tabs outwards.
- **Inserts:** knurled brass M3 × 4 mm long × 4.2 mm outer diameter. Holes are 4.0 mm wide and 5.0 mm deep. Four in the board bosses (pressed in from above), four more in the underside on an 80 × 32 mm pattern for mounting (pressed in from below).
- **Openings:** RJ45, USB-C (13 × 7 mm, for the plug's moulding) and the mode switch at the back; vent slots in both sides.
- **Front:** the front wall is closed around each XLR (changed at the user's request; it was one wide window). Each XLR nose is round, 21.7 mm across, and gets its own 22.4 mm hole with a small notch on top for the latch. Tray and lid meet on the holes' centre line, 14.15 mm above the board's bottom face, so each part carries half of every hole. The rest of the joint stays 3.0 mm up.
  - Behind each XLR latch tab the lid's front wall has a recess, 15 mm wide and 1.6 mm deep, open at the top (added at the user's request so the latches can be pressed). The tab now has 3.0 mm to travel, up from 1.4 mm. The wall left behind the recess is 0.8 mm. The latch's real travel has not been looked up.
  - The XLRs sit at 23 mm centres, so the wall between two holes is only 0.6 mm at its narrowest. These points are the most fragile spots on both parts.
- **Lid details:** ribs between the five ports, and port numbers 1 to 5 engraved above the XLRs. The status LEDs have no light pipes (removed at the user's request): they shine up through the translucent lid from about 26 mm below it, so each will show as a soft glow, not a sharp dot. There is no access to the BOOTSEL and RESET buttons with the lid on (two pin holes were removed at the user's request): use the firmware's `boot` command or take the lid off.
- **Checked:** no part of the board's 3D model (229 bodies) touches the case. Smallest gaps: about 0.3 mm around the XLR noses, 0.75 mm to the RJ45.
- **Not checked:**
  - The XLR and USB-C models against the real parts. The RJ45 model is of a different jack of similar size.
  - Whether 3.0 mm is enough travel for the XLR latch tabs.
  - How firmly the snap tabs hold. That needs a print. Printed upright, a tab can split along its layers if it is bent too far.
  - The OLED has no window or mount yet.
  - Nothing has been printed.
- **Material:** the tray is to be PLA or PETG (user's choice), which suits heat-set inserts. The lid is to be a clear print.

### Enclosure adjusted for JLC3DP (2026-12-09)

The case is to be ordered from JLC3DP. Their design guideline (updated 2026-11-04) asks for more than the first version had, so the case was changed. Where this section and the one above disagree, this one is current.

- **Materials (user's decision):** bottom in MJF nylon PA12 (PA12-HP), dyed black; top in 8001 resin, translucent. PA12 replaces PLA/PETG because it springs back without cracking (20 % elongation at break), which suits the snap tabs, and holds its shape to 175 °C. JLC3DP's filament list has no PETG. 8001 resin softens at 53 °C, so the lid is the heat-sensitive part; the temperature inside the closed case has not been measured.
- **Limits used:** walls at least 1.5 mm in resin and 2.0 mm in nylon for a part this size (snaps over 1.5 mm), fit gap 0.2 to 0.4 mm, engraving at least 0.8 mm deep, size tolerance about ±0.4 to ±0.5 mm on 130 mm.
- **Walls:** 3.5 mm, up from 2.4 mm. The case is now 132.8 × 97.8 mm; the height is unchanged (38.4 mm plus feet).
- **Lid fit:** the tray's lip is 1.6 mm thick, the lid's tongue 1.5 mm, with 0.4 mm between them (was 1.2 / 1.05 / 0.15 mm). If both parts come out at opposite ends of the tolerance, the lid can still be tight or loose; that needs a print to know.
- **Snap tabs:** 1.6 mm thick with a 0.9 mm hook, of which 0.5 mm catches the lid. The bend is about 3 %, fine for PA12. The walls behind the tabs are 1.5 mm on both parts (were 0.8 mm).
- **XLR holes:** 22.7 mm across (0.5 mm clearance all round, was 0.35 mm). The middle 7.2 mm of each web between two holes is removed, because it was 0.6 mm thick. The five holes are now one opening, with a web stub about 1.5 mm wide above and below each gap.
- **Latch recesses:** 2.4 mm deep in the 3.5 mm wall, leaving 1.1 mm. This is under the 1.5 mm guideline but over the 0.8 mm that the 8001 resin page recommends; each thin area is 15 mm wide and held on three sides. Latch travel is 2.7 mm (was 3.0 mm); the real travel is still not looked up.
- **Other:** port numbers are engraved 0.8 mm deep (was 0.6 mm); the lid's ribs are 1.5 mm thick (were 1.2 mm); the gap where tray and lid meet at the front is 0.2 mm (was 0.1 mm).
- **Side effects of the thicker wall:** the USB-C socket's face is now 2.9 mm behind the outer wall (was 1.8 mm) and the RJ45 3.9 mm. The USB-C opening is 13 × 7 mm, so a plug with a larger moulding will not reach.
- **Checked:** both parts are single valid solids. No part of the board's 3D model touches the case; smallest gaps are 0.43 mm (lid to XLR) and 0.75 mm (tray to RJ45). Tray and lid do not overlap, and the hooks hold when the lid is lifted.
- **Pictures:** `enclosure/render.py` now also renders each part on its own, the right way up and upside down (`render-top-part*.png`, `render-bottom-part*.png`), with the bottom as black nylon.
- **Logo:** the `IN` monogram from the board's silkscreen is inset 0.8 mm deep in the top of the lid (added at the user's request). It is twice the board's size, 15.4 × 22.4 mm with 2.4 mm strokes, centred on the flat rear part of the top, and reads from the front like the port numbers. The roof is 1.6 mm thick under it.
- **Not done:** nothing is ordered or printed. JLC3DP reviews uploaded files and may still object to the 1.1 mm walls.

### Enclosure: thin spots found by JLC3DP's check (2026-12-09)

JLC3DP's upload check flagged thin walls on the lid: yellow for 0.5 to 1.2 mm, red for under 0.5 mm. The red spots were knife edges I had not seen. The lid was measured all over with a script (wall thickness at about 28 000 points) and fixed. Where this section and the ones above disagree, this one is current.

- **Front inside corners (red):** the lid's rounded inside corner ran into the cut for the tray's front wall and left a sliver tapering to nothing. The tray's front wall now starts 1 mm further back at its two ends, and the lid is cut to match.
- **Latch recesses (red and yellow):** each recess had a flat floor just above the round XLR hole, leaving a thin wedge between them, and rounded corners that left slivers at the lid's top edge. The recess is now a plain 15 mm wide slot that runs straight down into the hole. It is 2.2 mm deep, leaving 1.3 mm of wall (was 2.4 mm deep, 1.1 mm of wall), which is over JLC3DP's 1.2 mm yellow limit. Latch travel is 2.5 mm (was 2.7 mm).
- **Mode switch finger recess (yellow):** it left 1.0 mm of wall and cut into the lid's tongue. It now stops at the tongue, leaving 1.5 mm, and is 2 mm narrower. The switch knob's tip is now about 1 mm behind the recess floor (was 0.5 mm), so it needs a fingernail or a small tool.
- **Snap hooks:** the hook tips on the tray are blunted (0.4 mm flat) so they are not knife edges.
- **Left as it is:** the sharp inside points of the `IN` logo and of the port numbers are under 1.2 mm wide, but they are only 0.8 mm tall reliefs on a solid roof.
- **Checked again:** both parts are single valid solids, nothing on the board touches the case, tray and lid do not overlap, and the hooks hold. After the fix the script finds no wall under 1.3 mm on the lid except those reliefs.
- **Not done:** the new files have not been through JLC3DP's check. The files uploaded earlier are out of date.

## Bring-up of the first assembled board (2026-12-18)

First power-up of one of the two assembled boards, on USB, mode switch on USB, nothing else connected.

- **Before power (user's multimeter, board unpowered):** VBUS to GND 19.96 kΩ (the two 10 kΩ sense resistors), 3V3 to GND 833 Ω, 5V to GND about 0.4 MΩ, D+ and D− to GND about 0.3 MΩ each, D+ to D− about 15 MΩ. No shorts. The meter reads 0.9 MΩ too high on its 200 MΩ range; the values above are corrected.
- **Blank board:** came up in USB boot mode as the drive `RP2350` (UF2 Bootloader v1.1). No part got warm. 3V3 measured 3.29 V.
- **Bring-up firmware:** `firmware/build/bringup.uf2` was copied to the drive; the board restarted from its flash chip and opened its USB console. Results from the console:
  - `status`: VBUS 5.09 V, CC1 0.90 V, CC2 0.02 V, USB offer read as 1.5 A, power from USB, all ports off, mode switch USB.
  - `i2c` and `mac`: the EEPROM answers on 0x50 to 0x57; MAC address 74:C9:0F:17:C3:A8.
  - `eth`: W5500 version register 0x04 (correct); no link, as no cable was connected.
- **Shown to work so far:** USB-C data lines, RP2350 with its 1.1 V supply and crystal, flash chip, 3.3 V regulator, power mux on the USB side, VBUS and CC sensing, mode switch input, I2C bus and MAC EEPROM, SPI to the W5500, the five port LEDs (the user saw them light one at a time).
- **DMX ports, first test:** each port was switched on alone, then all five together. Every receive pin read idle (level 1, no edges). `dmx N 255` sent 88 frames at 43.8 frames/s on each port. VBUS stayed at 5.07 to 5.08 V with all five on, and the USB link stayed up. This shows the power switches, the firmware's DMX timing and that nothing collapses under the load. It does not yet show that the isolators put a signal on the XLRs: the receive pin has a pull-up and would read idle with a dead isolator too.
- **Measured on the XLRs by the user (ports on, nothing connected): correct.** The user reported the readings as correct without giving the numbers or saying how many ports were measured. Expected values: pin 3 to pin 2 about 0.61 V, pin 3 to pin 1 about 1.96 V, pin 2 to pin 1 about 1.34 V (from the 330 / 150 / 330 Ω bias network on the isolated 3.3 V).
- **Not tested yet:** DMX output seen by a fixture or analyser, RDM, Ethernet link and traffic, PoE and the PoE-to-USB handover, the OLED socket, current draw (no USB power meter), the second assembled board.
- **One freeze, cause not found (2026-12-18):** after the XLR measurements the board stopped answering on its console while still listed as a USB device. It also ignored the 1200-baud restart request, so the whole program was stuck, not only the console. All five ports were on. RESET brought it back. During that window the user measured between the DMX pins with a multimeter and plugged a USB hub (with network and video adapters) into the computer; the board's own cable was not moved.
  - Not reproduced by: the same on/off command sequence; seven minutes idle with all ports on and the console closed; one hub replug with all ports on; eight more minutes polled every three seconds (157 polls, VBUS 5.07 to 5.08 V), during which the user was asked to replug the hub and measure again.
  - Open suspects: a supply dip or USB disturbance when the hub was first plugged in, or a static discharge into an XLR pin while measuring. Neither is shown.
- **Watchdog added to both firmwares (2026-12-18),** because of that freeze. A stopped program now ends in a restart; a restart returns every pin to its reset state, so the board's pull-downs switch all ports off.
  - Bring-up firmware: 8 s (its longest command waits 3 s). New command `hang` stops the program on purpose; `status` shows whether the last start was by the watchdog.
  - Product firmware: 2 s. Core 0 feeds the watchdog only while core 1 (DMX output) has completed a round of its loop within the last 0.5 s, so a stop on either core restarts the board. `status` reports a watchdog start.
  - Tested on the board (bring-up firmware): with all five ports on, `hang` led to a restart within 13 s of the command, ports off, `status` reporting a watchdog start. USB boot mode still held for 14 s after `boot`, so the watchdog does not cut loading short. The 13 host tests pass.
  - Not tested: the product firmware's watchdog on the board (the product firmware has not been loaded yet), and a stop of core 1 alone.
  - The watchdog does not explain the freeze. It only limits what a freeze costs.
- **DMX output read back through an RS485 adapter: not working yet (2026-12-18).** The user connected a USB RS485 adapter (FTDI) to port 1.
  - Adapter to board: port 1 sees 50 000 edges per second when the adapter sends at 250 kbaud, but its receive pin is high 99.5 % of the time whether the adapter sends 0x00 or 0xFF. It sees only short spikes at each edge, not the levels.
  - Board to adapter: the adapter receives no bytes at all, with DMX frames or with the line held low.
  - Both fit an adapter wired to XLR pins 3 and 1 instead of 3 and 2 (pins 1 and 2 swap places when a 5-pin XLR is viewed from the other side). They would also fit an open connection on pin 2 of port 1. Not decided yet.
  - Checked and ruled out: the design connects Y and A to pin 3 and Z and B to pin 2; the firmware's debug UART does not use port 1's pins.
  - New bring-up commands for this: `hold P 0|1` drives the line steadily for 20 s; `rx` now also reports the share of time the line is high.
- **Second freeze, and a likely cause (2026-12-18, 19:20):** the console stopped answering again in the same way. The watchdog (8 s) did not restart the board, so the program is still running and only the USB serial link is dead.
  - The computer's power log shows it slept from 17:32 to 18:40, just before this freeze, and from 16:05 to 16:22, just before the first one. No freeze has occurred without a sleep in between.
  - Likely cause: the USB link does not recover when the computer suspends and resumes the bus. Whether the fault is in the firmware's USB stack or on the computer's side is not known. Not yet reproduced on purpose.
  - This replaces the earlier suspects (hub, static discharge), which no longer have anything pointing to them.
- **Port 1's driver measured with a multimeter (2026-12-18):** XLR pin 3 to pin 2 reads +0.61 V at rest, +2.77 V with the line held high and -2.49 V with the line held low (`hold 1 1`, `hold 1 0`). The driver, the isolator and the bias network on port 1 work. The missing data at the RS485 adapter is therefore on the adapter's side (wiring, the adapter, or how it is read), not the board's.
- **Adapter to board works once the adapter is plugged in properly (2026-12-18):** with the adapter sending 0x00 at 250 kbaud, port 1's receive pin is high 10.0 % of the time with 50 004 edges per second, as it should be. The earlier "spikes only" result came from a poor connection. Board to adapter has not been retested yet.
- **Third freeze, 19:27, without any computer sleep:** the console went silent right after that receive test. So sleep is not the cause, or not the only one. The watchdog again did not restart the board, and the device does not re-connect. All three freezes happened with the RS485 adapter attached to the computer; whether that matters is not known.
- **DMX output of port 1 verified with the RS485 adapter (2026-12-18):** the adapter (250 kbaud, 8 data bits, 2 stop bits) received 88 of 88 frames exactly right at each of the levels 0, 1, 85, 128, 170, 254 and 255: 616 frames, each a break, start code 0 and 512 slots, at 43.8 frames per second. Not covered: the break and mark-after-break lengths (the adapter cannot time them), ports 2 to 5, and RDM.
- **Freezes, what is known after three (2026-12-18):** in the third one, LED commands sent blind did not light the LEDs, so commands no longer reach the program; yet the watchdog does not fire, so the main loop keeps running. The USB link on the board, or the computer's side of it, stops passing data. Each freeze came some minutes after `dmx` test sends; the two long runs without any `dmx` command (about 15 minutes) had no freeze. That link is a suspicion, not shown.
- **All five DMX ports tested in both directions (2026-12-18, 19:35 to 19:38)** with `firmware/tools/port_test.py` and the RS485 adapter moved from port to port. Every port passed both checks:
  - Sending: 88 of 88 frames received exactly right by the adapter (level 170, 512 slots).
  - Receiving: with the adapter sending 0x00 and then 0xFF at 250 kbaud, the port's receive pin was high 18.2 % and 90.9 % of the time (expected 18 % and 91 %), and quiet with the adapter silent.
  - Still not covered: break and mark-after-break timing, RDM, a real fixture, and the product firmware.
- **Fourth freeze, 19:39:** the console was silent at the first command after the five-port test, about 40 s after the test's last command had been answered. The test itself ran without a break in between.
- **Fifth freeze, caught by a watcher at 19:53:13 (2026-12-18):** it happened when the user moved the adapter's XLR plug from port 1 to port 2. A diagnostic build showed LED 5 blinking (program running) and the "USB link active" LED off: the board's USB stack believed it was no longer set up, or suspended, while the computer still listed the device. The saved register state was lost through a mistake in reading it out. Working theory: plugging a cable whose ground is the computer's ground into an XLR gives a short disturbance that the board's USB side reads as a bus event the computer never sent. The earlier freezes all followed handling of the XLR side too.
- **Cause of the freezes found (2026-12-18, 19:56):** reproduced by moving the adapter's XLR plug between ports; the freeze came within 30 s. State saved by the diagnostic build: device set up, bus suspended, no start-of-frame packets arriving, address kept, pull-up on (SIE_STATUS 40051015). So the computer's USB port stops talking to the board, and the board correctly sees a suspended bus that never resumes; the computer still lists the device. The firmware was not stuck.
  - Working explanation, not proven: plugging a cable whose ground is the computer's ground into an XLR sends a disturbance through the board and the USB cable, and the computer's port shuts down on it.
  - Firmware workaround being tested: if the bus stays suspended for 1.5 s, leave the bus for 0.5 s and re-join once, which makes the computer set the board up again.
  - Open hardware question for a later board revision: the path of that disturbance (isolation barrier capacitance, XLR shell network, USB shield) and whether a common-mode choke or stitching capacitance is needed.
- **USB recovery added to both firmwares (2026-12-18).** If the bus stays suspended for 1.5 s, the board leaves the bus for 0.5 s and re-joins, once per suspend. `status` shows how often this happened.
  - First test (bring-up firmware, 19:59): the user moved the XLR plug between ports several times; the link dropped once and was back 2.5 s later by itself, reconnect count 1.
  - Setup during these tests: the adapter's GND is wired to XLR pin 1, and the computer was on its charger.
  - Not tested: the product firmware's version on the board; behaviour when the computer really sleeps (the board re-joins once, which the computer should ignore until it wakes).
  - This is a workaround. The disturbance itself is a hardware matter and stays open for a later board revision.
  - Second test (20:01): no freeze at the end, but the log is unusable: two watchers ran at once and took each other's replies.
  - Third test (20:03 to 20:05, one watcher, about ten plug moves): every poll answered, reconnect count 0, running time 136 s without a restart. The disturbance did not occur in this round; it is occasional.
  - `status` in the bring-up firmware now also shows the running time and the processor's reset cause.
- **Product firmware on the board for the first time (2026-12-18, 20:10), USB mode, USB power.** It shows up as "Iridian Node" with a console.
  - `status`: power from USB, offer 1.5 A, 5 ports allowed, all five ports sending, MAC address read.
  - DMX at the adapter on port 1: a steady stream of 514-byte frames (break, start code, 512 slots) at about 43 frames per second. `fill 1 11` gave level 11 on every slot; `set` of channels 1, 256 and 512 arrived exactly, 129 of 129 full frames.
  - `end 1` (source stops): the port reported "lost: holding" and kept sending the last levels, as the default setting says.
  - `boot` restarts into USB boot mode, and the firmware loads again from there.
  - Not tested: the link to our own software, Ethernet (Art-Net, sACN), PoE, ports 2 to 5 at the adapter under this firmware, the watchdog (this firmware has no command to stop itself), the USB recovery, RDM.
- **OLED status screen in the product firmware (2026-12-18).** `core/screen.c` decides the text and draws it with a 5 x 7 font; `app/oled.c` drives an SSD1306 (128 x 64, address 0x3C) and sends one changed text line per pass of the main loop.
  - Shown: mode (USB or ETH), the network line (address, "No network cable", "Getting an address"; `*` after an address that is not from DHCP), the power source, a warning with the port count when the supply cannot feed all ports, and per port its universe and state.
  - The display may be missing or plugged in later: the firmware looks for it every 2 s and sets it up again every 10 s.
  - The I2C bus now runs at 400 kHz after the MAC address has been read.
  - On the board: `status` reports "Display: connected". What the screen shows has to be confirmed by eye. `docs/oled-preview.png` shows three example screens drawn by the same code.
- **Ethernet tested on the board (2026-12-18), product firmware, powered from USB (1.5 A), cable to the computer with Internet Sharing.**
  - Link and address: chip OK, cable connected, 192.168.2.2 from DHCP; three pings answered in about 0.7 ms.
  - Art-Net discovery: ArtPoll was answered with five ArtPollReply packets, one per port (universes 1 to 5, long name "Iridian Node 17C3A8", the board's MAC address).
  - Art-Net levels: ArtDmx to universes 1 to 5 at 40 Hz made all five ports "live"; the RS485 adapter on port 1 received 108 of 108 full frames with exactly universe 1's levels.
  - sACN levels (unicast, priority 100): the same, 107 of 107 frames at the adapter, all five ports "live".
  - After the source stopped, port 1 went to "lost: holding".
  - 1743 frames received, 0 errors.
  - Not tested: sACN multicast, a real router's DHCP, the fixed 2.x.y.z address, traffic from another device, PoE, ports 2 to 5 at the adapter, RDM over Art-Net.
- **All five DMX outputs tested under the product firmware (2026-12-18, 20:33 to 20:34)** with `firmware/tools/product_port_test.py`: Art-Net to universes 1 to 5 over Ethernet, each with its own levels, and the RS485 adapter moved from port to port. Every port put out exactly its own universe's levels: 129 or 130 of 129 or 130 full frames per port. A first run failed on faults in the script (it could not send from the terminal tab, and old frames were left in the adapter's buffer); both are fixed.
  - Not covered: receiving on the ports under the product firmware (it has no command for that), break timing, RDM.
- **RDM on the ports: first version, tested with a simulated fixture (2026-12-18)**.
  - New in the product firmware: a port can send one RDM request between two DMX frames, let go of the line, and collect the answer (`core/dmx_output`, `app/dmx_in.pio`). One receiver on the third PIO block serves all five ports, since only one port listens at a time. Console commands `rdm`, `info`, `addr` and `rdmwait`. RDM is not yet reachable from Art-Net or the USB link.
  - Tested on port 1 with `firmware/tools/rdm_fixture.py`, which makes the RS485 adapter answer as RDM fixtures. One fixture: found, in 8 requests, also when searched twice. Three fixtures answering at once: all three found (196 requests, 14 s). Device information read, start address set to 37 and 101 and read back, a UID that does not exist gave "No answer".
  - **The timing is not tested.** The adapter answers in 20 to 45 ms; RDM allows 2 ms. For the test the port's wait was raised to 60 and 100 ms with `rdmwait`. The standard wait (2.8 ms) is the default and is restored with `rdmwait P 3`.
  - DMX during RDM: while two searches ran at standard timing, 171 of 171 full DMX frames at the adapter had the right levels, and the rate stayed at 43 per second. With no fixture, a search takes 0.15 s.
  - Host tests: 8 new ones for the port logic (14 test programs pass).
  - **All five ports (21:08 to 21:12)** with `firmware/tools/rdm_port_test.py`, the adapter moved from port to port, three simulated fixtures, 60 ms wait: on every port all three were found (196 requests, 14.2 s), device information was read, and the start address was set and read back.
  - Not tested: real fixtures, answer timing, collisions on a real line (the script mixes the answers the way the standard describes), RDM while Art-Net is running.
