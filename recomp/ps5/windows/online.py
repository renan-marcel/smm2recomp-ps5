#!/usr/bin/env python3
"""The builder window's Online tab: try an online service from this PC, and put its settings on the PS5 over FTP.

One request, a JSON object on standard input (a token never goes on a command line):

  {"action": "test" | "send", "service": "ocw" | "nextendo" | "server",
   "domain", "token", "ip": ocw's;  "server", "server_token": the player's own;  "ps5": the console's address}

Each step is one JSON line on standard output, {"state": "ok" | "warning" | "error", "text": ...}; exit code 0 when
none is an error. No text carries a token, whatever a server says (say).

What is written is what the game's own Online page writes (games/smm2/mods/online_rules.c os_choice_writes, ocw.c
config_save), in /data/smm2/config: only those lines of smm2mods.ini change.
"""
import ftplib
import hashlib
import http.client
import io
import ipaddress
import json
import re
import socket
import ssl
import sys
import time
from urllib.parse import urlsplit

CONFIG = "/data/smm2/config/"
LOG = "/data/homebrew/SMMP20001/smm2-runtime.log"
KEPT = ".antes-do-builder"
FTP_PORT = 2121
WAIT = 8           # seconds for one answer
OPEN_FOR = 3       # an OCW connection still open after this long: the token was taken (a wrong one is closed at once)
LOG_WAIT = 6       # the running game writes to its log about every 2 s
DOMAIN_MAX, TOKEN_LEN = 29, 22  # (ocw.c OCW_DOMAIN_MAX, OCW_TOKEN_LEN)
# (runtime/net/netcfg.c NEXTENDO_SERVER; nextendo.c DEFAULT_BASE)
NEXTENDO_GAME, NEXTENDO_SITE = ("51.178.29.194", 443), "nextendo.network"
WRITES = {
    "nextendo": {"backend": "nextendo", "course_world": "backend", "online_setup": "nextendo"},
    "ocw": {"backend": "ocw", "online_setup": "ocw"},
    "server": {"backend": "ours", "hundred": "1", "courses": "server", "online_setup": "server"},
}


class Bad(Exception):
    """Something the player can put right; its text is for them."""


secrets = []


def say(state, text):
    for s in secrets:
        text = text.replace(s, "•••")
    print(json.dumps({"state": state, "text": text}, ensure_ascii=False), flush=True)


def why(e):
    """A connection's failure, in the player's words."""
    if isinstance(e, ssl.SSLCertVerificationError):
        return "o certificado do servidor não é válido para este endereço"
    if isinstance(e, ssl.SSLError):
        return "a conexão segura falhou"
    if isinstance(e, socket.gaierror):
        return "este nome não existe, ou o PC está sem internet"
    if isinstance(e, TimeoutError):
        return "não respondeu a tempo"
    if isinstance(e, ConnectionRefusedError):
        return "recusou a conexão"
    return "a conexão caiu"


def checked(r):
    """The request with its fields trimmed and checked."""
    r = {k: v.strip() if isinstance(v, str) else v for k, v in r.items()}
    service = r.get("service")
    if service not in WRITES:
        raise Bad("Escolha um serviço.")
    if service == "ocw":
        r["domain"] = r.get("domain") or "server.opencourse.world"
        if len(r["domain"]) > DOMAIN_MAX or not re.fullmatch(r"[A-Za-z0-9]([A-Za-z0-9.-]*[A-Za-z0-9])?", r["domain"]):
            raise Bad(f"O domínio deve ter até {DOMAIN_MAX} caracteres, sem https:// e sem barras.")
        if not re.fullmatch(r"[\x21-\x7e]{%d}" % TOKEN_LEN, r.get("token", "")):
            raise Bad(f"O token do OpenCourse World tem {TOKEN_LEN} caracteres. Copie de novo em opencourse.world.")
        if r.get("ip"):
            address(r["ip"])
    if service == "server":
        u = urlsplit(r.get("server", ""))
        try:
            port = u.port
        except ValueError:
            port = -1
        if u.scheme != "http" or not u.hostname or port == -1 or u.username or u.query or u.fragment or re.search(r"[^\x21-\x7e]", r["server"]) or len(r["server"]) > 120:
            raise Bad("O endereço do servidor é assim: http://192.168.1.20:8080")
        r["server"] = r["server"].rstrip("/")
        if not re.fullmatch(r"[\x21-\x7e]{0,120}", r.get("server_token", "")):
            raise Bad("O token do servidor tem espaços ou caracteres que não são aceitos.")
    return r


