# USB protocol

How software on a computer talks to the Iridian Node over USB. Protocol version 1.

The firmware side is `firmware/core/usb_link.c`. Its tests check the example below.

## Finding the device

| | |
| --- | --- |
| Vendor and product ID | `2e8a:0009`. A placeholder until we have our own: other Raspberry Pi boards use it too, so check the product name as well |
| Manufacturer | `Iridian` |
| Product | `Iridian Node` |
| Serial number | 16 hex digits, different on every board |
| Interface | The one with class `ff`, subclass `49`, protocol `01` (interface 2) |
| Endpoints | Bulk OUT `03` and bulk IN `83`, 64-byte packets |

Interfaces 0 and 1 are a serial port with a console for testing. On macOS and Linux no driver is needed (on Linux, a permission rule may be). Windows needs a descriptor that is not written yet.

## Messages

Both directions carry a stream of messages. A message may be split over several USB packets and transfers, and one transfer may hold several messages. All numbers are little-endian.

| Byte | Field | |
| --- | --- | --- |
| 0–1 | Magic | `49 4e` ("IN") |
| 2 | Type | See below |
| 3 | Port | 1–5, or 0 where no port is meant |
| 4–5 | Token | Chosen by the computer. An answer has the token of its request |
| 6–7 | Length | Bytes of payload, 0–512 |
| 8… | Payload | |
| last 2 | CRC | CRC-16/CCITT-FALSE (polynomial `1021`, start value `ffff`) of everything before it |

USB already protects data against errors. The CRC is there so that a program that stopped half-way through a message cannot garble the next program's first one. For the same reason the node forgets half a message after 250 ms.

## From the computer

| Type | Name | Payload | Answer |
| --- | --- | --- | --- |
| `01` | Hello | – | `81` Info |
| `02` | Levels | 0–512 channel levels. Channels left out become 0 | None |
| `03` | End | –. Port 0 means all ports | None |
| `04` | Get status | – | `84` Status |
| `05` | Get port | – | `85` Port settings |
| `06` | Set port | Port settings | `80` OK |
| `07` | Boot | `BOOT` (4 bytes) | None: restarts in USB boot mode, for loading firmware by hand |

Types `10`–`1f` are kept for RDM and `20`–`2f` for firmware updates.

Anything the node cannot do is answered with `ff` Error. A message with a wrong CRC gets no answer.

### Sending levels

Send each port's levels whenever they change, and **at least once a second** even if they do not. After 2.5 s of silence the port counts as having lost its signal, and holds, fades or stops, according to its settings. There is no use in sending faster than 44 times a second.

Send End when stopping on purpose: the port then goes into signal loss at once.

Levels and End work only when the mode switch is at USB. Otherwise the answer is Error 3. Everything else works in both modes.

Read the IN endpoint all the time. The node drops answers that the computer does not collect.

## From the node

### `80` OK

No payload.

### `81` Info

| Byte | Field |
| --- | --- |
| 0 | Protocol version: 1. Goes up when old software would no longer work |
| 1 | Number of ports: 5 |
| 2–3 | Firmware version |
| 4–9 | MAC address |

More fields may be added at the end of this and the other answers, so accept longer ones.

### `84` Status

| Byte | Field |
| --- | --- |
| 0 | Mode switch: 0 USB, 1 Ethernet |
| 1 | Power from: 0 USB, 1 PoE |
| 2 | USB-C source offers: 0 default (0.5 A), 1 1.5 A, 2 3 A |
| 3 | How many ports the power is enough for. Fewer than 5: warn the user |
| 4… | 10 bytes for each port, port 1 first |

For each port:

| Byte | Field |
| --- | --- |
| 0 | Bit 0: switched on. Bit 1: sending DMX |
| 1 | Signal: 0 none yet, 1 live, 2 lost and holding, 3 lost and fading, 4 lost and dark, 5 lost and stopped |
| 2–5 | DMX frames sent |
| 6–9 | DMX frames that got stuck (a fault if not 0) |

### `85` Port settings

The same layout as the payload of Set port.

| Byte | Field |
| --- | --- |
| 0–1 | Art-Net and sACN universe, 0–32767. 0 is not valid for sACN |
| 2 | In Ethernet mode, listen to: 0 both, 1 Art-Net, 2 sACN |
| 3 | On signal loss: 0 hold, 1 fade to dark, 2 stop sending |
| 4–7 | Fade time in milliseconds, at most 60000 |

Settings are lost at power-off for now.

### `ff` Error

| Byte | Field |
| --- | --- |
| 0 | 1: unknown type. 2: wrong port, length or value. 3: the mode switch is not at USB |
| 1 | Type of the message that caused it |

## Example

Levels for port 2, channels 1–3 at 255, 128 and 0, with token `1234`:

```
49 4e 02 02 34 12 03 00 ff 80 00 94 db
```
