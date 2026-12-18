#!/usr/bin/env python3
"""RDM test of the product firmware, one port at a time, with simulated fixtures.

For each port: you move the USB RS485 adapter to it, then three simulated
fixtures (tools/rdm_fixture.py) answer on the adapter while the Node searches
the port, reads one fixture's information and sets its start address.

    python3 firmware/tools/rdm_port_test.py /dev/cu.usbmodem101 /dev/cu.usbserial-XXXX 2 3 4 5

The port's wait for answers is raised to 60 ms for the test (a USB adapter is
far slower than RDM allows) and set back to the standard afterwards. So this
tests the messages and the logic, not the timing.
"""
import os
import select
import subprocess
import sys
import termios
import time

MOVE_S = int(os.environ.get("MOVE_S", "20"))
FIXTURES = ["7FF0:0000F001", "7FF0:0000F002", "7FF0:0000F003"]


def say(text=""):
    print(f"{time.strftime('%H:%M:%S')} {text}" if text else "", flush=True)


class Console:
    def __init__(self, path):
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        a = termios.tcgetattr(self.fd)
        a[0] = a[1] = a[3] = 0
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        termios.tcsetattr(self.fd, termios.TCSANOW, a)

    def read(self, seconds, until=None):
        out, end = "", time.time() + seconds
        while time.time() < end and not (until and until in out):
            if select.select([self.fd], [], [], 0.05)[0]:
                try:
                    out += os.read(self.fd, 4096).decode(errors="replace")
                except OSError:
                    pass
        return out

    def command(self, text, seconds, until="\n> "):
        """Sends a command and returns its output, without the echo."""
        self.read(0.2)
        os.write(self.fd, (text + "\r").encode())
        out = self.read(seconds, until)
        return [l.strip() for l in out.splitlines()[1:] if l.strip() and l.strip() != ">"]


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    console, adapter = Console(sys.argv[1]), sys.argv[2]
    ports = [int(p) for p in sys.argv[3:]]
    fixture = os.path.join(os.path.dirname(os.path.abspath(__file__)), "rdm_fixture.py")
    results = {}
    for i, port in enumerate(ports):
        say()
        say(f"=== PORT {port} ===  >>> MOVE THE ADAPTER TO PORT {port} NOW <<<")
        for left in range(MOVE_S, 0, -5):
            say(f"   connect the adapter to port {port}: {left} s left")
            time.sleep(min(5, left))

        sim = subprocess.Popen([sys.executable, fixture, adapter, "3"],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(1.5)
        try:
            console.command(f"rdmwait {port} 60", 2)
            say(f"Searching port {port} for the three simulated fixtures (about 15 s)")
            found = console.command(f"rdm {port}", 40, "\n> ")
            for line in found:
                say("   " + line)
            search = any("3 found" in l and "complete" in l for l in found) and \
                all(any(u in l for l in found) for u in FIXTURES)

            address = 30 + port
            info = console.command(f"info {port} {FIXTURES[1]}", 3)
            say(f"   information from {FIXTURES[1]}: " + " ".join(info))
            setting = console.command(f"addr {port} {FIXTURES[1]} {address}", 3)
            say("   " + " ".join(setting))
            after = console.command(f"info {port} {FIXTURES[1]}", 3)
            say("   read back: " + " ".join(after))
            requests = any("Model 0001" in l for l in info) and \
                any(f"Start address set to {address}" in l for l in setting) and \
                any(f"start address {address}," in l for l in after)
        finally:
            console.command(f"rdmwait {port} 3", 2)
            sim.terminate()
            sim.wait()
        say(f"   Search: {'PASS' if search else 'FAIL'}.  Requests: {'PASS' if requests else 'FAIL'}")
        results[port] = (search, requests)
        say(f"Port {port} done. Leave the adapter until the next line tells you to move it."
            if i + 1 < len(ports) else f"Port {port} done. That was the last port.")
    say()
    say("=== SUMMARY ===")
    for port, (search, requests) in results.items():
        say(f"Port {port}: search {'PASS' if search else 'FAIL'}, requests {'PASS' if requests else 'FAIL'}")
    return 0 if all(a and b for a, b in results.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
