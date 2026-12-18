# Iridian Node firmware

| Folder | What it is |
| --- | --- |
| `src/`, `boards/` | Bring-up firmware: tests the hardware of the first boards |
| `app/` | Product firmware, not finished: Ethernet (Art-Net and sACN) or USB to live DMX |
| `core/` | The part of the product firmware that needs no board |
| `tests/` | Tests of `core/` that run on the computer |

## Bring-up firmware

A small test program for the first boards. It gives a console on the USB-C
port with one command per piece of hardware. It is not the product firmware;
it only proves that the board works.

On start it puts everything in a safe state: all port power switches off, all
DMX drivers disabled, LEDs off, W5500 left in reset.

### Build

Needs CMake, Ninja, the Arm GNU toolchain (`arm-none-eabi-gcc`) and the
Raspberry Pi Pico SDK 2.x (built and checked with 2.2.0), with its lwIP library:
run `git submodule update --init lib/lwip` in the SDK folder. The first build
downloads and builds `picotool`.

```bash
cmake -S firmware -B firmware/build -G Ninja -DPICO_SDK_PATH=/path/to/pico-sdk
```

```bash
cmake --build firmware/build
```

The results are `firmware/build/bringup.uf2` and the product firmware,
`firmware/build/iridian_node.uf2`.

### Load

A blank board starts in USB boot mode and shows up as a drive; copy
`bringup.uf2` onto it. On a board that already runs firmware, hold BOOT,
press RESET, release BOOT. The `boot` console command does the same.

### Use

Open the board's USB serial port in a terminal program (any baud rate) and
type `help`.

| Command | What it checks |
| --- | --- |
| `status` | VBUS voltage, CC voltages and the USB current offer, PoE or USB supply, mode switch, which ports are on, how often the board re-joined the USB bus by itself, running time, reset cause, whether the watchdog caused the last start |
| `port N on` / `off` | The port's power switch (measure 3.3 V on the ADM2587E supply, and the isolated 3.3 V) |
| `led N on` / `off`, `leds` | Port LEDs |
| `dmx N [level]` | 2 s of DMX on port N, every channel at `level` (check with a fixture or logic analyser) |
| `rx N` | The receive pin of port N: idle level and edge count over 1 s |
| `eth` | W5500 reset, version register (0x04), link |
| `i2c`, `mac` | I2C scan; MAC address from the EEPROM |
| `oled on` / `off` | Lights every pixel of an SSD1306 display |
| `boot` | Restart in USB boot mode |
| `hold P 0\|1` | Drives port P's line steadily low (0) or high (1) for 20 s, to measure the driver with a multimeter between XLR pins 3 and 2 |
| `hang` | Stops the program on purpose. The watchdog should restart the board within 8 s, with all ports off; `status` then says the last start was by the watchdog |

### Port test with an RS485 adapter

`tools/port_test.py` tests ports one at a time with a USB RS485 adapter wired to
XLR pins 2 (B, data -) and 3 (A, data +). For each port the board sends DMX to the
adapter, then the adapter sends to the port, then it waits 20 s for the adapter to
be moved to the next port. It prints what it is doing and a summary at the end.

```bash
python3 firmware/tools/port_test.py /dev/cu.usbmodem101 /dev/cu.usbserial-XXXX 1 2 3 4 5
```

macOS only (it sets the 250 kbaud speed the macOS way); standard library only.

`tools/product_port_test.py` is the same idea for the product firmware in
Ethernet mode: it sends Art-Net to universes 1 to 5, each with its own levels,
and checks that each port puts out exactly its own universe.

```bash
python3 firmware/tools/product_port_test.py 192.168.2.2 /dev/cu.usbserial-XXXX 1 2 3 4 5
```

`rx` on an unconnected port should report level 1 and no edges (the line bias
holds it idle). The console runs one command at a time, so to see a port
receive, feed it from another DMX source and run `rx`.

### Rules the firmware follows

- A port's TX and DIR pins are released before its power switch is turned
  off, so the unpowered ADM2587E is not fed through its inputs.
- Pin numbers are only in `src/pins.h` and must match `main.ato`.

## Product firmware

`iridian_node.uf2` sends DMX on all ports at about 44 frames a second. It is
built and loaded like the bring-up firmware. Every channel is 0 at start.

### Ethernet

With the mode switch at `ETH`, ports 1-5 follow Art-Net and sACN universes 1-5.
The address comes from DHCP. After 15 s without one the node uses a fixed
address, 2.x.y.z, and keeps asking; `status` shows it. Universes and names can be
changed from Art-Net software, but go back to the defaults at power-off.

### USB

With the mode switch at `USB`, the ports follow our own software on the computer.
[docs/usb-protocol.md](../docs/usb-protocol.md) describes the messages. No software
sends them yet.

