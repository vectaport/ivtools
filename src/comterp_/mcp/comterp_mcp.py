#!/usr/bin/env python3
"""comterp_mcp -- expose a live comterp session over the Model Context Protocol.

Speaks newline-delimited JSON-RPC 2.0 on stdin/stdout (the MCP stdio
transport) and drives one long-lived interpreter over its command socket.

That transport is what keeps this server small. It writes no banner, answers
one request with one reply, reports an open parse as "> ", and -- once asked
with prompt(1) -- marks the end of each reply with the same prompt a terminal
gets. Every boundary is therefore read rather than inferred, so nothing here
has to time a silence or write a marker of its own into the session.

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

# comterp's prompt pair, once a connection has asked for it with prompt().
# PROMPT is written when the interpreter is ready for the next statement, so
# it ends a reply -- including the reply of a statement that yields no value,
# which sends no other bytes at all. HELD is the whole reply while a parse
# stays open, and carries no prompt behind it.
#
# The text is this server's own, not the terminal's "(comt) ": a reply ends at
# the first prompt, so a value that ended in the prompt's text would be
# truncated there. prompt() keeps it to this connection, leaving the terminal
# and every other client their own.
#
# It holds no ")": lineno(:comt true) rewrites a prompt by splicing the line
# number in before the last one, which would move this boundary mid-session.
PROMPT = ("__ivtools_mcp_rdy_%s__" % uuid.uuid4().hex[:12]).encode("utf-8")
HELD = b"> "

# How long a lone HELD must stand before it is read as an open parse. It is
# also what print("> ") writes from an expression still running, and nothing
# in band separates the two; neither reading can damage the session, since
# nothing is ever written behind it.
SETTLE = 0.25

COMTERP_CMD = os.environ.get("COMTERP_MCP_CMD", "comterp listen {port}")
DEFAULT_TIMEOUT = float(os.environ.get("COMTERP_MCP_TIMEOUT", "30"))
SEED_SCRIPT = os.environ.get("COMTERP_MCP_SEED", "")


def log(msg):
    sys.stderr.write("comterp_mcp: %s\n" % msg)
    sys.stderr.flush()


def interpreter_env():
    """The environment the interpreter is launched with.

    macOS strips DYLD_* across an exec of a SIP-protected python3, so an
    interpreter built in a source tree never inherits the library path a
    client set for this server. IVTOOLS_DYLD carries it through.
    """
    env = dict(os.environ)
    if env.get("IVTOOLS_DYLD"):
        env["DYLD_LIBRARY_PATH"] = env["IVTOOLS_DYLD"]
    return env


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
                env=interpreter_env(),
            )
        except OSError as exc:
            raise RuntimeError(
                "cannot run %r (%s). Set COMTERP_MCP_CMD to the command that "
                "starts your interpreter." % (" ".join(argv), exc)
            )
        self.buf = b""
        self.held = []
        self.wedged = ""
        try:
            self.sock = self._connect(port)
            self._opt_in()
        except Exception:
            # Half a session is worse than none: the process is alive, so
            # ensure() would pass and every later call would fail on a socket
            # that was never made. Clear it and let the next call start over.
            self.close()
            raise
        if SEED_SCRIPT:
            self.eval('run("%s")' % SEED_SCRIPT)

    def _opt_in(self):
        """Ask this connection for a prompt after each statement.

        The prompt is what frames a reply. Without it a statement that yields
        no value -- return(), update() -- sends no bytes, so nothing marks
        where one reply ends and the next begins, and a client is left timing
        the silence.
        """
        self._send('prompt(1 "%s")' % PROMPT.decode("utf-8"))
        deadline = time.time() + 5
        while time.time() < deadline:
            if self.buf.endswith(PROMPT):
                self.buf = b""
                return
            # A reply that stands complete without a prompt behind it is the
            # answer of an interpreter that has no prompt() to call.
            if not self._read(0.2) and self.buf.endswith(b"\n"):
                break
        raise RuntimeError(
            "this interpreter does not prompt on its command socket: prompt(1) "
            "answered %r. It predates the prompt() command -- rebuild ivtools, "
            "or point COMTERP_MCP_CMD at a newer binary." % self._take()
        )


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

        The expression goes over on its own and nothing follows it. comterp
        answers "> " when its parse is still open -- either the caller asked
        to hold a fragment or sent an unfinished one -- and otherwise answers
        the value, ending with the prompt that says it is ready for the next
        statement.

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

        # The reply ends at a prompt. Until one arrives there is nothing to
        # decide and nothing to send: an expression still running leaves the
        # socket quiet, and quiet is not a signal.
        while True:
            self._collect(lambda b: b.endswith(PROMPT) or b == HELD,
                          deadline, timeout)
            if self.buf.endswith(PROMPT):
                break
            # Exactly "> ", nothing else. An open parse is the interpreter
            # waiting on this client, so nothing further will come; the same
            # two bytes from print("> ") are followed by more. Where the
            # caller said to expect an open parse, take it at its word;
            # otherwise let the quiet stand for SETTLE first.
            if hold or not self._read(SETTLE):
                self.buf = b""
                self.held.append(expression)
                note = ("comterp's parse is open after %s"
                        % ", ".join(repr(f) for f in self.held))
                if not hold:
                    note += ("; send the rest in the next call, or "
                             "comterp_restart to abandon it")
                return "", note
        if hold:
            notes.append("this fragment was already complete, so it was "
                         "evaluated rather than held")
        reply = self.buf[:-len(PROMPT)].decode("utf-8", "replace").strip("\n")
        self.buf = b""

        lost, self.lost = self.lost, ""
        held, self.held = self.held, []
        if lost:
            notes.insert(0, lost)
        if held:
            notes.append("completes the expression held by %s"
                         % ", ".join(repr(frag) for frag in held))
        return reply, "; ".join(notes)

    def _send(self, line):
        try:
            self.sock.sendall(("%s\n" % line).encode("utf-8"))
        except (socket.error, OSError) as exc:
            self._await_exit()
            raise RuntimeError("comterp session is gone (%s)" % exc)

    def _read(self, timeout):
        """Append whatever arrives within timeout; True if anything did."""
        self.sock.settimeout(timeout)
        try:
            chunk = self.sock.recv(65536)
        except socket.timeout:   # checked first: it is an OSError too
            return False
        except (socket.error, OSError) as exc:
            self._await_exit()
            raise RuntimeError("the interpreter's connection failed (%s). "
                               "exit() and quit() end the session." % exc)
        if not chunk:
            self._await_exit()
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

    def _await_exit(self):
        """Let an interpreter whose connection has ended finish exiting.

        Its socket closes before its process is gone, and ensure() goes by the
        process: a call arriving in between would be sent down the dead socket.
        """
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            pass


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
