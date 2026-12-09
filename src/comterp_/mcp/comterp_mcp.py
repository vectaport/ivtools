#!/usr/bin/env python3
"""comterp_mcp -- expose a live comterp session over the Model Context Protocol.

Speaks newline-delimited JSON-RPC 2.0 on stdin/stdout (the MCP stdio
transport) and drives one long-lived interpreter over its command socket.

That transport is what keeps this server small. It writes no banner and no
"(comt) " prompt, answers one request with one reply, and reports an open
parse as "> ", so nothing here has to infer any of it from a byte stream
shaped for a human at a terminal.

Nothing but protocol messages may ever reach stdout; diagnostics go to stderr.
"""

import json
import os
import select
import shlex
import socket
import subprocess
import sys
import time
import uuid

PROTOCOL_VERSION = "2025-06-18"
SERVER_NAME = "comterp"
SERVER_VERSION = "0.2.0"

# Printed to mark the end of a reply, since the transport carries no
# end-of-reply signal of its own. One marker serves every call: an unanswered
# expression wedges the session, and only a new process -- and so a new
# socket -- clears it.
SENTINEL = "__ivtools_mcp_eor_%s__" % uuid.uuid4().hex[:12]

# How long a marker echo must stand as the last thing on the socket before the
# reply counts as whole. update() yields to the ACE reactor, which services
# this very connection, so an expression that yields mid-run can have the
# marker evaluated nested and go on writing afterwards.
SETTLE = 0.25

# comterp's entire reply when a parse stays open, written as a prompt. It is
# also what print("> ") writes, so it is read as a held parse only where the
# caller said to expect one.
HELD = b"> "

# {port} is filled in with a free port the interpreter is told to bind.
# A graphical backend takes its command port its own way:
#   COMTERP_MCP_CMD="comdraw -stdin_off -comdraw {port}"
COMTERP_CMD = os.environ.get("COMTERP_MCP_CMD", "comterp listen {port}")
DEFAULT_TIMEOUT = float(os.environ.get("COMTERP_MCP_TIMEOUT", "30"))
SEED_SCRIPT = os.environ.get("COMTERP_MCP_SEED", "")


def log(msg):
    sys.stderr.write("comterp_mcp: %s\n" % msg)
    sys.stderr.flush()


def free_port():
    """A port nothing is listening on, for the interpreter to bind."""
    probe = socket.socket()
    try:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]
    finally:
        probe.close()


