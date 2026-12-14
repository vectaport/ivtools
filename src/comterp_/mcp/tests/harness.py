"""Shared harness for the comterp_mcp test modules.

Each module is handed a Checker and either a Server (an MCP session over the
stdio transport, which is how a client drives comterp_mcp) or nothing at all,
for the modules that talk to a command socket directly.

Backends, and why there are two: comterp is the interpreter alone, comdraw is
the same interpreter with a drawing editor around it, and the command socket
behaves differently enough in the second -- a graphical backend runs an event
loop that yields to the reactor -- that both are worth driving.
"""

import json
import os
import shlex
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
SERVER = os.path.join(HERE, os.pardir, "comterp_mcp.py")

BACKENDS = {
    "comterp": ["listen", "{port}"],
    "comdraw": ["-stdin_off", "-comdraw", "{port}"],
}


def interpreter(backend):
    """The binary to drive, honouring an override for a tree-local build.

    IVTOOLS_COMTERP first, then the binary COMTERP_MCP_CMD names, then the
    backend's own name on PATH. Reading the second keeps one override pointing
    both the MCP server and the sockets these modules open at the same build.
    """
    override = os.environ.get("IVTOOLS_COMTERP")
    if override:
        return override
    words = shlex.split(os.environ.get("COMTERP_MCP_CMD", ""))
    return words[0] if words else backend


def child_env(backend):
    env = dict(os.environ)
    # macOS strips DYLD_* across an exec of a SIP-protected python3, so a
    # tree-local build cannot inherit it. Restoring it here reaches the
    # interpreters this suite execs itself; the one behind the MCP server is
    # reached by IVTOOLS_DYLD, which comterp_mcp.py restores at its own
    # launch. TESTING.md has the recipe.
    if os.environ.get("IVTOOLS_DYLD"):
        env["DYLD_LIBRARY_PATH"] = os.environ["IVTOOLS_DYLD"]
    env.setdefault("COMTERP_MCP_CMD", shlex.join(backend_argv(backend)))
    return env


def backend_argv(backend, port="{port}"):
    """The interpreter and its arguments, the binary its own item.

    A path with a space in it is one word only while it stays one item, so the
    command is built as a list here and quoted on the way into
    COMTERP_MCP_CMD, which the server shlex.splits back.
    """
    return ([interpreter(backend)]
            + [arg.format(port=port) for arg in BACKENDS[backend]])


class Checker:
    """Accumulates results the way a .comt script accumulates ok."""

    def __init__(self, name):
        self.name = name
        self.failures = []

    def check(self, label, got, want, exact=True):
        good = (got == want) if exact else (want in got)
        if not good:
            self.failures.append("%s\n     got  %r\n     want %r"
                                 % (label, got, want))
        print("  %-4s %s -> %r" % ("ok" if good else "FAIL", label, got))
        return good

    def report(self):
        if self.failures:
            print("%s: FAIL (%d of them)" % (self.name, len(self.failures)))
            for f in self.failures:
                print("   - " + f)
        else:
            print("%s: OK" % self.name)
        return not self.failures


class Server:
    """One comterp_mcp process, spoken to as an MCP client would."""

    def __init__(self, backend="comterp"):
        self.proc = subprocess.Popen(
            [sys.executable, SERVER],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            env=child_env(backend), text=True, bufsize=1,
        )
        self.id = 0
        self.rpc("initialize", {"protocolVersion": "2025-06-18",
                                "capabilities": {},
                                "clientInfo": {"name": "tests",
                                               "version": "0"}})

    def rpc(self, method, params=None, raw=None):
        if raw is not None:
            self.proc.stdin.write(raw + "\n")
        else:
            self.id += 1
            self.proc.stdin.write(json.dumps(
                {"jsonrpc": "2.0", "id": self.id, "method": method,
                 "params": params or {}}) + "\n")
        self.proc.stdin.flush()
        line = self.proc.stdout.readline()
        if not line:
            raise RuntimeError("the MCP server closed its stdout")
        return json.loads(line)

    def call(self, tool, **args):
        """Call a tool; return (text, isError)."""
        r = self.rpc("tools/call", {"name": tool, "arguments": args})
        res = r.get("result", r)
        text = "".join(c.get("text", "") for c in res.get("content", []))
        return text, res.get("isError", False)

    def ev(self, expression, **kw):
        return self.call("comterp_eval", expression=expression, **kw)

    def close(self):
        try:
            self.proc.stdin.close()
            self.proc.wait(timeout=10)
        except Exception:
            self.proc.kill()


def usable(backend):
    """Why this suite cannot run, or None.

    An interpreter without prompt() cannot frame a reply, and the server says
    so rather than hanging. Reported apart from a test failure: it means the
    binary on PATH predates the command, which on a dev box usually means an
    installed copy older than the tree.
    """
    srv = Server(backend)
    try:
        text, _ = srv.ev("1+1")
    finally:
        srv.close()
    if "does not prompt on its command socket" in text:
        return ("the %r on PATH has no prompt(): %s"
                % (interpreter(backend), text.strip().splitlines()[0]))
    if text.strip() != "2":
        return "the %r on PATH answered 1+1 with %r" % (interpreter(backend),
                                                        text)
    return None


def raw_session(backend, port):
    """Spawn an interpreter listening on port; return (proc, connect)."""
    argv = backend_argv(backend, port)
    proc = subprocess.Popen(
        argv, stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL, env=child_env(backend))
    deadline = time.time() + 15
    while True:
        try:
            socket.create_connection(("127.0.0.1", port), 1).close()
            return proc
        except (socket.error, OSError):
            if proc.poll() is not None or time.time() > deadline:
                proc.kill()
                raise RuntimeError("%r never listened on port %d"
                                   % (shlex.join(argv), port))
            time.sleep(0.1)


def exchange(sock, line, wait=0.8):
    """Send one line; return every byte that arrives within wait.

    Deliberately not framed on anything: these modules are checking what the
    interpreter writes, so they read raw bytes for a fixed interval rather
    than reading up to a boundary they are meant to be testing.
    """
    sock.sendall((line + "\n").encode("utf-8"))
    deadline = time.time() + wait
    out = b""
    while time.time() < deadline:
        sock.settimeout(0.1)
        try:
            out += sock.recv(65536)
        except socket.timeout:
            pass
    return out
