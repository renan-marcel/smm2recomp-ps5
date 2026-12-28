"""ps5/windows/online.py against servers of our own on this PC: what is said, what is written on the console, and
that no token shows.  python -I tools/test_ps5_online.py"""
import contextlib
import importlib.util
import io
import json
import socket
import threading
from pathlib import Path

spec = importlib.util.spec_from_file_location("online", Path(__file__).resolve().parent.parent / "ps5" / "windows" / "online.py")
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)
mod.OPEN_FOR, mod.LOG_WAIT, mod.WAIT = 0.3, 0.05, 2

TOKEN = "tok3n-SECRETO_abcdefgh"
fails = 0


def check(c, what):
    global fails
    if not c:
        fails += 1
        print("FAIL", what)


def run(f, *a, **k):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        try:
            f(*a, **k)
        except mod.Bad as e:
            mod.say("error", str(e))
    check(TOKEN not in out.getvalue(), "a token was shown")
    return [(j["state"], j["text"]) for j in map(json.loads, out.getvalue().splitlines())]


def last(said, state, words, what):
    check(said and said[-1][0] == state and words in said[-1][1], f"{what}: {said}")


def serve(handler):
    s = socket.create_server(("127.0.0.1", 0))

    def loop():
        while True:
            c, _ = s.accept()
            threading.Thread(target=handler, args=(c,), daemon=True).start()
    threading.Thread(target=loop, daemon=True).start()
    return s.getsockname()[1]


mod.secrets.append(TOKEN)

# ---- the fields
ocw = {"service": "ocw", "domain": "", "token": f" {TOKEN} ", "ip": ""}
r = mod.checked(ocw)
check((r["domain"], r["token"]) == ("server.opencourse.world", TOKEN), "the default domain, the token trimmed")
for bad in ({"token": "curto"}, {"token": TOKEN[:-1] + "ã"}, {"domain": "https://x.org"}, {"domain": "a" * 30}, {"domain": "a\nb"},
            {"ip": "casa"}, {"ip": "10.0.0.5:0"}, {"ip": "10.0.0.5:99999"}, {"service": "outro"}):
    last(run(mod.checked, ocw | bad), "error", "", f"refused: {list(bad)}")
own = {"service": "server", "server": "http://192.168.1.20:8080/", "server_token": ""}
check(mod.checked(own)["server"] == "http://192.168.1.20:8080", "no slash at the end")
for bad in ("", "192.168.1.20", "https://x", "http://", "http://a:b", "http://a\nbackend=x", "http://eu:senha@a"):
    last(run(mod.checked, own | {"server": bad}), "error", "http://", f"refused: {bad!r}")
last(run(mod.checked, own | {"server_token": "a\nb=1"}), "error", "token", "a token with a line of its own")


# ---- OpenCourse World: a right token stays connected, a wrong one is closed, as theirs does
class Plain:  # (stands for TLS, which is Python's own)
    def wrap_socket(self, s, server_hostname):
        return s


def ocw_server(c):
    with c:
        head = c.recv(4096).decode("latin-1")
        if "NEX: " + TOKEN in head:
            c.sendall(b"HTTP/1.1 101 Switching Protocols\r\n\r\n")
            c.settimeout(5)
            with contextlib.suppress(OSError):
                c.recv(1)
        elif "NEX: " + "A" * 22 in head:
            c.sendall(b"HTTP/1.1 101 Switching Protocols\r\n\r\n")
        else:
            c.sendall(b"HTTP/1.1 404 Not Found\r\n\r\n")


port = serve(ocw_server)
good = {"service": "ocw", "domain": "ocw.test", "token": TOKEN, "ip": f"127.0.0.1:{port}"}
last(run(mod.test_ocw, good, Plain()), "ok", "Token aceito", "a right token")
last(run(mod.test_ocw, good | {"token": "A" * 22}, Plain()), "error", "recusou o token", "a wrong token")
last(run(mod.test_ocw, good | {"token": "B" * 22}, Plain()), "error", "não aceitou a conexão", "not the game's server")
last(run(mod.test_ocw, good), "error", "segura falhou", "not TLS at all")
with socket.create_server(("127.0.0.1", 0)) as s:
    closed = s.getsockname()[1]
last(run(mod.test_ocw, good | {"ip": f"127.0.0.1:{closed}"}), "error", "ocw.test", "nobody there")


# ---- the player's own server
def own_server(c):
    with c:
        head = c.recv(4096).decode("latin-1")
        code, body = ("200 OK", '{"id": 1}') if "Bearer " + TOKEN in head else ("401 No", "{}")
        if head.startswith("GET /site"):
            code, body = "200 OK", "<html>"
        c.sendall(f"HTTP/1.1 {code}\r\nContent-Length: {len(body)}\r\nConnection: close\r\n\r\n{body}".encode())


home = f"http://127.0.0.1:{serve(own_server)}"
last(run(mod.test_server, {"server": home, "server_token": TOKEN}), "ok", "Conta reconhecida", "own server")
last(run(mod.test_server, {"server": home, "server_token": "x"}), "error", "recusou o token", "own server, wrong token")
last(run(mod.test_server, {"server": home}), "error", "pede um token", "own server, no token")
last(run(mod.test_server, {"server": home + "/site", "server_token": TOKEN}), "error", "não parece", "some web page")


