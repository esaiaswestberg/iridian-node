#!/usr/bin/env python3
"""Tests the DMX outputs under the product firmware, one port at a time.

Sends Art-Net to universes 1 to 5 over the network, each with its own levels,
and checks with a USB RS485 adapter that each port puts out exactly the levels
of its own universe. Expects the default mapping: port N sends universe N.

Usage (macOS, standard library only):
  python3 product_port_test.py NODE_IP ADAPTER PORT [PORT ...]
  python3 product_port_test.py 192.168.2.2 /dev/cu.usbserial-XXXX 2 3 4 5
"""
import fcntl, os, re, select, socket, struct, sys, termios, threading, time

IOSSIOSPEED = 0x80085402      # macOS: set a non-standard speed
MOVE_S = int(os.environ.get("MOVE_S", "20"))   # time to move the adapter, in seconds


def say(text=""):
    print(time.strftime("%H:%M:%S ") + text if text else "", flush=True)


def levels(universe):
    """512 levels that differ per universe and never contain a zero."""
    d = bytearray([10 + universe] * 512)
    d[0], d[255], d[511] = 200 + universe, 77, 100 + universe
    return bytes(d)


def art_dmx(universe, sequence):
    return (b"Art-Net\0" + struct.pack("<H", 0x5000) +
            bytes([0, 14, sequence, 0, universe & 0xFF, universe >> 8]) +
            struct.pack(">H", 512) + levels(universe))


def send_forever(ip, stop, failed):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sequence = 1
    while not stop.is_set():
        try:
            for universe in range(1, 6):
                s.sendto(art_dmx(universe, sequence), (ip, 6454))
        except OSError as e:
            failed.append(str(e))
            return
        sequence = sequence % 255 + 1
        time.sleep(0.025)


def capture(adapter, seconds):
    # Throw away what was received before now: some of it is still on its way
    # through the adapter and the computer.
    termios.tcflush(adapter, termios.TCIFLUSH)
    end = time.time() + 1.0
    while time.time() < end:
        if select.select([adapter], [], [], 0.05)[0]:
            try:
                os.read(adapter, 65536)
            except OSError:
                pass
    out, end = b"", time.time() + seconds
    while time.time() < end:
        if select.select([adapter], [], [], 0.05)[0]:
            try:
                out += os.read(adapter, 65536)
            except OSError:
                pass
    return out


def main():
    ip, ports = sys.argv[1], [int(p) for p in sys.argv[3:]]
    adapter = os.open(sys.argv[2], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    a = termios.tcgetattr(adapter)
    a[0] = a[1] = a[3] = 0
    a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL | termios.CSTOPB
    termios.tcsetattr(adapter, termios.TCSANOW, a)
    fcntl.ioctl(adapter, IOSSIOSPEED, struct.pack("L", 250000))

    stop, failed = threading.Event(), []
    threading.Thread(target=send_forever, args=(ip, stop, failed), daemon=True).start()
    time.sleep(0.5)
    if failed:
        say(f"Cannot send to {ip}: {failed[0]}. Stopping.")
        return 1
    say(f"Sending Art-Net to {ip}, universes 1 to 5")
    results = {}
    for i, port in enumerate(ports):
        say()
        say(f"=== PORT {port} ===  >>> MOVE THE ADAPTER TO PORT {port} NOW <<<")
        for left in range(MOVE_S, 0, -5):
            say(f"   connect the adapter to port {port}: {left} s left")
            time.sleep(min(5, left))
        if failed:
            say(f"Sending to {ip} stopped: {failed[0]}. Stopping.")
            return 1
        say(f"Reading port {port} for 3 s")
        raw = capture(adapter, 3)
        # each frame arrives as: 00 (the break), 00 (start code), 512 slots
        frames = [raw[m.start():m.end()] for m in re.finditer(rb"\x00\x00[^\x00]+", raw)]
        full = [f for f in frames if len(f) == 514]
        right = sum(f[2:] == levels(port) for f in full)
        other = {f[2] - 200 for f in full if f[2:] != levels(port) and 201 <= f[2] <= 205}
        ok = right >= 80 and right == len(full)
        say(f"   {len(raw)} bytes, {len(full)} full frames, {right} with exactly universe {port}'s levels"
            + (f"; saw universe {sorted(other)} instead" if other else ""))
        say(f"   Result: {'PASS' if ok else 'FAIL'}")
        results[port] = ok
        say(f"Port {port} done. Leave the adapter until the next line tells you to move it."
            if i + 1 < len(ports) else f"Port {port} done. That was the last port.")
    stop.set()
    say()
    say("=== SUMMARY ===")
    for port, ok in results.items():
        say(f"Port {port}: {'PASS' if ok else 'FAIL'}")
    return 0 if all(results.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
