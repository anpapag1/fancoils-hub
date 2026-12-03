"""Send a Python script to Fusion through the Fusion MCP server and print the result.

Usage: python cad/fusion_mcp.py SCRIPT.py [--readonly] [--shot DIR NAME [DIRECTION]]
The shared prelude (cad/case/prelude.py) is prepended to the script.
Exit code 1 on a tool error or when any output line starts with FAIL.
"""
import base64
import json
import os
import sys
import urllib.request

URL = "http://127.0.0.1:27182/mcp"
HERE = os.path.dirname(os.path.abspath(__file__))
PRELUDES = [os.path.join(HERE, "case", n) for n in ("prelude.py", "geom.py")]


def _post(payload, session=None):
    headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream"}
    if session:
        headers["MCP-Session-Id"] = session
    req = urllib.request.Request(URL, data=json.dumps(payload).encode(), headers=headers, method="POST")
    with urllib.request.urlopen(req, timeout=600) as r:
        body = r.read().decode("utf-8", "replace")
        return r.headers.get("MCP-Session-Id"), (json.loads(body) if body.strip() else None)


def open_session():
    sid, _ = _post({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {
        "protocolVersion": "2025-03-26", "capabilities": {}, "clientInfo": {"name": "cad-runner", "version": "1"}}})
    _post({"jsonrpc": "2.0", "method": "notifications/initialized"}, sid)
    return sid


def call(sid, name, arguments):
    _, resp = _post({"jsonrpc": "2.0", "id": 2, "method": "tools/call",
                     "params": {"name": name, "arguments": arguments}}, sid)
    if "error" in resp:
        raise RuntimeError(json.dumps(resp["error"]))
    return resp["result"]


def run_script(sid, path, readonly):
    src = ""
    for p in PRELUDES:
        with open(p, encoding="utf-8") as f:
            src += f.read() + "\n\n"
    with open(path, encoding="utf-8") as f:
        src += "\n\n" + f.read()
    res = call(sid, "fusion_mcp_execute", {"featureType": "script", "object": {"script": src, "readOnly": readonly}})
    failed = bool(res.get("isError"))
    for c in res.get("content", []):
        text = c.get("text", "")
        try:
            j = json.loads(text)
            msg = j.get("message") or j.get("error") or text
            if j.get("success") is False:
                failed = True
        except ValueError:
            msg = text
        print(msg)
        if any(line.startswith("FAIL") for line in str(msg).splitlines()):
            failed = True
    return failed


def screenshot(sid, out_dir, name, direction="iso-top-right"):
    res = call(sid, "fusion_mcp_read", {"queryType": "screenshot", "width": 1400, "height": 900,
                                        "direction": direction, "transparentBackground": False})
    os.makedirs(out_dir, exist_ok=True)
    for c in res.get("content", []):
        if c.get("type") == "image":
            p = os.path.join(out_dir, name + ".png")
            with open(p, "wb") as f:
                f.write(base64.b64decode(c["data"]))
            print("screenshot:", p)


def main(argv):
    args = list(argv)
    readonly = "--readonly" in args
    if readonly:
        args.remove("--readonly")
    shot = None
    if "--shot" in args:
        i = args.index("--shot")
        shot = args[i + 1:]
        args = args[:i]
    sid = open_session()
    failed = False
    if args:
        failed = run_script(sid, args[0], readonly)
    if shot:
        screenshot(sid, *shot)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
