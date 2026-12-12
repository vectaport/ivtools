"""prompt() itself, read off a command socket with no MCP in the way.

These are properties of the interpreter, not of the server, and none of them
can be reached from a .comt script: what a socket client sees, whose prompt is
whose, and what survives a nested evaluation. src/comterp_/tests/prompt.comt
covers the part a script can see -- what each call sets and reports -- and its
missing: header points here for the rest.

The default is off, which is what drawmo and DrawServ depend on: a client that
never sends a partial expression wants its replies clean.
"""

import os
import pty
import select
import socket
import time

from harness import Checker, exchange, raw_session


def drain(sock, secs, until=None):
    """Read for secs, or until the bytes end with until."""
    out = b""
    deadline = time.time() + secs
    while time.time() < deadline:
        if until and out.endswith(until):
            break
        sock.settimeout(0.1)
        try:
            out += sock.recv(65536)
        except socket.timeout:
            pass
    return out

BASE_PORT = int(os.environ.get("IVTOOLS_MCP_TEST_PORT", "21830"))


def run(backend):
    c = Checker("prompt_socket")
    proc = raw_session(backend, BASE_PORT)
    a = socket.create_connection(("127.0.0.1", BASE_PORT), 5)
    b = socket.create_connection(("127.0.0.1", BASE_PORT), 5)
    try:
        # off by default: a socket client reads exactly what it always has
        c.check("1+1 on a fresh connection", exchange(a, "1+1"), b"2\n")
        c.check("return() on a fresh connection, no bytes at all",
                exchange(a, "return()"), b"")

        c.check('prompt(1)', exchange(a, "prompt(1)"), b"1\n(comt) ")
        c.check("1+1 once opted in", exchange(a, "1+1"), b"2\n(comt) ")
        c.check("return() once opted in, framed by the prompt alone",
                exchange(a, "return()"), b"(comt) ")
        c.check("2* leaves the continuation prompt, and no other",
                exchange(a, "2*"), b"> ")
        c.check("3 completes it", exchange(a, "3"), b"6\n(comt) ")

        # the flag belongs to the connection, not to the interpreter
        c.check("2+2 on the other connection, still opted out",
                exchange(b, "2+2"), b"4\n")
        c.check("1+1 back on the first, still opted in",
                exchange(a, "1+1"), b"2\n(comt) ")

        # the text belongs to the connection too, and a client that frames on
        # it needs one no value of its own can imitate
        c.check('prompt(1 "__RDY__")', exchange(a, 'prompt(1 "__RDY__")'),
                b"1\n__RDY__")
        c.check('print("done (comt) ") is text, not a boundary',
                exchange(a, 'print("done (comt) ")'),
                b"done (comt) \n__RDY__")
        c.check('prompt(1) on the other connection gets the default text',
                exchange(b, "prompt(1)"), b"1\n(comt) ")
        c.check("1+1 on the first still has its own text",
                exchange(a, "1+1"), b"2\n__RDY__")

        # a slice shares its parent's whole backing string, so the text has to
        # be read slice-aware or the wrong prompt is installed
        c.check('prompt(1 ("abcdefg"@2:5))',
                exchange(a, 'prompt(1 ("abcdefg"@2:5))'), b"1\ncde")
        c.check("1+1 with the sliced text", exchange(a, "1+1"), b"2\ncde")
        c.check("prompt(1 `sym) takes a symbol too",
                exchange(a, "prompt(1 `sym)"), b"1\nsym")

        # lineno mode rewrites a prompt by splicing the number in before its
        # last ")", so a text without one is left alone -- which is what keeps
        # a client's boundary from moving under it mid-session
        c.check("lineno(:comt true) leaves a text with no ) alone",
                exchange(a, "lineno(:comt true)"), b"1\nsym")
        c.check("1+1 with lineno on", exchange(a, "1+1"), b"2\nsym")
        exchange(a, "lineno(:comt false)")
        exchange(b, 'prompt(1 "(comt) ")')
        c.check("lineno(:comt true) does rewrite one that has a )",
                (exchange(b, "lineno(:comt true)").split(b"\n")[-1]
                 .startswith(b"(comt:")), True)
        exchange(b, "lineno(:comt false)")

        # A run for another connection must leave this one's prompt as it
        # found it, flag and text both. update() yields to the reactor, and
        # under comterp that dispatches the waiting connection right there,
        # nested inside this expression; comdraw reaches it after the
        # expression instead. Either way the outer prompt has to survive, so
        # the other connection's input goes out mid-expression and is read
        # back afterwards, whenever it was served.
        exchange(a, 'prompt(1 "TOKA")')
        a.sendall(b'print("a\\n");usleep(1200000);update();usleep(1200000);99\n')
        time.sleep(0.4)
        b.sendall(b"2+2\n")
        if backend == "comterp":
            c.check("the other connection is served mid-expression",
                    drain(b, 1.2), b"4\n(comt) ")
        got = drain(a, 4, until=b"TOKA")
        c.check("the other run left this connection's prompt alone", got,
                b"a\n99\nTOKA")
        c.check("and did not latch the other's setting",
                exchange(a, "7+7"), b"14\nTOKA")
        if backend != "comterp":
            c.check("the other connection was served, after the expression",
                    drain(b, 2), b"4\n(comt) ")
    finally:
        a.close()
        b.close()
        proc.terminate()
        proc.wait()
    return c.report()


def run_console(backend):
    """A prompt text set at the console belongs to the console.

    stdin is a connection like any other here. It needs a tty: comterp
    disables both prompts when stdin is a file or a pipe, so a pipe cannot see
    this at all.
    """
    c = Checker("prompt_console")
    port = BASE_PORT + 1
    env = dict(os.environ)
    if os.environ.get("IVTOOLS_DYLD"):
        env["DYLD_LIBRARY_PATH"] = os.environ["IVTOOLS_DYLD"]
    from harness import interpreter
    pid, fd = pty.fork()
    if pid == 0:
        for k, v in env.items():
            os.environ[k] = v
        os.execvp(interpreter(backend), [interpreter(backend), "listen",
                                         str(port)])

    def read(secs):
        out = b""
        deadline = time.time() + secs
        while time.time() < deadline:
            r, _, _ = select.select([fd], [], [], 0.05)
            if not r:
                continue
            try:
                out += os.read(fd, 65536)
            except OSError:
                break
        return out

    try:
        read(1.5)
        os.write(fd, b'prompt(1 "custom> ")\n')
        c.check('prompt(1 "custom> ") at the console',
                b"custom> " in read(1.2), True)
        os.write(fd, b"1+1\n")
        c.check("1+1 keeps it", b"custom> " in read(1.2), True)
        sock = socket.create_connection(("127.0.0.1", port), 5)
        c.check("a socket client is not given the console's text",
                exchange(sock, "prompt(1)"), b"1\n(comt) ")
        sock.close()
        os.write(fd, b"2+2\n")
        c.check("the console keeps its own after that",
                b"custom> " in read(1.2), True)
    finally:
        try:
            os.write(fd, b"exit()\n")
            read(0.5)
            os.kill(pid, 9)
            os.waitpid(pid, 0)
        except Exception:
            pass
    return c.report()