class ComterpSession(object):
    """One interpreter subprocess, for the lifetime of this server.

    Interpreter state -- variables, funcs, open files, anything drawn -- lives
    in that process, so successive evals see each other's effects. A dropped
    subprocess loses all of it; ensure() makes that visible rather than
    silently answering from a fresh interpreter.
    """

    def __init__(self):
        self.proc = None
        self.sock = None
        self.buf = b""
        self.held = []
        self.wedged = ""
        self.lost = ""

    def start(self):
        port = free_port()
        argv = shlex.split(COMTERP_CMD.format(port=port))
        try:
            self.proc = subprocess.Popen(
                argv,
                # listen mode serves stdin as a session too. Leave it open and
                # unused: closing it feeds the interpreter an immediate EOF.
                stdin=subprocess.PIPE,
                # shell() writes through system() and print(... :out|:err)
                # bypasses the command socket, so this output never reaches a
                # reply. It goes to this server's stderr, where a client logs
                # it, rather than to a pipe nobody drains -- and never to this
                # process's stdout, which carries the protocol.
                stdout=sys.stderr.fileno(),
                stderr=subprocess.STDOUT,
            )
        except OSError as exc:
            raise RuntimeError(
                "cannot run %r (%s). Set COMTERP_MCP_CMD to the command that "
                "starts your interpreter." % (" ".join(argv), exc)
            )
        try:
            self.sock = self._connect(port)
        except Exception:
            # Half a session is worse than none: the process is alive, so
            # ensure() would pass and every later call would fail on a socket
            # that was never made. Clear it and let the next call start over.
            self.close()
            raise
        self.buf = b""
        self.held = []
        self.wedged = ""
        if SEED_SCRIPT:
            self.eval('run("%s")' % SEED_SCRIPT)

    def _connect(self, port, timeout=10):
        deadline = time.time() + timeout
        while True:
            if self.proc.poll() is not None:
                raise RuntimeError(
                    "the interpreter exited (status %s) before accepting a "
                    "connection on port %d" % (self.proc.returncode, port)
                )
            try:
                return socket.create_connection(("127.0.0.1", port), 1)
            except (socket.error, OSError):
                if time.time() > deadline:
                    raise RuntimeError(
                        "the interpreter never listened on port %d. A build "
                        "without networking cannot: configure with the in-tree "
                        "ACE-lite (the default) or --with-ace." % port
                    )
                time.sleep(0.1)

    def ensure(self):
        """Start the interpreter, reporting a death the caller did not ask for.

        An interpreter that exits between calls -- the drawing editor closed,
        exit() evaluated, a crash -- takes every variable and drawing with it.
        Restarting silently would answer the next call from a fresh session as
        though nothing happened, so the loss is latched and reported.
        """
        if self.proc is None:
            self.start()
        elif self.proc.poll() is not None:
            status = self.proc.returncode
            self.start()
            self.lost = ("the previous interpreter had exited (status %s), so "
                         "this ran in a fresh session -- variables, funcs and "
                         "any drawing from before are gone" % status)

    def restart(self):
        self.close()
        self.start()

    def close(self):
        if self.sock is not None:
            try:
                self.sock.close()
            except (socket.error, OSError):
                pass
            self.sock = None
        if self.proc is None:
            return
        for pipe in (self.proc.stdin,):
            try:
                if pipe is not None:
                    pipe.close()
            except (IOError, OSError, ValueError):
                pass
        try:
            self.proc.terminate()
            self.proc.wait(timeout=5)
        except Exception:
            pass
        self.proc = None

    def eval(self, expression, timeout=None, hold=False):
        """Evaluate one expression; return (reply_text, note).

        The expression goes over on its own. comterp answers "> " when its
        parse is still open -- either the caller asked to hold a fragment or
        sent an unfinished one -- and otherwise answers the value, which the
        marker written behind it confirms has arrived whole.

        note carries what the reply alone cannot show: that a fragment is
        being held, that one was just completed, or that the interpreter
        underneath has been replaced.
        """
        timeout = DEFAULT_TIMEOUT if timeout is None else timeout
        if self.wedged:
            # The interpreter never answered the last expression, so it is
            # probably still running it. A reply arriving late would belong to
            # that expression rather than to this one, and no state here can
            # be trusted. Only a new process clears it.
            raise RuntimeError(
                "this session is not answering: %s. Call comterp_restart."
                % self.wedged
            )
        self.ensure()

        while self._read(0.01):   # anything already here predates this call
            pass
        stale = self._take() if self.buf else ""
        self._send(expression)
        deadline = time.time() + timeout
        notes = []
        if stale:
            notes.append("output %r was left unread by an earlier call, whose "
                         "reply this server judged complete too early" % stale)

        # A reply of "> " alone means the parse is open -- and is also what
        # print("> ") writes from an expression still running. Nothing in band
        # separates the two, so the open-parse reading is always taken: it
        # costs a value that turns up in a later reply, where writing the
        # marker into an open bracket costs the whole session.
        self._collect(lambda b: b == HELD or b.endswith(b"\n"),
                      deadline, timeout)
        if self.buf == HELD:
            self.buf = b""
            self.held.append(expression)
            note = ("comterp's parse is open after %s"
                    % ", ".join(repr(f) for f in self.held))
            if not hold:
                note += ("; send the rest in the next call, or comterp_restart "
                         "to abandon it. If instead this expression printed "
                         '"> " and is still running, its value will arrive '
                         "with a later reply")
            return "", note
        if hold:
            notes.append("this fragment was already complete, so it was "
                         "evaluated rather than held")

        reply, completed = self._frame(deadline, timeout)
        if completed:
            notes.append("this expression was unfinished and the end-of-reply "
                         "print completed it -- pass hold to continue it in "
                         "the next call instead")

        lost, self.lost = self.lost, ""
        held, self.held = self.held, []
        if lost:
            notes.insert(0, lost)
        if held:
            notes.append("completes the expression held by %s"
                         % ", ".join(repr(frag) for frag in held))
        return reply, "; ".join(notes)

    def _frame(self, deadline, timeout):
        """Read a whole reply; also report whether the marker completed it.

        The marker goes out without waiting on the expression's own output, so
        nothing here reads completion from a first output line. It ends the
        reply only once it has stood as the last thing on the socket for
        SETTLE: update() yields to the reactor servicing this connection, so a
        marker can be evaluated nested, mid-run, and be written ahead of the
        value it was meant to follow.
        """
        marker = SENTINEL.encode("utf-8")
        sent = 0
        while True:
            self._send('print("%s")' % SENTINEL)
            sent += 1
            self._collect(lambda b: b.count(marker) >= sent
                          or b.endswith(HELD), deadline, timeout)
            if marker not in self.buf and self.buf.endswith(HELD):
                # The expression left a parse open behind its own output, so
                # the marker was read as a continuation of it and cannot run.
                # The open parse now holds text nobody meant, and only a new
                # process clears it.
                text = self._take()
                self.wedged = ("an expression left its parse open behind its "
                               "output, absorbing the end-of-reply marker")
                raise RuntimeError(
                    "this expression left a parse open after writing %r, so "
                    "the end-of-reply marker was read as part of it and that "
                    "parse now holds text nobody meant. Call comterp_restart, "
                    "and pass hold to build an expression across calls."
                    % text
                )
            self._read(SETTLE)
            # Only real output behind the last marker means the expression was
            # still running when that marker ran. Whitespace is the marker
            # reply's own line terminator, which an absorbed marker lacks.
            if not self.buf.rpartition(marker)[2].strip():
                break
        pieces = self.buf.split(marker)
        self.buf = b""
        # An open parse writes "> " and then takes the marker's own line as its
        # continuation, so that prompt is all that precedes the first echo.
        completed = pieces[0] == HELD
        if completed:
            pieces[0] = b""
        text = b"".join(pieces).decode("utf-8", "replace")
        return text.strip("\n"), completed

    def _send(self, line):
        try:
            self.sock.sendall(("%s\n" % line).encode("utf-8"))
        except (socket.error, OSError) as exc:
            raise RuntimeError("comterp session is gone (%s)" % exc)

    def _read(self, timeout):
        """Append whatever arrives within timeout; True if anything did."""
        self.sock.settimeout(timeout)
        try:
            chunk = self.sock.recv(65536)
        except socket.timeout:   # checked first: it is an OSError too
            return False
        except (socket.error, OSError) as exc:
            raise RuntimeError("the interpreter's connection failed (%s). "
                               "exit() and quit() end the session." % exc)
        if not chunk:
            raise RuntimeError("the interpreter closed the connection")
        self.buf += chunk
        return True

    def _collect(self, done, deadline, timeout):
        """Read until done(buffer), the deadline, or the interpreter's death."""
        while not done(self.buf):
            if self.proc.poll() is not None:
                raise RuntimeError(
                    "comterp exited while evaluating (output so far: %r). "
                    "exit() and quit() end the session." % self._take()
                )
            if time.time() > deadline:
                text = self._take()
                self.wedged = ("an expression timed out after %gs and the "
                               "interpreter may still be running it" % timeout)
                raise RuntimeError(
                    "timed out after %gs with no reply (output so far: %r). "
                    "The expression is still running, so this session's state "
                    "cannot be trusted -- call comterp_restart."
                    % (timeout, text)
                )
            self._read(0.2)

    def _take(self):
        """Empty the buffer, returning it as text."""
        text, self.buf = self.buf.decode("utf-8", "replace"), b""
        return text


