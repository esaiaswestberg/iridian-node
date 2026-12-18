#!/usr/bin/env python3
"""Pretends to be one or more RDM fixtures, on a USB RS485 adapter.

Connect the adapter to a DMX port (A to XLR pin 3, B to pin 2, GND to pin 1).
The script listens for RDM requests from the Iridian Node and answers them as
real fixtures would: discovery, mute and un-mute, device information, and the
DMX start address.

    python3 firmware/tools/rdm_fixture.py /dev/cu.usbserial-XXXX [fixtures] [seconds]

A USB adapter answers far too slowly for RDM (it must start within 2 ms, and
USB alone takes about 16 ms). So set the port to wait longer first, on the
product firmware's console:  rdmwait 1 100
This tests the messages and the logic, not the timing.

macOS only (it sets the 250 kbaud speed the macOS way); standard library only.
"""
import fcntl
import os
import select
import struct
import sys
import termios
import time

IOSSIOSPEED = 0x80085402
TIOCSBRK = getattr(termios, "TIOCSBRK", 0x2000747B)
TIOCCBRK = getattr(termios, "TIOCCBRK", 0x2000747A)

DISCOVERY, GET, SET = 0x10, 0x20, 0x30
DISC_UNIQUE_BRANCH, DISC_MUTE, DISC_UN_MUTE = 0x0001, 0x0002, 0x0003
DEVICE_INFO, DMX_START_ADDRESS = 0x0060, 0x00F0
ACK, NACK = 0, 2
BROADCAST = 0xFFFFFFFFFFFF
FOOTPRINT = 4

T0 = time.time()


def say(text):
    print(f"{time.time() - T0:8.3f}  {text}", flush=True)


def uid_text(uid):
    return f"{uid >> 32:04X}:{uid & 0xFFFFFFFF:08X}"


class Fixture:
    def __init__(self, uid):
        self.uid, self.muted, self.address = uid, False, 1

    def matches(self, dest):
        if dest == self.uid or dest == BROADCAST:
            return True
        return dest & 0xFFFFFFFF == 0xFFFFFFFF and dest >> 32 == self.uid >> 32


def packet(dest, src, transaction, kind, cc, pid, pd=b""):
    body = (bytes([0xCC, 0x01, 24 + len(pd)]) + dest.to_bytes(6, "big") + src.to_bytes(6, "big") +
            bytes([transaction, kind, 0, 0, 0, cc]) + struct.pack(">HB", pid, len(pd)) + pd)
    return body + struct.pack(">H", sum(body) & 0xFFFF)


def discovery_answer(uid):
    """No break and no header: every byte twice, so that collisions show."""
    coded = b"".join(bytes([b | 0xAA, b | 0x55]) for b in uid.to_bytes(6, "big"))
    total = sum(coded) & 0xFFFF
    return (b"\xFE" * 7 + b"\xAA" + coded +
            bytes([total >> 8 | 0xAA, total >> 8 | 0x55, total & 0xFF | 0xAA, total & 0xFF | 0x55]))


def find_packets(buf):
    """Every whole RDM packet in the received data, in order, each with whether
    it is the last thing received (the line has gone quiet after it). Returns
    the packets and how many bytes are used up."""
    packets, used, i = [], 0, 0
    while True:
        i = buf.find(b"\xCC\x01", i)
        if i < 0 or i + 3 > len(buf):
            break
        end = i + buf[i + 2] + 2
        if buf[i + 2] < 24 or end > len(buf) or \
                sum(buf[i:end - 2]) & 0xFFFF != buf[end - 2] << 8 | buf[end - 1]:
            i += 1      # DMX levels that look like a start, or a packet still arriving
            continue
        packets.append((bytes(buf[i:end]), end == len(buf)))
        used = i = end
    return packets, used


