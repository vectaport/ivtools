# Testing comterp_mcp

End-to-end tests for `../comterp_mcp.py`: a real server process, driven as an
MCP client drives it, against a real interpreter on a real command socket.
Nothing here is mocked, because nothing interesting here is in the Python --
it is in what comterp puts on the socket and when.

Written in Python rather than ComTerp, unlike the three suites in
`AGENTS.md`, for the reason the shell tests in `src/comterp_/tests/` are
written in shell: the thing under test is a client of comterp, so a test has
to stand outside it. `src/comterp_/tests/prompt.comt` covers the part a
script running *inside* the interpreter can see.

## Running it

```sh
cd src/comterp_/mcp/tests
python3 run_all.py                      # drive comterp
python3 run_all.py comdraw              # drive comdraw -- needs a display
```

Needs `comterp` (or `comdraw`) on `PATH`, built with ACE, and python3. No
display for the `comterp` backend; the `comdraw` backend wants one, so run it
under `xvfb-run -a` as CI does, and see `AGENTS.md` for the macOS wrapper.

Output follows the `.comt` suites -- `pass: <name>` or `FAIL: <name>` per
module, `run_all: true` on a full pass -- so one CI check serves both.

Exit codes: 0 all passed, 1 something failed, **2 the suite could not run**.
Two is kept distinct because the usual cause is not a defect: an interpreter
that predates `prompt()` cannot frame a reply at all, and the suite says so
instead of reporting 20 failures.

### Pointing it at a build

The interpreter on `PATH` is usually the *installed* one, which on a dev box
is older than the tree -- so a suite run after a change to `prompt()` tests
the change only if it is pointed at the build:

```sh
IVTOOLS_COMTERP=$PWD/src/comterp_/DARWIN/a.out \
IVTOOLS_DYLD=$PWD/src/ComTerp/DARWIN:$PWD/src/ComUtil/DARWIN:... \
  python3 src/comterp_/mcp/tests/run_all.py
```

`IVTOOLS_DYLD` exists because macOS strips `DYLD_*` from the environment when
it execs a SIP-protected `python3`: exporting `DYLD_LIBRARY_PATH` has no
effect on anything this suite spawns, so the harness carries the value under a
name of its own and restores it for the child. The interpreter behind the MCP
server is two execs away -- through `python3` -- so `comterp_mcp.py` restores
it from the same variable at its own launch. On Linux `LD_LIBRARY_PATH` needs
no such help and is simply inherited.

`IVTOOLS_MCP_TEST_PORT` (default 21830) moves the two ports the socket
modules bind, for a machine where those are taken or a second run in parallel.

`COMTERP_MCP_CMD` overrides the spawn command outright, as it does for the
server itself. The socket modules open their own interpreters rather than
going through the server, so they would otherwise drive a different build from
the MCP modules in the same run: with `IVTOOLS_COMTERP` unset, the harness
takes the binary from the front of `COMTERP_MCP_CMD`, leaving one override to
point every check at one build. `IVTOOLS_COMTERP` wins where both are set.

Quote a path containing spaces, in either variable: both are read with
`shlex.split()`, and the command the socket modules spawn is built as an
argument list so the path stays one word.

## The modules

| Module | What it covers |
|---|---|
| `protocol.py` | the JSON-RPC envelope: `initialize`, `tools/list`, `ping`, and the error codes a malformed or unknown request earns |
| `session.py` | one interpreter across calls, values and parse errors coming back as text, and what a client is told when the session dies and is replaced |
| `framing.py` | where a reply ends: a statement that prints nothing, output that looks like a prompt, a reactor yield mid-expression, and an expression spanning calls |
| `prompt_socket.py` | `prompt()` itself on a raw socket, with no MCP in the way: the default, per-connection flag and text, slice-aware text, `lineno` interaction, and a nested run leaving the outer connection's prompt alone |

`framing.py` is the one to read first. Every check in it was a defect before
it was a test, and they are all the same defect: a client inferring a reply
boundary that the transport does not actually mark.

## Adding a check

Conventions, in the spirit of `src/comterp_/tests/TESTING.md`:

- **The label is the expression under test**, not a description of it, so the
  log reads as a list of behaviors. `c.check("return()", ...)`, not
  `c.check("silent statement", ...)`.
- Accumulate through the module's `Checker`; it reports once at the end, the
  way a `.comt` script accumulates `ok`.
- Register a new module in `run_all.py`'s `MODULES`, or in `COMTERP_ONLY` if
  it cannot run against a graphical backend.
- A check that reads raw socket bytes uses `exchange()` or `drain()` from
  `harness.py`, which read for an interval rather than up to a boundary. A
  test for where a reply ends must not frame on where a reply ends.

## What differs by backend, and why that is not a flake

`update()` yields to the ACE reactor. Under `comterp` that dispatches a
waiting connection immediately, nested inside the expression that yielded;
`comdraw` has an event loop of its own around the same reactor and reaches
the waiting connection after the expression instead. Both orders are correct
and the suite asserts the invariant that holds either way -- the other run
leaves this connection's prompt as it found it -- then asserts the timing
separately per backend. A check that assumed one order would fail on the
other backend for no reason, which is the shape a flake takes here.