def address(text):
    """"10.0.0.5" or "10.0.0.5:6000" -> (host, port)."""
    host, _, port = text.partition(":")
    try:
        ipaddress.IPv4Address(host)
        port = int(port) if ":" in text else 443
        if not 0 < port < 65536:
            raise ValueError
    except ValueError:
        raise Bad("O IP opcional é assim: 10.0.0.5 ou 10.0.0.5:6000") from None
    return host, port


# ---------------------------------------------------------------- the test
def test_ocw(r, context=None):
    where = address(r["ip"]) if r.get("ip") else (r["domain"], 443)
    try:
        raw = socket.create_connection(where, WAIT)
    except OSError as e:
        raise Bad(f"{r['domain']}: {why(e)}.") from None
    with raw:
        say("ok", f"{r['domain']} respondeu.")
        try:
            s = (context or ssl.create_default_context()).wrap_socket(raw, server_hostname=r["domain"])
        except OSError as e:
            raise Bad(f"{r['domain']}: {why(e)}.") from None
        with s:
            say("ok", "Conexão segura, com certificado válido.")
            # (the game's own handshake: ocw.c smm2_ocw_header)
            try:
                s.sendall((f"GET / HTTP/1.1\r\nHost: {r['domain']}\r\nUpgrade: websocket\r\nConnection: upgrade\r\n"
                           f"Sec-WebSocket-Key: NEX\r\nSec-WebSocket-Version: 13\r\nNEX: {r['token']}\r\n"
                           "Mod-Version: 0.2\r\nGame-Version: 3.0.3\r\n\r\n").encode())
                got = b""
                while b"\r\n\r\n" not in got and len(got) < 16384:
                    part = s.recv(4096)
                    if not part:
                        break
                    got += part
            except OSError as e:
                raise Bad(f"{r['domain']}: {why(e)}.") from None
            if not re.match(rb"HTTP/1\.1 101 ", got):
                raise Bad("O servidor respondeu, mas não aceitou a conexão do jogo. Confira o domínio e o token.")
            taken = True
            s.settimeout(OPEN_FOR)
            try:
                taken = bool(s.recv(1))
            except TimeoutError:
                pass
            except OSError:
                taken = False
            if not taken:
                raise Bad("O servidor recusou o token. Copie de novo em opencourse.world.")
            say("ok", "Token aceito pelo servidor.")


def test_nextendo(_):
    good = True
    try:
        c = http.client.HTTPSConnection(NEXTENDO_SITE, timeout=WAIT)
        c.request("GET", "/", headers={"User-Agent": "smm2-ps5-builder"})
        status = c.getresponse().status
        c.close()
        good = status < 500
        say("ok" if good else "error", f"Site de login ({NEXTENDO_SITE}): " + ("respondeu." if good else f"fora do ar (erro {status})."))
    except OSError as e:
        good = False
        say("error", f"Site de login ({NEXTENDO_SITE}): {why(e)}.")
    try:
        socket.create_connection(NEXTENDO_GAME, WAIT).close()
        say("ok", "Servidor do jogo: respondeu.")
    except OSError as e:
        good = False
        say("error", f"Servidor do jogo: {why(e)}.")
    if not good:
        raise Bad("A Nextendo parece fora do ar agora. Tente mais tarde.")
    say("warning", "A conta só pode ser testada no PS5: entre nela pelo menu do jogo, na aba Online.")


def test_server(r):
    u = urlsplit(r["server"])
    try:
        c = http.client.HTTPConnection(u.hostname, u.port or 80, timeout=WAIT)
        c.request("GET", u.path + "/api/me", headers={"Authorization": "Bearer " + r["server_token"]} if r.get("server_token") else {})
        a = c.getresponse()
        status, body = a.status, a.read(65536)
        c.close()
    except (OSError, http.client.HTTPException) as e:
        raise Bad(f"{u.netloc}: {why(e)}.") from None
    say("ok", f"{u.netloc} respondeu.")
    if status in (401, 403):
        raise Bad("O servidor recusou o token." if r.get("server_token") else "O servidor pede um token.")
    try:
        known = status == 200 and isinstance(json.loads(body), dict)
    except ValueError:
        known = False
    if not known:
        raise Bad(f"O endereço respondeu, mas não parece um servidor de fases do jogo (resposta {status}).")
    say("ok", "Conta reconhecida pelo servidor.")


# ---------------------------------------------------------------- to the console
def changed_ini(old, writes):
    """smm2mods.ini with those keys replaced or added, every other line as it was."""
    lines, left = [], dict(writes)
    for line in old.decode("utf-8", "surrogateescape").splitlines():
        key = line.partition("=")[0]
        if "=" in line and key in writes:
            if key in left:
                lines.append(f"{key}={left.pop(key)}")
        else:
            lines.append(line)
    lines += [f"{k}={v}" for k, v in left.items()]
    return ("\n".join(lines) + "\n").encode("utf-8", "surrogateescape")