def answer(fixtures, req):
    """What goes back on the line: (bytes, with a break first?), or None."""
    dest, src = int.from_bytes(req[3:9], "big"), int.from_bytes(req[9:15], "big")
    transaction, cc, pid = req[15], req[20], req[21] << 8 | req[22]
    pd = req[24:24 + req[23]]
    if cc & 1:
        return None   # an answer (our own, echoed back), not a request

    if cc == DISCOVERY and pid == DISC_UNIQUE_BRANCH:
        lower, upper = int.from_bytes(pd[0:6], "big"), int.from_bytes(pd[6:12], "big")
        there = [f for f in fixtures if not f.muted and lower <= f.uid <= upper]
        say(f"discovery {uid_text(lower)} to {uid_text(upper)}: {len(there)} answering")
        if not there:
            return None
        # Several at once collide: on a real line the bytes mix.
        mixed = bytearray(24)
        for f in there:
            mixed = bytearray(a | b for a, b in zip(mixed, discovery_answer(f.uid)))
        return bytes(mixed), False

    out = None
    for f in fixtures:
        if not f.matches(dest):
            continue
        kind, data = ACK, b""
        if cc == DISCOVERY and pid in (DISC_MUTE, DISC_UN_MUTE):
            f.muted = pid == DISC_MUTE
            data = b"\x00\x00"
            say(f"{uid_text(f.uid)}: {'muted' if f.muted else 'un-muted'}")
        elif cc == GET and pid == DEVICE_INFO:
            data = struct.pack(">HHHIHBBHHB", 0x0100, 0x0001, 0x0101, 0x01000000,
                               FOOTPRINT, 1, 1, f.address, 0, 0)
            say(f"{uid_text(f.uid)}: asked for device information")
        elif cc == GET and pid == DMX_START_ADDRESS:
            data = struct.pack(">H", f.address)
            say(f"{uid_text(f.uid)}: asked for its start address ({f.address})")
        elif cc == SET and pid == DMX_START_ADDRESS and len(pd) == 2:
            f.address = pd[0] << 8 | pd[1]
            say(f"{uid_text(f.uid)}: start address set to {f.address}")
        else:
            kind, data = NACK, b"\x00\x00"   # unknown parameter
            say(f"{uid_text(f.uid)}: refused command {cc:02X}, parameter {pid:04X}")
        if dest == f.uid:   # nobody answers a broadcast
            out = packet(src, f.uid, transaction, kind, cc + 1, pid, data), True
    return out


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    seconds = float(sys.argv[3]) if len(sys.argv) > 3 else None
    fixtures = [Fixture(0x7FF00000F000 + n) for n in range(1, count + 1)]

    adapter = os.open(sys.argv[1], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    a = termios.tcgetattr(adapter)
    a[0] = a[1] = a[3] = 0
    a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL | termios.CSTOPB
    termios.tcsetattr(adapter, termios.TCSANOW, a)
    fcntl.ioctl(adapter, IOSSIOSPEED, struct.pack("L", 250000))
    termios.tcflush(adapter, termios.TCIOFLUSH)

    say("Simulated fixtures: " + ", ".join(uid_text(f.uid) for f in fixtures))
    say("Listening. Stop with Ctrl-C.")
    buf, received, requests, answers = bytearray(), 0, 0, 0
    try:
        while seconds is None or time.time() - T0 < seconds:
            if not select.select([adapter], [], [], 0.2)[0]:
                continue
            try:
                data = os.read(adapter, 65536)
            except OSError:
                continue
            received += len(data)
            buf += data
            packets, used = find_packets(buf)
            buf = buf[used:][-600:]
            for req, line_quiet in packets:
                requests += 1
                reply = answer(fixtures, req)
                # If more came after the request, the Node is not waiting for
                # an answer any more.
                if not reply or not line_quiet:
                    continue
                data, with_break = reply
                if with_break:
                    fcntl.ioctl(adapter, TIOCSBRK)
                    time.sleep(0.002)
                    fcntl.ioctl(adapter, TIOCCBRK)
                    time.sleep(0.002)
                os.write(adapter, data)
                answers += 1
    except KeyboardInterrupt:
        pass
    say(f"Done: {received} bytes heard, {requests} RDM requests, {answers} answered")
    for f in fixtures:
        say(f"  {uid_text(f.uid)}: start address {f.address}, {'muted' if f.muted else 'not muted'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