# ---- the console: an FTP server with the commands online.py uses
class Console:
    def __init__(self, files, growing=False, corrupt=False, stuck=None):
        self.files, self.growing, self.corrupt, self.stuck = dict(files), growing, corrupt, stuck
        self.port = serve(self.talk)

    def talk(self, c):
        lines, data, source = c.makefile("r", newline="\r\n"), None, None

        def answer(t):
            c.sendall((t + "\r\n").encode())
        answer("220 ok")
        for line in lines:
            cmd, _, arg = line.strip().partition(" ")
            if cmd in ("USER", "TYPE"):
                answer("230 ok" if cmd == "USER" else "200 ok")
            elif cmd == "CWD":
                answer("250 ok" if any(n.startswith(arg) for n in self.files) else "550 no")
            elif cmd in ("PASV", "EPSV"):
                data = socket.create_server(("127.0.0.1", 0))
                p = data.getsockname()[1]
                answer(f"227 (127,0,0,1,{p >> 8},{p & 255})" if cmd == "PASV" else f"229 (|||{p}|)")
            elif cmd in ("LIST", "RETR", "STOR"):
                if cmd == "RETR" and arg not in self.files:
                    answer("550 no")
                    continue
                answer("150 go")
                d, _ = data.accept()
                with d:
                    if cmd == "STOR":
                        got = b"".join(iter(lambda: d.recv(4096), b""))
                        self.files[arg] = got[:-1] if self.corrupt else got
                    elif cmd == "RETR":
                        d.sendall(self.files[arg])
                    else:
                        for n in self.files:
                            if n.startswith(mod.CONFIG):
                                d.sendall(f"-rw-rw-rw- 1 1 0 9 Dec 27 07:06 {n[len(mod.CONFIG):]}\r\n".encode())
                data.close()
                answer("226 done")
            elif cmd == "SIZE":
                if arg in self.files:
                    answer(f"213 {len(self.files[arg])}")
                    self.files[arg] += b"x" * self.growing
                else:
                    answer("550 no")
            elif cmd == "DELE":
                answer("250 ok" if self.files.pop(arg, None) is not None else "550 no")
            elif cmd == "RNFR":
                source = arg
                answer("350 ok" if arg in self.files else "550 no")
            elif cmd == "RNTO":
                if self.stuck and source.endswith(".novo") and self.stuck in source:
                    answer("550 no")
                else:
                    self.files[arg] = self.files.pop(source)
                    answer("250 ok")
            elif cmd == "QUIT":
                answer("221 bye")
                return
            else:
                answer("502 what")

    def config(self, name):
        return self.files.get(mod.CONFIG + name)


INI = b"lanky=1\nbackend=ours\n# backend=x\ncostumes=1\nonline_setup=later\nnome=a\xe7\xe3o\n"
BASE = {mod.CONFIG + "smm2mods.ini": INI, mod.LOG: b"log"}
to = {"service": "ocw", "domain": "ocw.test", "token": TOKEN, "ps5": "127.0.0.1"}

c = Console(BASE)
last(run(mod.send, to, c.port), "ok", "gravadas", "sent")
check(c.config("smm2mods.ini") == b"lanky=1\nbackend=ocw\n# backend=x\ncostumes=1\nonline_setup=ocw\nnome=a\xe7\xe3o\n", "only the online lines changed")
check(json.loads(c.config("ocw-config.json")) == {"domain": "ocw.test", "token": TOKEN}, "ocw-config.json")
check(c.config("smm2mods.ini" + mod.KEPT) == INI, "the settings before are kept")
last(run(mod.send, to | {"service": "nextendo"}, c.port), "warning", "entrar na conta", "a second time, another service")
check(b"backend=nextendo\n" in c.config("smm2mods.ini") and b"course_world=backend\n" in c.config("smm2mods.ini"), "nextendo's lines")
check(b"backend=ocw" in c.config("smm2mods.ini" + mod.KEPT), "the last settings are the ones kept")
last(run(mod.send, to | {"service": "server", "server": "http://10.0.0.2:80"}, c.port), "ok", "gravadas", "own server sent")
check(b"server=http://10.0.0.2:80\ntoken=\n" in c.config("smm2mods.ini"), "own server's lines, no other server's token left")
check(not any(n.endswith(".novo") for n in c.files), "nothing half done left")

for kind, words, made in (("running", "está aberto", {"growing": True}), ("cut short", "não chegou inteiro", {"corrupt": True}),
                          ("rename refused", "envio parou", {"stuck": "smm2mods"})):
    c = Console(BASE, **made)
    last(run(mod.send, to, c.port), "error", words, kind)
    check(c.config("smm2mods.ini") == INI, f"{kind}: the settings are as they were")
    check(not any(n.endswith(".novo") for n in c.files), f"{kind}: nothing left behind")
last(run(mod.send, to, Console({mod.LOG: b""}).port), "error", "Abra o jogo uma vez", "never opened")
last(run(mod.send, to, closed), "error", "FTP", "no console there")
for ip in ("", "casa", "8.8.8.8"):
    last(run(mod.send, to | {"ps5": ip}), "error", "", f"not a console: {ip!r}")

print("FAILED" if fails else "ok: online.py")
raise SystemExit(bool(fails))
