#!/usr/bin/env python3
"""Tests DMX ports one at a time with a USB RS485 adapter and the bring-up firmware.

For each port:
  1. the board sends DMX and the adapter must receive every frame exactly;
  2. a 5 s pause;
  3. the adapter sends and the port must read it correctly;
  4. a 20 s pause to move the adapter to the next port.

Usage (macOS, standard library only):
  python3 port_test.py CONSOLE ADAPTER PORT [PORT ...]
  python3 port_test.py /dev/cu.usbmodem101 /dev/cu.usbserial-XXXX 2 3 4 5
"""
import fcntl, os, re, select, struct, sys, termios, threading, time

IOSSIOSPEED = 0x80085402      # macOS: set a non-standard speed
MOVE_S = int(os.environ.get("MOVE_S", "20"))   # time to move the adapter, in seconds
LEVEL = 170                   # 10101010: the hardest pattern for the line
FRAME = b"\0\0" + bytes([LEVEL]) * 512   # break (read as a zero byte), start code, 512 slots


def say(text=""):
    print(time.strftime("%H:%M:%S ") + text if text else "", flush=True)


def open_port(dev, speed=None):
    fd = os.open(dev, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    a = termios.tcgetattr(fd)
    a[0] = a[1] = a[3] = 0
    a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL | (termios.CSTOPB if speed else 0)
    termios.tcsetattr(fd, termios.TCSANOW, a)
    if speed:
        fcntl.ioctl(fd, IOSSIOSPEED, struct.pack("L", speed))
    return fd


def read_for(fd, seconds):
    out, end = b"", time.time() + seconds
    while time.time() < end:
        if select.select([fd], [], [], 0.05)[0]:
            try:
                out += os.read(fd, 65536)
            except OSError:
                pass
    return out


def command(console, text, seconds):
    os.write(console, (text + "\r").encode())
    return read_for(console, seconds).decode(errors="replace")


def countdown(seconds, text):
    for left in range(seconds, 0, -5):
        say(f"   {text}: {left} s left")
        time.sleep(min(5, left))


def board_to_adapter(console, adapter, port):
    termios.tcflush(adapter, termios.TCIFLUSH)
    os.write(console, f"dmx {port} {LEVEL}\r".encode())
    raw = read_for(adapter, 3.2)
    reply = read_for(console, 0.3).decode(errors="replace")
    sent = re.search(r"sent (\d+) frames", reply)
    if not sent:
        say(f"   The board did not confirm sending: {reply.strip()[-80:]!r}")
        return False
    frames = len(raw) // len(FRAME)
    good = sum(raw[i * 514:(i + 1) * 514] == FRAME for i in range(frames))
    ok = good == int(sent.group(1)) and len(raw) == good * 514
    say(f"   Board sent {sent.group(1)} frames; adapter received {len(raw)} bytes, "
        f"{good} frames exactly right")
    return ok


def adapter_to_board(console, adapter, port):
    ok = True
    # value sent, and the share of time the line should be high (8N2: 11 bits per byte)
    for value, expect in ((0x00, 100 * 2 / 11), (0xFF, 100 * 10 / 11)):
        stop = threading.Event()

        def send():
            os.set_blocking(adapter, True)
            while not stop.is_set():
                os.write(adapter, bytes([value]) * 1024)
            os.set_blocking(adapter, False)

        t = threading.Thread(target=send)
        t.start()
        time.sleep(0.4)
        reply = command(console, f"rx {port}", 1.4)
        stop.set()
        t.join()
        time.sleep(0.3)
        m = re.search(r"(\d+) edges.*high ([\d.]+) %", reply)
        if not m:
            say(f"   No answer from the board: {reply.strip()[-80:]!r}")
            return False
        edges, high = int(m.group(1)), float(m.group(2))
        good = edges > 40000 and abs(high - expect) < 3
        ok &= good
        say(f"   Adapter sent 0x{value:02X}: port saw {edges} edges/s, high {high:.1f} % "
            f"(expected about {expect:.0f} %) {'ok' if good else 'WRONG'}")
    quiet = re.search(r"(\d+) edges", command(console, f"rx {port}", 1.4))
    if not quiet or int(quiet.group(1)) != 0:
        say("   The line is not quiet with the adapter silent: WRONG")
        ok = False
    return ok


def main():
    console, adapter = open_port(sys.argv[1]), open_port(sys.argv[2], 250000)
    ports = [int(p) for p in sys.argv[3:]]
    results = {}
    read_for(console, 0.3)
    if "VBUS" not in command(console, "status", 1.0):
        say("The board's console does not answer. Stopping.")
        return 1
    for i, port in enumerate(ports):
        say()
        say(f"=== PORT {port} ===  >>> MOVE THE ADAPTER TO PORT {port} NOW <<<")
        countdown(MOVE_S, f"connect the adapter to port {port}")
        if "on" not in command(console, f"port {port} on", 1.0):
            say("The board's console does not answer. Stopping.")
            return 1
        say(f"1. Port {port} sends DMX to the adapter")
        a = board_to_adapter(console, adapter, port)
        say(f"   Result: {'PASS' if a else 'FAIL'}")
        say("2. Waiting 5 s")
        time.sleep(5)
        say(f"3. The adapter sends to port {port}")
        b = adapter_to_board(console, adapter, port)
        say(f"   Result: {'PASS' if b else 'FAIL'}")
        command(console, f"port {port} off", 0.7)
        results[port] = (a, b)
        say(f"Port {port} done. Leave the adapter until the next line tells you to move it."
            if i + 1 < len(ports) else f"Port {port} done. That was the last port.")
    say()
    say("=== SUMMARY ===")
    for port, (a, b) in results.items():
        say(f"Port {port}: sending {'PASS' if a else 'FAIL'}, receiving {'PASS' if b else 'FAIL'}")
    return 0 if all(a and b for a, b in results.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
