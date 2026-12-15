#!/usr/bin/env python3
"""Press a SwitchBot Bot over Bluetooth, from the command line or a tiny web page.

Runs on a Raspberry Pi that sits near the PC and is on Tailscale. The Bot is
stuck on the PC's power button, so a press turns the PC on (or off).

  switchbot_press.py scan            list nearby SwitchBot devices
  switchbot_press.py press           press the Bot once
  switchbot_press.py serve           web page + POST /press endpoint

Settings come from environment variables (see wol-pi.env.example):
  BOT_MAC        Bluetooth address of the Bot, e.g. AA:BB:CC:DD:EE:FF
  BIND_ADDR      address to listen on (default 127.0.0.1; use the Tailscale IP)
  PORT           port to listen on (default 8080)
  WEB_USER/WEB_PASSWORD  optional HTTP basic auth for the web page

The Bot must not have a password set in the SwitchBot app: password-protected
Bots need an encrypted command this script doesn't send.
"""
import asyncio
import base64
import hmac
import html
import os
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from bleak import BleakClient, BleakScanner

# SwitchBot Bot GATT command characteristic and the "press" command.
CMD_CHAR = "cba20002-224d-11e6-9fb8-0002a5d5c51b"
PRESS = bytes([0x57, 0x01, 0x00])
SWITCHBOT_COMPANY_ID = 0x0969  # Woan Technology
SWITCHBOT_SERVICE_DATA = "0000fd3d-0000-1000-8000-00805f9b34fb"

_press_lock = threading.Lock()
_last = {"time": None, "ok": None, "detail": "never pressed"}


async def scan(seconds: float = 10.0) -> None:
    found = await BleakScanner.discover(timeout=seconds, return_adv=True)
    hits = 0
    for dev, adv in found.values():
        if SWITCHBOT_COMPANY_ID in adv.manufacturer_data or SWITCHBOT_SERVICE_DATA in adv.service_data:
            hits += 1
            print(f"{dev.address}  rssi={adv.rssi}  name={dev.name or '-'}")
    if not hits:
        print("No SwitchBot devices found. Is the Bot nearby and awake?")


async def press(mac: str, attempts: int = 3) -> str:
    last_err = None
    for n in range(1, attempts + 1):
        try:
            async with BleakClient(mac, timeout=15.0) as client:
                await client.write_gatt_char(CMD_CHAR, PRESS, response=True)
            return f"pressed on attempt {n}"
        except Exception as e:  # Bluetooth is flaky; retry a couple of times
            last_err = e
            await asyncio.sleep(2)
    raise RuntimeError(f"press failed after {attempts} attempts: {last_err}")


def do_press() -> tuple[bool, str]:
    mac = os.environ.get("BOT_MAC", "").strip()
    if not mac:
        return False, "BOT_MAC is not set"
    if not _press_lock.acquire(blocking=False):
        return False, "a press is already in progress"
    try:
        detail = asyncio.run(press(mac))
        ok = True
    except Exception as e:
        ok, detail = False, str(e)
    finally:
        _press_lock.release()
    _last.update(time=time.strftime("%Y-%m-%d %H:%M:%S"), ok=ok, detail=detail)
    return ok, detail


PAGE = """<!doctype html><meta name=viewport content="width=device-width">
<title>wol-pi</title><style>body{{font-family:sans-serif;max-width:28em;margin:2em auto;padding:0 1em}}
button{{font-size:1.4em;padding:.6em 1.2em}}</style>
<h1>PC power button</h1>
<form method=post action=/press><button>Press</button></form>
<p>{msg}</p><p><small>Last press: {last}</small></p>"""


class Handler(BaseHTTPRequestHandler):
    def _authorised(self) -> bool:
        user, pw = os.environ.get("WEB_USER", ""), os.environ.get("WEB_PASSWORD", "")
        if not pw:
            return True
        want = "Basic " + base64.b64encode(f"{user}:{pw}".encode()).decode()
        if hmac.compare_digest(self.headers.get("Authorization", ""), want):
            return True
        self.send_response(401)
        self.send_header("WWW-Authenticate", 'Basic realm="wol-pi"')
        self.end_headers()
        return False

    def _page(self, msg: str = "", code: int = 200) -> None:
        last = html.escape(f"{_last['time'] or '-'}: {_last['detail']}")
        body = PAGE.format(msg=html.escape(msg), last=last).encode()
        self.send_response(code)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self._authorised():
            self._page()

    def do_POST(self):
        if not self._authorised():
            return
        if self.path != "/press":
            return self._page("Not found", 404)
        ok, detail = do_press()
        self._page(("Pressed: " if ok else "Failed: ") + detail, 200 if ok else 502)

    def log_message(self, fmt, *args):
        sys.stderr.write("%s %s\n" % (self.address_string(), fmt % args))


def main() -> None:
    cmd = sys.argv[1] if len(sys.argv) > 1 else "serve"
    if cmd == "scan":
        asyncio.run(scan())
    elif cmd == "press":
        ok, detail = do_press()
        print(detail)
        sys.exit(0 if ok else 1)
    elif cmd == "serve":
        addr = os.environ.get("BIND_ADDR", "127.0.0.1")
        port = int(os.environ.get("PORT", "8080"))
        print(f"listening on http://{addr}:{port}", flush=True)
        ThreadingHTTPServer((addr, port), Handler).serve_forever()
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
