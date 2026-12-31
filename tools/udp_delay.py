"""Stands between Azahars and their room server and makes the way longer.

A console's frame to another passes here twice, to the room and then on, so
each pass holds a datagram for a quarter of --ping, the time there and back
between two consoles, plus or minus up to --jitter, and drops --loss percent.

    python tools/udp_delay.py --listen 24874 --to 24873 --ping 80

Loopback only. It ends when its process is stopped.
"""
import argparse
import heapq
import random
import selectors
import socket
import time

LOCAL = "127.0.0.1"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--listen", type=int, required=True)
    ap.add_argument("--to", type=int, required=True)
    ap.add_argument("--ping", type=float, default=80.0, help="ms between two consoles, there and back")
    ap.add_argument("--jitter", type=float, default=0.0, help="ms either way on each pass")
    ap.add_argument("--loss", type=float, default=0.0, help="percent of datagrams dropped on each pass")
    a = ap.parse_args()

    sel = selectors.DefaultSelector()
    front = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    front.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
    front.bind((LOCAL, a.listen))
    front.setblocking(False)
    sel.register(front, selectors.EVENT_READ, None)
    backs = {}          # a console's address -> its own socket to the room
    held = []           # (due, order, socket, address, data)
    order = 0
    rng = random.Random(1)

    def hold(sock, addr, data):
        nonlocal order
        if rng.random() * 100.0 < a.loss:
            return
        ms = a.ping / 4.0 + rng.uniform(-a.jitter, a.jitter)
        order += 1
        heapq.heappush(held, (time.perf_counter() + max(ms, 0.0) / 1000.0, order, sock, addr, data))

    print(f"udp_delay: {a.listen} to {a.to}, ping {a.ping:g} ms, jitter {a.jitter:g}, loss {a.loss:g}%",
          flush=True)
    while True:
        # select waits in steps of 15 ms on Windows; sleep keeps to one.
        if held:
            wait = 0.0
            time.sleep(min(max(held[0][0] - time.perf_counter(), 0.0), 0.001))
        else:
            wait = 0.5
        for key, _ in sel.select(wait):
            while True:
                try:
                    data, addr = key.fileobj.recvfrom(65536)
                except (BlockingIOError, ConnectionResetError):
                    break
                if key.data is None:
                    back = backs.get(addr)
                    if back is None:
                        back = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                        back.bind((LOCAL, 0))
                        back.setblocking(False)
                        backs[addr] = back
                        sel.register(back, selectors.EVENT_READ, addr)
                    hold(back, (LOCAL, a.to), data)
                else:
                    hold(front, key.data, data)
        now = time.perf_counter()
        while held and held[0][0] <= now:
            _, _, sock, addr, data = heapq.heappop(held)
            try:
                sock.sendto(data, addr)
            except OSError:
                pass


if __name__ == "__main__":
    main()
