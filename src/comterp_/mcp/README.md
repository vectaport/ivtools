# comterp_mcp -- a live comterp session over MCP

`comterp_mcp.py` exposes a running comterp interpreter to any MCP client
(Claude Code, Claude Desktop, or anything else speaking the protocol). An LLM
then drives comterp by typing the expressions a person would type, and reads
back values that are themselves comterp source.

No adapter layer sits in between. The Model Context Protocol wants a tool
catalog, a call, and a result; comterp already answers all three as
`help()`, the expression, and the value. This server is the JSON-RPC
envelope around that and nothing more.

## Requirements

- `comterp` (or `comdraw`, or `drawserv`) on `PATH`
- Python 3.6 or later -- standard library only, nothing to install

Not yet wired into `make install`; run it from the source tree.

## Configuring a client

For Claude Code, in a project's `.mcp.json`:

```json
{
  "mcpServers": {
    "comterp": {
      "command": "python3",
      "args": ["/path/to/ivtools/src/comterp_/mcp/comterp_mcp.py"]
    }
  }
}
```

Claude Desktop takes the same object under `mcpServers` in
`claude_desktop_config.json`. To drive the drawing editor instead of the bare
interpreter, add the backend to that entry:

```json
"env": { "COMTERP_MCP_BIN": "comdraw" }
```

### Environment

| Variable | Default | Meaning |
|---|---|---|
| `COMTERP_MCP_BIN` | `comterp` | Backend to run: `comterp`, `comdraw`, `drawserv`, or a full path |
| `COMTERP_MCP_SEED` | none | Script `run()` on startup, before any call |
| `COMTERP_MCP_TIMEOUT` | `30` | Seconds to wait for one expression |

## Tools

- **`comterp_eval`** -- evaluate one expression, return its value. Set
  `hold` to leave it open for the next call to continue instead.
- **`comterp_help`** -- the command catalog, or one command's docstring.
- **`comterp_restart`** -- discard the session and start a fresh interpreter.

## The session is live

One comterp subprocess is started on the first call and kept for the
server's lifetime, so calls see each other's effects:

```
1+1                -> 2
a=5                -> 5
a+1                -> 6
lst=1,2,3          -> {1,2,3}
help(atan2)        -> "dbl=atan2(y x) -- returns the arc tangent of y over x"
```

Variables, funcs and open files persist until the server stops or
`comterp_restart` is called. The interpreter's own `exit()` and `quit()` end
the session; the next call reports that and starts a new one.

With `COMTERP_MCP_BIN=comdraw` the same calls drive a mapped canvas:

```
colorsrgb("#00f")               -> (no value)
r=rect(100,100,300,200)         -> <RectComp>
e=ellipse(420,150,60,40)        -> <EllipseComp>
t=text(110,260 "drawn over MCP") -> <TextComp>
update()                        -> (no value)
sel=select(:all)                -> {<RectComp>,<EllipseComp>,<TextComp>}
```

That last value is the point of the exercise: the editor's answer about its
own contents comes back as a comterp list, in comterp syntax, ready to be
sent back in.

Nothing paints until `update()`, since `select()` no longer forces a
repaint -- a silent canvas usually means a missing `update()` rather than a
failed draw.

## How a reply is framed

Each expression is followed by a sentinel `print()`, and the server reads
until that marker echoes. Framing on the marker rather than on a line count
makes every reply shape work the same way -- a scalar, a multi-line list, a
`comterp: (N) message` diagnostic, or no value at all -- and makes the pipe's
buffering irrelevant.

An interpreter error and a `nil` are both ordinary results, returned as the
value text. MCP's `isError` is set when the session itself failed -- comterp
could not be started, the expression timed out, the process exited -- or
when a call is refused because making it would damage something, which is
the next section.

A prompt-writing backend lays a reply out as `<value>\n(comt) `: the prompt
immediately precedes whatever it reads next, so it lands at the edge of a
read and never inside a value. Only the edges are stripped, and only where a
newline or the start of the block is behind the prompt -- so `print("> hello")`
returns `> hello` and interior blank lines survive, on a prompt-writing
backend and on the bare interpreter alike.

A prompt-writing backend's startup banner is absorbed by a throwaway eval
before any caller sees a reply, which is also where a graphical backend
realizes its canvas.

## An expression may span several calls

comterp holds an unfinished expression -- a trailing operator, an open
bracket -- and completes it with whatever arrives next. That is how
multi-line entry works at the terminal, and `hold` is how a client reaches
it: hold every fragment but the last.

```
1+        :hold   -> (held)        comterp is waiting for the rest
4+4               -> 9            the two inputs are one expression
```

The fragments join the way the terminal joins them: **the break is
whitespace**. Since whitespace is comterp's argument separator, where a
fragment ends decides the arity, and both readings below are legal:

```
(1,2               :hold   -> (held)
,3)                        -> {1,2,3}

print("%v " (1,2   :hold   -> (held)
3))                        -> {1,2} 3 [2]
```

The first continues the tuple, because the next fragment opens with the
comma. The second breaks between two operands, so the whitespace makes `3` a
second argument to `print` -- a list and an int, not a three-element list.
Break after an operator, or on either side of a comma; between two operands,
expect a new argument.

Holding is also the only way to open a bracket at all. The marker that
frames a reply (below) is itself input, so an *unheld* `[1,2` consumes it,
then consumes every later call -- comterp reads into an open `(`, `[` or `{`
indefinitely, and only `comterp_restart` clears that.

An unheld fragment that is merely unfinished, rather than bracket-open, is
instead completed by the marker itself: `1+` becomes `1+print(...)`. The
reply says so when the pair yields a value. When it does not -- `a=` assigns
the marker's return and echoes nothing -- there is no output to detect it
from, so the reply is just `(no value)` and `a` is quietly blank. Nothing
desynchronizes either way; the next call is clean.

The signal for that case exists, just not on this transport. comterp holds
the state in `_continuation_prompt` and already writes it as `> `; what
varies is which input path suppresses it. A `comterp listen` socket peer is
sent `> ` and nothing else -- no banner, no per-reply `(comt) ` prompt -- so
a program on a socket can read pending-parse state directly:

```
on connect              ''
after 1+1               '2\n'
after 1+  (incomplete)  '> '
after 4+4               '9\n'
```

The stdin path instead calls `disable_prompt()` for a regular file or a
FIFO (`src/comterp_/main.c`), which is the right call for a file -- nobody
is reading a prompt -- and takes the signal with it for a pipe. This server
still prefers the pipe: `comterp listen` binds every interface, and a port
is a poor trade for one bit of state on something that can `shell()`. The
cost of that choice is this one unreportable case.

## When a call is refused, and when state is lost

Three cases where the honest answer is not a value. All three are reported
rather than smoothed over, because each one means something the caller
believes about the session is no longer true.

**The session stopped answering.** Once an expression times out, the
interpreter is probably still running it and no longer reading input. Two
things follow, and neither is recoverable from here: a write can block
forever once the pipe fills, and a reply arriving late belongs to the
abandoned expression. So a timeout latches the session, and every later
expression is refused -- before anything is written -- naming the reason and
pointing at `comterp_restart`, which terminates the process rather than
writing to it. Markers are also per call, so a late reply carries one no
caller is waiting for.

**The interpreter exited on its own.** Closing the drawing editor, or
evaluating `exit()`, takes every variable and drawing with it. The next call
runs in a fresh interpreter, and says so:

```
[note: the previous interpreter had exited (status 0), so this ran in a
fresh session -- variables, funcs and any drawing from before are gone]
```

**A help lookup during a held expression.** `comterp_help` writes into the
same input as `comterp_eval`, so during a hold it would be read as the
continuation -- the right-hand side of a held `a=`, or more input for an open
bracket. It is refused instead, with the open fragments named.

### A held assignment and comdraw

`hold` is verified against `comterp`. Against `comdraw` the fragments join
and the expression evaluates -- holding `a=` and sending `5` replies `5` --
but the binding does not survive: the next `a+1` reads `a` as unknown. The
same byte sequence driven down a pipe by hand, captured off comdraw's own
stdin to be sure it matched, binds `a` correctly, so the input is not the
difference and the cause is not yet known. comdraw evaluates through
`ComTerpServ`'s inline-eval overloads rather than the plain read loop, which
is the first place to look.

Holding is unaffected on `comterp`, and nothing else about driving `comdraw`
is: the graphical transcripts above were all taken through this server.

## Limits

- **One expression per call, one logical line.** An embedded newline is a
  parse error. Use `;` to sequence, or `hold` to continue across calls.
- **A blocking expression blocks.** `pause()`, or a loop that never ends,
  stops the session until `COMTERP_MCP_TIMEOUT` expires, after which the
  session is refused until restarted. So does an unclosed bracket, which the
  timeout message names.

## Listing it publicly

`REGISTRY.md` covers what publishing to the MCP registry would involve, why
no artifact fits ivtools yet, and why the easiest listing to publish -- a
hosted `remotes` URL -- is the one to avoid. See the section below for that
last reason.

## This is a local shell

comterp has `shell(cmdstr)`, `run(... :popen)` and `socket()`. A tool that
evaluates arbitrary comterp expressions therefore runs arbitrary commands as
whoever started the server. On your own machine driving your own editor that
is exactly the point, but it is the whole story: there is no sandbox and no
allow-list here. Do not attach this to anything you would not give a shell.