SESSION = ComterpSession()


EVAL_DESCRIPTION = """\
Evaluate a comterp expression in a live interpreter session and return its value.

comterp is the command interpreter inside ivtools. Every value it returns is
itself valid comterp syntax, so a reply can be pasted back as input.

The session persists between calls: `a=5` in one call and `a+1` in the next
returns 6. Variables, funcs and open files stay until the server stops.

Reading the reply:
- A value comes back as source text: 6, "str", {1,2,3}, or a multi-line list.
- `nil` is an answer, not a failure. It means one of: a stream or index is
  exhausted or out of range; the question does not apply to the value
  (int("hello")); an argument was never supplied; or the command is not in
  this binary -- check with help(cmd), since an unknown name has no docstring.
- nil propagates: nil+1 and nil>0 are nil, but nil!=0 is true. Never write a
  loop whose termination test goes true on nil.
- Parse errors come back as `comterp: (N) message` lines.

Useful probes: postfix(expr) shows how something actually parsed, help(cmd)
gives a signature, istype(v :sym) inspects a value without consuming it.

An interpreter error and a nil are both ordinary results, reported as the
value text. isError is set only when the session itself failed -- comterp
could not be started, the expression timed out, or the process exited.

An expression may span several calls. comterp holds an unfinished one -- a
trailing operator, an open bracket -- and completes it with whatever arrives
next, which is how multi-line entry works at the terminal. Set hold to send a
fragment deliberately; either way the reply says when a parse is left open, so
an expression that turns out to be unfinished is reported rather than guessed
at. Fragments join on whitespace, which is also the argument separator, so
break after an operator or beside a comma -- breaking between two operands
makes a new argument instead."""