def files(r, ini):
    """(name, content) to write: the settings last, since they are what turns the service on."""
    writes = dict(WRITES[r["service"]])
    if r["service"] == "server":
        writes |= {"server": r["server"], "token": r.get("server_token", "")}
    out = []
    if r["service"] == "ocw":
        config = {"domain": r["domain"], "token": r["token"]} | ({"ip": r["ip"]} if r.get("ip") else {})
        out.append(("ocw-config.json", (json.dumps(config, indent=2) + "\n").encode()))
    return out + [("smm2mods.ini", changed_ini(ini, writes))]


def get(f, path):
    b = io.BytesIO()
    f.retrbinary("RETR " + path, b.write)
    return b.getvalue()


def names(f):
    """What is in the settings' folder; None: there is no such folder."""
    try:
        f.cwd(CONFIG)
        found = []
        f.retrlines("LIST", lambda line: found.append(line.split(None, 8)[-1]))
        return set(found)
    except ftplib.error_perm:
        return None


def replace(f, name, data, there):
    """The new file, read back before it takes the old one's place; the old one is kept beside it."""
    new, kept = f"{CONFIG}{name}.novo", CONFIG + name + KEPT
    try:
        f.storbinary("STOR " + new, io.BytesIO(data))
        if hashlib.sha256(get(f, new)).digest() != hashlib.sha256(data).digest():
            raise Bad(f"{name} não chegou inteiro ao PS5. Nada foi trocado; tente de novo.")
        if name in there:
            if name + KEPT in there:
                f.delete(kept)
            f.rename(CONFIG + name, kept)
        try:
            f.rename(new, CONFIG + name)
        except ftplib.all_errors:
            if name in there:
                f.rename(kept, CONFIG + name)
            raise
    except (Bad, *ftplib.all_errors):
        try:
            f.delete(new)  # (a token may be in it)
        except ftplib.all_errors:
            pass
        raise


def send(r, port=FTP_PORT):
    try:
        ps5 = ipaddress.IPv4Address(r.get("ps5", ""))
    except ValueError:
        raise Bad("O endereço do PS5 é assim: 192.168.1.50") from None
    if not ps5.is_private:
        raise Bad("Este não é um endereço da rede de casa. O envio só funciona na rede local.")
    f = ftplib.FTP(timeout=WAIT)
    try:
        f.connect(str(ps5), port)
        f.login()
        f.voidcmd("TYPE I")
    except ftplib.all_errors as e:
        f.close()
        raise Bad(f"PS5 em {ps5}: {why(e)}. Confira o endereço e se o servidor FTP do console está ligado (porta {port}).") from None
    try:
        with f:
            say("ok", f"PS5 encontrado em {ps5}.")
            there = names(f)
            if there is None or "smm2mods.ini" not in there:
                raise Bad("O jogo ainda não tem configurações neste PS5. Abra o jogo uma vez, feche e envie de novo.")
            # (the game would not see the change, and may write its own over it)
            try:
                size = f.size(LOG)
                time.sleep(LOG_WAIT)
                running = f.size(LOG) != size
            except ftplib.error_perm:
                running = None
            if running:
                raise Bad("O jogo está aberto no PS5. Feche o jogo e envie de novo.")
            if running is None:
                say("warning", "Não deu para saber se o jogo está aberto. Se estiver, feche e envie de novo.")
            else:
                say("ok", "O jogo está fechado.")
            for name, data in files(r, get(f, CONFIG + "smm2mods.ini")):
                replace(f, name, data, there)
            say("ok", f"Configurações gravadas. As anteriores ficaram ao lado, com o final {KEPT}.")
    except ftplib.all_errors as e:
        raise Bad(f"O envio parou: {why(e)}. As configurações podem não ter mudado; tente de novo.") from None
    if r["service"] == "nextendo":
        say("warning", "Falta entrar na conta: no jogo, abra o menu (touchpad + Options), aba Online.")


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    try:
        r = json.loads(sys.stdin.buffer.read())
        secrets.extend(t for t in {r.get("token", "").strip(), r.get("server_token", "").strip()} if t)
        action = r.get("action")
        r = checked(r)
        if action == "send":
            send(r)
        else:
            {"ocw": test_ocw, "nextendo": test_nextendo, "server": test_server}[r["service"]](r)
    except Bad as e:
        say("error", str(e))
        return 1
    except Exception as e:  # (its text may hold anything)
        say("error", f"Algo inesperado aconteceu ({type(e).__name__}).")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
