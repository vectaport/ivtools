#!/usr/bin/env python3
"""comterp_mcp -- expose a live comterp session over the Model Context Protocol.

Speaks newline-delimited JSON-RPC 2.0 on stdin/stdout (the MCP stdio
transport) and drives one long-lived comterp subprocess over a pipe pair.

Nothing but protocol messages may ever reach stdout; diagnostics go to stderr.
"""

import json
import os
import select
import subprocess
import sys
import time
import uuid

PROTOCOL_VERSION = "2025-06-18"
SERVER_NAME = "comterp"
SERVER_VERSION = "0.1.0"

# Each eval is followed by a sentinel print whose echo marks end-of-reply.
# Framing on the marker rather than on a line count makes the reply shape
# (scalar, multi-line list, error text, nothing at all) and the pipe's
# buffering both irrelevant.
SENTINEL = "__ivtools_mcp_eor_%s__" % uuid.uuid4().hex[:12]

DEFAULT_TIMEOUT = float(os.environ.get("COMTERP_MCP_TIMEOUT", "30"))
COMTERP_BIN = os.environ.get("COMTERP_MCP_BIN", "comterp")
SEED_SCRIPT = os.environ.get("COMTERP_MCP_SEED", "")

# Interactive prompts the backend writes into the reply stream. comterp on a
# pipe writes none; comdraw and drawserv write "(comt) " before every reply
# and "> " while a parse is pending. Stripped only at a line start, so a
# prompt string occurring inside a value survives.
PROMPTS = ("(comt) ", "> ")


def log(msg):
    sys.stderr.write("comterp_mcp: %s\n" % msg)
    sys.stderr.flush()


def strip_prompts(text, leading=False):
    """Remove interactive prompts from the end of one read's output.

    A prompt-writing backend lays a reply out as "<value>\n(comt) ": the
    prompt immediately precedes whatever it reads next, so it lands at the
    end of a read and always just after a newline, or alone when the read
    returned nothing else. Requiring that newline is what keeps a value of
    print("> hello") -- which begins exactly like a continuation prompt --
    and interior blank lines intact.

    leading additionally eats prompts off the front, for drained leftovers,
    which are prompt noise rather than anybody's value.
    """
    while True:
        # Trailing newlines go either way: they are dropped at the end of this
        # function regardless, so passing over them to reach a prompt behind
        # them costs nothing and loses nothing.
        probe = text.rstrip("\n")
        for prompt in PROMPTS:
            if not probe.endswith(prompt):
                continue
            before = probe[:-len(prompt)]
            if not before or before.endswith("\n"):
                text = before
                break
        else:
            break
    while leading:
        for prompt in PROMPTS:
            if text.startswith(prompt):
                text = text[len(prompt):]
                break
        else:
            break
    return text.strip("\n")


