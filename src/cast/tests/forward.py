#!/usr/bin/env python3
"""Tests only: lets a TV on the home network fetch from zirah-cast running in
a build VM behind NAT. Listens on this Mac's LAN address and passes each
connection to the VM's port (Lima forwards it to 127.0.0.1 here).

    forward.py LISTEN_PORT TARGET_PORT [--only TV_IP]
"""
import socket, sys, threading

def pipe(a, b):
    try:
        while True:
            d = a.recv(65536)
            if not d:
                break
            b.sendall(d)
    except OSError:
        pass
    finally:
        for s in (a, b):
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

def main():
    listen, target = int(sys.argv[1]), int(sys.argv[2])
    only = sys.argv[4] if len(sys.argv) > 4 and sys.argv[3] == '--only' else None
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(('0.0.0.0', listen))
    srv.listen(16)
    print('forwarding :%d -> 127.0.0.1:%d%s' % (listen, target, ' for ' + only if only else ''), flush=True)
    while True:
        c, addr = srv.accept()
        if only and addr[0] != only:
            print('refused', addr[0], flush=True)
            c.close()
            continue
        print('from', addr[0], flush=True)
        try:
            t = socket.create_connection(('127.0.0.1', target))
        except OSError as e:
            print('target down:', e, flush=True)
            c.close()
            continue
        threading.Thread(target=pipe, args=(c, t), daemon=True).start()
        threading.Thread(target=pipe, args=(t, c), daemon=True).start()

if __name__ == '__main__':
    main()
