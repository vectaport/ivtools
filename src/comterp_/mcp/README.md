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

- `comterp` (or `comdraw`, or `drawserv`) on `PATH`, built with networking --
  the in-tree ACE-lite, which is the default, or `--with-ace`. The server
  talks to the interpreter over its command socket, so a build that cannot
  listen cannot be driven.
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
interpreter, give that entry the command that starts it:

```json
"env": { "COMTERP_MCP_CMD": "comdraw -stdin_off -comdraw {port}" }
```

### Environment

| Variable | Default | Meaning |
|---|---|---|
| `COMTERP_MCP_CMD` | `comterp listen {port}` | Command that starts the interpreter; `{port}` is a free port the server picks |
| `COMTERP_MCP_SEED` | none | Script `run()` on startup, before any call |
| `COMTERP_MCP_TIMEOUT` | `30` | Seconds to wait for one expression |

Each backend takes its command port its own way, which is why this is a
whole command line rather than a binary name: `comterp listen {port}`,
`comdraw -stdin_off -comdraw {port}`, `drawserv -comdraw {port}`.

## Tools

- **`comterp_eval`** -- evaluate one expression, return its value. Set
  `hold` to leave it open for the next call to continue instead.
- **`comterp_help`** -- the command catalog, or one command's docstring.
- **`comterp_restart`** -- discard the session and start a fresh interpreter.

## The session is live

One interpreter subprocess is started on the first call and kept for the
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

Pointed at `comdraw` the same calls drive a mapped canvas:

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

## Why the command socket

comterp's socket transport is the one meant for a program. Driven over it,
the interpreter writes no startup banner, writes no `(comt) ` prompt, answers
one request with exactly one reply, and reports an open parse as `> `:

```
on connect              ''
after 1+1               '2\n'
after 1+  (incomplete)  '> '
after 4+4               '9\n'
after nosuchthing(      '> '
```

The first three are state this server would otherwise have to infer from a
byte stream shaped for a human at a terminal -- which is what the stdin path
is, prompts suppressed for a pipe (`disable_prompt()` in
`src/comterp_/main.c`) precisely because nobody is reading them there.

`> ` is the one that matters most. It is immediate and definite, so a hold
needs no guess: it is why a held expression works against `comdraw` as well as
`comterp` -- holding `a=`, sending `5`, then `a+1` answers `6` -- and why an
unclosed bracket is just an open parse rather than something that consumes
every later call.

"One reply per request" is the part that does not survive contact with
`update()`; the next section is that in full, and it is the open question
about this transport rather than a detail of it.

### How a reply is framed, and what it cannot frame

The server writes one sentinel `print()` and reads to the marker's echo, which
makes the reply's shape irrelevant -- a scalar, a multi-line list, a
`comterp: (N) message` diagnostic, a value that itself begins `> `.

The marker goes out once the open-parse prompt has had its moment to arrive
and has not, so it is never written into an unfinished expression. It does not
wait on the expression's own output, because there may be none: `return()`
completes at the top level printing no value and no newline, and the marker is
the only thing that frames that reply. Nor does it need to wait -- an
expression still running leaves the marker unread on the socket until it ends.

**That framing is unsound for an expression that yields to the reactor.**
`update([usec])` is documented as "yield to ACE reactor event loop", and the
reactor services this very connection, so comterp will read and evaluate the
marker *nested*, in the middle of the expression. Measured:

```
0.00s W 'print("early\n");usleep(500000);update();usleep(1000000);42\n'
0.01s R 'early\n'
0.51s R '__MARK__\n'      <- update() yielded; the marker ran here
1.51s R '42\n'            <- the value, after the marker meant to follow it
```

Sending the expression and the marker in one write does not help; the marker
still arrives at 0.51s. Neither does waiting: the server re-sends the marker
until one stands last for `SETTLE`, which narrows the window but cannot close
it -- an expression that yields and then falls silent longer than `SETTLE`
still ends the reply early, and its remaining output then lands in a later
call. The same expression down a **pipe** keeps the marker strictly behind it
(`42\n__MARK__\n` arrive together at 1.51s), because plain `comterp` does not
register stdin with the reactor; only `listen` and `server` do.

So this transport buys the hold signal and the banner-free, prompt-free reply
at the cost of reply framing for one shape of expression: `;`-sequenced work
that yields partway through, which is ordinary in a drawing script
(`rect(...);update();select(:all)`). Nothing in a client can fix it. Giving
the *pipe* path an opt-in continuation prompt would, since the pipe already
frames soundly -- that is a change in comterp, not here.