class ComterpSession(object):
    """One comterp subprocess, for the lifetime of this server.

    Interpreter state -- variables, funcs, open files -- lives in that
    process, so successive evals see each other's effects. A dropped
    subprocess loses all of it; restart() makes that visible rather than
    silently continuing against a fresh interpreter.
    """

    def __init__(self):
        self.proc = None
        self.buf = b""
        self.generation = 0
        self.held = []
        self.seq = 0
        self.wedged = ""
        self.lost = ""

    def start(self):
        try:
            self.proc = subprocess.Popen(
                [COMTERP_BIN],
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                bufsize=0,
            )
        except OSError as exc:
            raise RuntimeError(
                "cannot start %r (%s). Set COMTERP_MCP_BIN to its full path."
                % (COMTERP_BIN, exc)
            )
        self.buf = b""
        self.held = []
        self.wedged = ""
        self.generation += 1
        # Absorb the startup banner (and the first prompt) so it never lands
        # in a caller's reply. A graphical backend also realizes its canvas
        # here, before any expression that draws into it.
        self.eval("0", priming=True)
        if SEED_SCRIPT:
            self.eval('run("%s")' % SEED_SCRIPT)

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
        if self.proc is None:
            return
        try:
            self.proc.stdin.close()
        except (IOError, OSError, ValueError):
            pass
        try:
            self.proc.terminate()
            self.proc.wait(timeout=5)
        except Exception:
            pass
        self.proc = None

    def eval(self, expression, timeout=None, priming=False, hold=False):
        """Evaluate one expression; return (reply_text, note).

        hold writes the expression without the end-of-reply print, leaving
        comterp's parse open for the next call to continue. That is the
        terminal's multi-line entry reached over MCP: `1+` held, then `4+4`,
        evaluates to 9.

        note carries what the reply alone cannot show -- that a fragment is
        being held, or that one was completed by the framing instead of by
        the caller.

        priming suppresses the reply and the note, for the throwaway eval
        that clears startup output before any caller sees one.
        """
        timeout = DEFAULT_TIMEOUT if timeout is None else timeout
        if not priming:
            if self.wedged:
                # The interpreter never answered the last expression, so it
                # may still be running it and no longer reading input. Writing
                # to it can block indefinitely once the pipe fills, and a
                # reply arriving late belongs to the abandoned expression, not
                # to this one. Neither is recoverable from here.
                raise RuntimeError(
                    "this session is not answering: %s. Its state cannot be "
                    "trusted and it may not be reading input, so no further "
                    "expression is sent. Call comterp_restart." % self.wedged
                )
            self.ensure()

        if hold:
            try:
                self.proc.stdin.write(("%s\n" % expression).encode("utf-8"))
                self.proc.stdin.flush()
            except (IOError, OSError, ValueError) as exc:
                raise RuntimeError("comterp session is gone (%s)" % exc)
            self.held.append(expression)
            return "", ("held; comterp is waiting for the rest of %r"
                        % " ".join(self.held))

        # Whatever is buffered now predates this expression: a held fragment
        # yields no value, so anything here is output an earlier call left
        # unread, and reporting it beats folding it into this reply.
        stale = strip_prompts(self._drain_now().decode("utf-8", "replace"),
                              leading=True)

        # One marker per call. A reply from an abandoned expression therefore
        # carries a marker no later call is waiting for, and cannot be read as
        # that call's result.
        self.seq += 1
        sentinel = "%s_%d" % (SENTINEL, self.seq)
        payload = '%s\nprint("%s")\n' % (expression, sentinel)
        try:
            self.proc.stdin.write(payload.encode("utf-8"))
            self.proc.stdin.flush()
        except (IOError, OSError, ValueError) as exc:
            raise RuntimeError("comterp session is gone (%s)" % exc)

        marker = sentinel.encode("utf-8")
        deadline = time.time() + timeout
        while marker not in self.buf:
            if self.proc.poll() is not None:
                text = self.buf.decode("utf-8", "replace")
                self.buf = b""
                raise RuntimeError(
                    "comterp exited while evaluating (output so far: %r). "
                    "exit() and quit() end the session." % text
                )
            if time.time() > deadline:
                text = self.buf.decode("utf-8", "replace")
                self.buf = b""
                self.wedged = ("an expression timed out after %gs with no "
                               "end-of-reply marker" % timeout)
                raise RuntimeError(
                    "timed out after %gs with no end-of-reply marker "
                    "(output so far: %r). Either the expression is still "
                    "running, or an unclosed bracket is consuming input -- "
                    "comterp reads into an open ( [ { indefinitely, and only "
                    "comterp_restart clears that. Hold the fragments instead "
                    "to build a bracketed expression across calls."
                    % (timeout, text)
                )
            self._read_once(0.2)

        raw, _, rest = self.buf.partition(marker)
        self.buf = rest.lstrip(b"\n")
        reply = strip_prompts(raw.decode("utf-8", "replace"))
        if priming:
            return "", ""

        held, self.held = self.held, []
        lost, self.lost = self.lost, ""
        notes = []
        if lost:
            notes.append(lost)
        if stale:
            notes.append("output %r was still unread from an earlier call"
                         % stale)
        if held:
            notes.append("completes the expression held by %s"
                         % ", ".join(repr(frag) for frag in held))
        if not reply:
            # comterp continues an unfinished expression with whatever comes
            # next, which unheld is the end-of-reply print: its side effect
            # emits the marker, so the combined value arrives behind it.
            self._read_once(0.2)
            trailing = strip_prompts(
                self._drain_now().decode("utf-8", "replace"), leading=True)
            if trailing:
                notes.append(
                    "this expression was unfinished, so comterp continued it "
                    "with the end-of-reply print and evaluated the pair, "
                    "giving %r -- hold the fragment to continue it in the "
                    "next call instead" % trailing
                )
        return reply, "; ".join(notes)

    def _read_once(self, timeout):
        ready, _, _ = select.select([self.proc.stdout], [], [], timeout)
        if not ready:
            return
        chunk = os.read(self.proc.stdout.fileno(), 65536)
        if chunk:
            self.buf += chunk

    def _drain_now(self):
        """Take whatever is already buffered without waiting for more."""
        while True:
            ready, _, _ = select.select([self.proc.stdout], [], [], 0)
            if not ready:
                break
            chunk = os.read(self.proc.stdout.fileno(), 65536)
            if not chunk:
                break
            self.buf += chunk
        stale, self.buf = self.buf, b""
        return stale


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
next, which is how multi-line entry works at the terminal. Set hold to send
a fragment: `1+` held, then `4+4`, gives 9. Fragments join on whitespace,
which is also the argument separator, so break after an operator or beside a
comma -- breaking between two operands makes a new argument instead. Without
hold the framing finishes the expression itself, and an open bracket consumes
every later call until comterp_restart."""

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
                    "description": "Leave the expression open instead of "
                                   "evaluating it, for the next call to "
                                   "continue. Hold every fragment but the "
                                   "last. Default false.",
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
        reply = "(held)" if hold else "(no value)"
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
        if command:
            return run_eval("help(%s)" % command)
        return run_eval("help()")

    if name == "comterp_restart":
        SESSION.restart()
        return text_result("comterp session restarted (generation %d)"
                           % SESSION.generation)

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

    return {
        "jsonrpc": "2.0",
        "id": req_id,
        "error": {"code": -32601, "message": "method not found: %s" % method},
    }


def ok(req_id, result):
    return {"jsonrpc": "2.0", "id": req_id, "result": result}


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
        except TypeError as exc:
            out.write(json.dumps({
                "jsonrpc": "2.0", "id": None,
                "error": {"code": -32600, "message": "invalid request: %s" % exc},
            }) + "\n")
            out.flush()
            continue
        except ValueError:
            out.write(json.dumps({
                "jsonrpc": "2.0", "id": None,
                "error": {"code": -32700, "message": "parse error"},
            }) + "\n")
            out.flush()
            continue

        try:
            response = handle(request)
        except Exception as exc:  # never let one bad call kill the server
            log("internal error: %r" % exc)
            response = {
                "jsonrpc": "2.0", "id": request.get("id"),  # a dict by here
                "error": {"code": -32603, "message": "internal error: %s" % exc},
            }

        if response is not None:
            out.write(json.dumps(response) + "\n")
            out.flush()

    SESSION.close()


if __name__ == "__main__":
    main()