### Console

For testing, the USB-C port also has a serial console, in both modes. `P` is a port (1-5) or `all`.

| Command | What it does |
| --- | --- |
| `status` | Power source, network, and what each port is doing |
| `set P C L` | Channel C (1-512) to level L (0-255) |
| `fill P L` | Every channel to level L |
| `loss P hold` / `fade` / `stop` | What the port does on signal loss |
| `end P` | Acts as if the source had stopped |
| `rdm P` | Finds the RDM devices on the port and lists their UIDs |
| `info P UID` | Asks a device what it is (UID as `7FF0:0000F001`) |
| `addr P UID N` | Sets a device's DMX start address |
| `rdmwait P MS` | How long the port waits for RDM answers. 3 is the standard (2.8 ms); more is only for a simulated device |
| `boot` | Restart in USB boot mode |

Levels set by hand count as a signal, so 10 s after the last command the port
goes into signal loss. The default, hold, keeps the levels.

### RDM test with a simulated fixture

`tools/rdm_fixture.py` makes a USB RS485 adapter act as one or more RDM
fixtures. It answers discovery, mute and un-mute, device information, and
reading and setting the DMX start address.

```bash
python3 firmware/tools/rdm_fixture.py /dev/cu.usbserial-XXXX 3
```

The number is how many fixtures to simulate. Then, on the console, with the
adapter on port 1:

```text
rdmwait 1 60
rdm 1
info 1 7FF0:0000F001
addr 1 7FF0:0000F001 37
rdmwait 1 3
```

`tools/rdm_port_test.py` does this for one port after another, telling you
when to move the adapter:

```bash
python3 firmware/tools/rdm_port_test.py /dev/cu.usbmodem101 /dev/cu.usbserial-XXXX 1 2 3 4 5
```

A USB adapter answers in 20 to 45 ms; RDM allows 2 ms. `rdmwait` makes the port
wait longer, so this tests the messages and the logic, not the timing. With the
longer wait a search for three fixtures takes about 14 s, most of it waiting on
empty ranges; at standard timing an empty port is searched in 0.15 s.

### How it works

- Core 1 only sends DMX. Core 0 does everything else.
- `dmx_out.pio` makes the whole signal in hardware, one state machine per port,
  fed by DMA. The processor only starts each frame.
- An RDM request goes out between two DMX frames, with the same state machine.
  The port then lets go of the line and `dmx_in.pio` (one receiver, on the
  third PIO block, pointed at whichever port is listening) collects the answer.
  At most every other packet on a port is RDM, so DMX keeps at least half its
  rate. RDM is only reachable from the console so far.
- Ethernet uses the W5500 as a plain network card, with the lwIP library doing
  the networking. `net.c` joins the two and the protocol core.
- `usb.c` makes the USB-C port two devices in one: a serial port for the console
  and the link to our software.
- Ports come on one at a time. From a source that offers only 0.5 A, only the
  first three come on (two in Ethernet mode).

## Protocol core

`core/` is plain C11 with no Pico SDK and no hardware access, so it can be
tested on a computer before the boards arrive. The bring-up firmware does not
use it.

| File | What it does |
| --- | --- |
| `dmx` | One universe of data per port; DMX timing and refresh rate |
| `dmx_output` | Runs one port's output: power, frames, signal loss, RDM requests and their answers |
| `power_budget` | How many ports the power source can feed |
| `node` | Art-Net and sACN: which port a packet is for, which sender to follow, answers to controllers. |
| `usb_link` | The link to our own software over USB |
| `rdm` | RDM packets: encode, decode, checksum, UIDs, discovery messages |
| `rdm_discovery` | Finds every RDM device on a port by binary search |
| `artnet` | ArtPoll, ArtPollReply, ArtDmx and ArtAddress: read and write |
| `sacn` | sACN data packets: read |
| `w5500` | Driver for the Ethernet chip |
| `signal_loss` | Hold the last frame, fade to blackout or stop sending when the source goes silent |

The rest of the firmware gives it bytes and the time, and it gives back data.
`rdm_discovery_step` sends one request per call through a function the caller
supplies, so DMX frames can go out in between.

### Run the tests

Needs CMake and a C compiler (on a Mac, the Xcode command line tools).

```bash
cmake -S firmware/tests -B firmware/tests/build -DPICO_SDK_PATH=/path/to/pico-sdk && cmake --build firmware/tests/build && ctest --test-dir firmware/tests/build --output-on-failure
```

The SDK is needed only for its lwIP library. Without it, the `net` test (the whole
Ethernet path, on a simulated chip) is left out.

The tests stop on any read or write outside a buffer (compiler sanitizers). Add
`-DSANITIZE=OFF` to the first command for a compiler without them. The test
runner is `tests/test.h`.
