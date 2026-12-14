#!/usr/bin/env python3
"""Run every comterp_mcp test module; exit 0 on a full pass, 1 on any failure.

    python3 run_all.py              # drive comterp
    python3 run_all.py comdraw      # drive comdraw, under xvfb-run on CI

Output follows the .comt suites: "pass: <name>" or "FAIL: <name>" per module,
then "run_all: true" on a full pass, so the same CI check works for both.

An interpreter that predates prompt() is reported apart from a test failure --
exit 2 -- because it means the binary found on PATH is older than the tree,
not that anything is broken. TESTING.md says how to point this at a build.
"""

import sys

import framing
import harness
import prompt_socket
import protocol
import session

# prompt_socket's console module needs a tty of its own and is comterp-only:
# comdraw is driven with -stdin_off, having no console to set a prompt on.
MODULES = [
    ("protocol", protocol.run),
    ("session", session.run),
    ("framing", framing.run),
    ("prompt_socket", prompt_socket.run),
]
COMTERP_ONLY = [("prompt_console", prompt_socket.run_console)]


def main(argv):
    backend = argv[1] if len(argv) > 1 else "comterp"
    if backend not in harness.BACKENDS:
        sys.stderr.write("run_all.py: unknown backend %r (want one of %s)\n"
                         % (backend, ", ".join(sorted(harness.BACKENDS))))
        return 2

    why = harness.usable(backend)
    if why:
        print("run_all: cannot run -- %s" % why)
        return 2

    modules = MODULES + (COMTERP_ONLY if backend == "comterp" else [])
    failed = []
    for name, fn in modules:
        print("--- %s (%s)" % (name, backend))
        try:
            good = fn(backend)
        except Exception as exc:
            print("%s: FAIL (raised %s: %s)" % (name, type(exc).__name__, exc))
            good = False
        if good:
            print("pass: %s" % name)
        else:
            print("FAIL: %s" % name)
            failed.append(name)

    if failed:
        print("\nrun_all: false (%s)" % ", ".join(failed))
        return 1
    print("\nrun_all: true")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