HELP_DESCRIPTION = """\
Look up comterp commands. With no argument, list every command and operator
in this binary. With a command name, return its docstring: the signature in
the form retval=name(arg [optarg] :keyword) -- description, where [] marks an
optional positional and :keyword args are always optional.

A name with no docstring is not in this binary, whatever the docs say."""

TOOLS = [
    {
        "name": "comterp_eval",
        "description": EVAL_DESCRIPTION,
        "inputSchema": {
            "type": "object",
            "properties": {
                "expression": {
                    "type": "string",
                    "description": "One comterp expression, e.g. 'a=5' or "
                                   "'help(atan2)' or 'x=1;y=2;x+y'.",
                },
                "hold": {
                    "type": "boolean",
                    "description": "Send a fragment meant to be incomplete, "
                                   "for the next call to continue. Default "
                                   "false.",
                }
            },
            "required": ["expression"],
            "additionalProperties": False,
        },
    },
    {
        "name": "comterp_help",
        "description": HELP_DESCRIPTION,
        "inputSchema": {
            "type": "object",
            "properties": {
                "command": {
                    "type": "string",
                    "description": "Command or operator name. Omit to list "
                                   "everything. Operators go in quotes: \"++\".",
                }
            },
            "additionalProperties": False,
        },
    },
    {
        "name": "comterp_restart",
        "description": "Discard the interpreter session and start a fresh one. "
                       "All variables, funcs and open files are lost.",
        "inputSchema": {"type": "object", "properties": {},
                        "additionalProperties": False},
    },
]


def text_result(text, is_error=False):
    return {
        "content": [{"type": "text", "text": text}],
        "isError": bool(is_error),
    }


def run_eval(expression, hold=False):
    reply, note = SESSION.eval(expression, hold=hold)
    if not reply:
        reply = "(held)" if SESSION.held else "(no value)"
    if note:
        reply += "\n\n[note: %s]" % note
    return text_result(reply)


def call_tool(name, args):
    if name == "comterp_eval":
        expression = args.get("expression")
        if not isinstance(expression, str) or not expression.strip():
            return text_result("expression must be a non-empty string", True)
        return run_eval(expression, hold=bool(args.get("hold")))

    if name == "comterp_help":
        if SESSION.held:
            # help() would be written into the open parse and become part of
            # the expression being built -- the right-hand side of a held
            # "a=", or more input for an open bracket.
            return text_result(
                "a held expression is open (%s), and a help lookup would be "
                "read as its continuation. Finish the expression first, or "
                "call comterp_restart to abandon it."
                % ", ".join(repr(frag) for frag in SESSION.held), True)
        command = args.get("command")
        return run_eval("help(%s)" % command if command else "help()")

    if name == "comterp_restart":
        SESSION.restart()
        return text_result("comterp session restarted")

    return text_result("unknown tool: %s" % name, True)


def handle(request):
    """Return a response dict, or None for a notification."""
    method = request.get("method")
    req_id = request.get("id")
    params = request.get("params") or {}

    if method == "initialize":
        asked = params.get("protocolVersion")
        version = asked if isinstance(asked, str) and asked else PROTOCOL_VERSION
        return ok(req_id, {
            "protocolVersion": version,
            "capabilities": {"tools": {}},
            "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
        })

    if method == "tools/list":
        return ok(req_id, {"tools": TOOLS})

    if method == "tools/call":
        name = params.get("name")
        args = params.get("arguments") or {}
        try:
            return ok(req_id, call_tool(name, args))
        except RuntimeError as exc:
            return ok(req_id, text_result(str(exc), True))

    if method == "ping":
        return ok(req_id, {})

    if req_id is None:
        return None  # a notification we do not act on

    return error(req_id, -32601, "method not found: %s" % method)


def ok(req_id, result):
    return {"jsonrpc": "2.0", "id": req_id, "result": result}


def error(req_id, code, message):
    return {"jsonrpc": "2.0", "id": req_id,
            "error": {"code": code, "message": message}}


def main():
    out = sys.stdout
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            request = json.loads(line)
            if not isinstance(request, dict):
                raise TypeError("request is %s, not an object"
                                % type(request).__name__)
        except ValueError:
            response = error(None, -32700, "parse error")
        except TypeError as exc:
            response = error(None, -32600, "invalid request: %s" % exc)
        else:
            try:
                response = handle(request)
            except Exception as exc:  # never let one bad call kill the server
                log("internal error: %r" % exc)
                response = error(request.get("id"), -32603,
                                 "internal error: %s" % exc)

        if response is not None:
            out.write(json.dumps(response) + "\n")
            out.flush()

    SESSION.close()


if __name__ == "__main__":
    main()