A held expression is never framed this way: nothing is written behind a
fragment, so `hold` is unaffected by any of the above.

An interpreter error and a `nil` are both ordinary results, returned as the
value text. MCP's `isError` is set when the session itself failed -- the
interpreter could not be started, the expression timed out, the process
exited -- or when a call is refused because making it would damage something,
which is two sections down.

## An expression may span several calls

comterp holds an unfinished expression -- a trailing operator, an open
bracket -- and completes it with whatever arrives next. That is how
multi-line entry works at the terminal, and `hold` is how a client reaches
it: hold every fragment but the last.

```
1+        :hold   -> (held)        comterp is waiting for the rest
4+4               -> 9            the two inputs are one expression
```

`hold` says what the caller meant, not what happens. comterp decides whether
a parse stays open and reports it as `> `, so a fragment that turns out to be
unfinished without `hold` stays continuable rather than being written into:

```
2*                -> (no value) [note: comterp's parse is open after '2*';
                                 send the rest in the next call, or
                                 comterp_restart to abandon it ...]
3                 -> 6
```

Nothing is ever written behind a `> `, and the reason is an asymmetry worth
stating. `> ` alone is also what `print("> ")` writes from an expression that
is still running, and no amount of waiting separates the two -- waiting is
exactly what makes a long-running expression look like a fragment. So the
open-parse reading is always taken, because the two mistakes do not cost the
same:

- Read as an open parse when the expression was merely slow: its value turns
  up with a later reply, reported as output an earlier call left behind.
  Recoverable.
- Write the marker into a parse that really was open: it lands inside the
  brackets, cannot run until they close, and the caller cannot close them
  while the call is still waiting. The session is then lost -- variables,
  funcs, drawing -- to `comterp_restart`.

One branch costs a value, the other costs the session, and nothing in band
licenses the second. A line also parses whole or not at all, so there is no
expression that writes output *and* leaves a parse open behind it. That is why
only a reply of `> ` **alone** is read as a prompt: in
`print("a\n");print("> ");42` the `> ` is output like any other, and arrives
with the value.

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

## When a call is refused, and when state is lost

Three cases where the honest answer is not a value. All three are reported
rather than smoothed over, because each one means something the caller
believes about the session is no longer true.

**The session stopped answering.** Once an expression times out, the
interpreter is probably still running it, and a reply arriving later belongs
to that expression rather than to the next one. So a timeout latches the
session and every later expression is refused, naming the reason and pointing
at `comterp_restart` -- which replaces the process, and with it the socket any
late reply would have come down.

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

## Limits

- **One expression per call, one logical line.** An embedded newline is a
  parse error. Use `;` to sequence, or `hold` to continue across calls.
- **A blocking expression blocks.** `pause()`, or a loop that never ends,
  stops the session until `COMTERP_MCP_TIMEOUT` expires, after which the
  session is refused until restarted.
- **An expression that yields to the reactor can be framed early**, and its
  remaining output then surfaces in a later reply. See *How a reply is framed,
  and what it cannot frame*.
- **The interpreter's own stdout is not part of a reply.** `shell()` writes
  through `system()`, and `print(... :out|:err)` bypasses the command socket,
  so that text goes to this server's stderr -- where a client logs it -- and
  not to the caller. `comterp listen` also writes a per-expression log there,
  which is why the two are not folded into replies.

## Listing it publicly

`REGISTRY.md` covers what publishing to the MCP registry would involve, why
no artifact fits ivtools yet, and why the easiest listing to publish -- a
hosted `remotes` URL -- is the one to avoid. See the section below for that
last reason.

## This is a local shell, on an open port

comterp has `shell(cmdstr)`, `run(... :popen)` and `socket()`. A tool that
evaluates arbitrary comterp expressions therefore runs arbitrary commands as
whoever started the server. On your own machine driving your own editor that
is exactly the point, but it is the whole story: there is no sandbox and no
allow-list here.

The command socket makes that reachable, which is the price of everything in
*Why the command socket* above. `comterp listen` binds every interface, not
just loopback:

```
comterp 27870 ... TCP *:20419 (LISTEN)
```

The server picks an unused high port and connects to `127.0.0.1`, but for as
long as it runs, anything that can reach this machine on that port gets the
same shell. Nothing in Python can narrow that -- the interpreter does the
binding, and it has no loopback-only option yet. Until it does, run this only
on a machine whose ports you are willing to treat as open, and do not attach
it to anything you would not give a shell.
