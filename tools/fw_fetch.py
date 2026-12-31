#!/usr/bin/env python3
"""List and download 8BitDo firmware images. Talks only to the public
download server; never to a controller.

  fw_fetch.py scan [--first 1] [--last 200]    refresh build/firmware/index.json
  fw_fetch.py list [TEXT]                      search the saved index
  fw_fetch.py get TYPE VERSION                 e.g. get 97 1.04
"""
import argparse, hashlib, http.client, json, os, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from urllib.parse import quote, urlsplit

HOST, PORT = "dl.8bitdo.com", 8080
OUT = Path(__file__).resolve().parent.parent / "build" / "firmware"   # git-ignored
INDEX = OUT / "index.json"


def request(method, path, headers=None):
    """Plain HTTP, tunnelled with CONNECT if HTTPS_PROXY is set."""
    proxy = os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy")
    if proxy:
        u = urlsplit(proxy)
        c = http.client.HTTPConnection(u.hostname, u.port, timeout=30)
        c.set_tunnel(HOST, PORT)
    else:
        c = http.client.HTTPConnection(HOST, PORT, timeout=30)
    try:
        c.request(method, path, headers=headers or {})
        r = c.getresponse()
        body = r.read()
        if r.status != 200:
            raise OSError(f"HTTP {r.status}")
        return body
    finally:
        c.close()


def query(num):
    try:
        body = request("POST", "/firmware/select",
                       {"Type": str(num), "Beta": "1", "Content-Length": "0"})
        return num, json.loads(body).get("list") or [], None
    except (OSError, ValueError, http.client.HTTPException) as e:
        return num, [], str(e)
    finally:
        time.sleep(0.3)


def scan(a):
    # IDs have gaps, so cover the whole range rather than stop at misses.
    index = json.loads(INDEX.read_text()) if INDEX.exists() else {}
    if query(a.first)[2]:
        raise SystemExit(f"server unreachable: {query(a.first)[2]}")
    failed = []
    with ThreadPoolExecutor(3) as ex:
        for n, found, err in ex.map(query, range(a.first, a.last + 1)):
            if err:
                failed.append((n, err))
            elif found:
                index[str(n)] = found
    OUT.mkdir(parents=True, exist_ok=True)
    index = dict(sorted(index.items(), key=lambda kv: int(kv[0])))
    INDEX.write_text(json.dumps(index, indent=1, ensure_ascii=False))
    print(f"{len(index)} types in index; {len(failed)} failed: {failed}")


def ver(f):
    """The server sends float32 text, e.g. 1.0399999 for v1.04."""
    return f"{float(f['version']):.2f}"


def show(a):
    for n, fws in json.loads(INDEX.read_text()).items():
        for f in fws:
            line = f"{n:>4} {f['date']} {ver(f):<9} {f['fileName']}" + \
                (" (beta)" if f.get("beta") else "")
            if a.text.lower() in line.lower():
                print(line)


def get(a):
    for f in json.loads(INDEX.read_text())[str(a.type)]:
        if ver(f).startswith(a.version):
            data = request("GET", quote(f["filePathName"]))
            p = OUT / f"type{a.type}_v{a.version}{'_beta' if f.get('beta') else ''}.dat"
            p.write_bytes(data)
            print(p, len(data), hashlib.sha256(data).hexdigest())
            return
    raise SystemExit("version not found")


ap = argparse.ArgumentParser(description=__doc__,
                             formatter_class=argparse.RawDescriptionHelpFormatter)
sub = ap.add_subparsers(required=True)
p = sub.add_parser("scan"); p.set_defaults(fn=scan)
p.add_argument("--first", type=int, default=1); p.add_argument("--last", type=int, default=200)
p = sub.add_parser("list"); p.set_defaults(fn=show); p.add_argument("text", nargs="?", default="")
p = sub.add_parser("get"); p.set_defaults(fn=get)
p.add_argument("type", type=int); p.add_argument("version")
a = ap.parse_args(); a.fn(a)
