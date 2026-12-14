"""Where one reply ends and the next begins.

The command socket answers one request with one reply, but says nothing about
where a reply stops: a value's own newline is just a newline, and a statement
can print nothing at all. prompt() supplies the boundary, and every check here
is a way that boundary can be read wrongly. Each of these was a real defect
before it was a test.

The label of each check is the expression under test, as in the .comt suites,
so the log doubles as a list of the shapes a reply can take.
"""

from harness import Checker, Server


def run(backend):
    c = Checker("framing")
    srv = Server(backend)
    try:
        # A statement can complete having printed nothing: return() clears its
        # flag at the top level and writes no value and no newline. Waiting for
        # output here waits forever.
        c.check("return()", srv.ev("return()")[0], "(no value)")
        c.check("return() is not an error", srv.ev("return()")[1], False)
        c.check("1+1 after return()", srv.ev("1+1")[0], "2")

        # Silence is not a boundary either: nothing arrives until the end.
        c.check("usleep(600000);7", srv.ev("usleep(600000);7")[0], "7")

        # "> " is the continuation prompt, and also ordinary output. Printed
        # mid-expression it must not be read as a parse left open.
        c.check('print("early\\n");usleep(500000);print("> ");usleep(1000000);42',
                srv.ev('print("early\\n");usleep(500000);'
                       'print("> ");usleep(1000000);42')[0],
                "early\n> 42")
        c.check("3*4 after it", srv.ev("3*4")[0], "12")

        # update() yields to the ACE reactor, which services this very
        # connection: anything the client had put on the socket would be read
        # and evaluated nested, mid-expression, and answered out of order.
        c.check('print("x");update();print("y\\n");9',
                srv.ev('print("x");update();print("y\\n");9')[0], "xy\n9")
        c.check("99 after the yield, with nothing left over",
                srv.ev("99")[0], "99")

        # The terminal's own prompt text, printed as a value. The boundary is
        # this server's token, so these are values like any other.
        c.check('print("(comt) ")', srv.ev('print("(comt) ")')[0], "(comt) ")
        c.check('print("done (comt) ")',
                srv.ev('print("done (comt) ")')[0], "done (comt) ")

        # A fragment the caller means to continue.
        text, _ = srv.ev("1+", hold=True)
        c.check("1+ with hold", text, "(held)", False)
        c.check("... and the note names the open parse", text,
                "comterp's parse is open", False)
        text, _ = srv.ev("4+4")
        c.check("4+4 completes it", text, "9", False)
        c.check("... and the note says so", text,
                "completes the expression held by", False)

        # A fragment the caller did not mean to continue is still never written
        # into: the marker that used to go there could not run until the
        # bracket closed, and the caller could not close it mid-call.
        text, _ = srv.ev("2*")
        c.check("2* without hold", text, "comterp's parse is open", False)
        c.check("... and says how to recover", text,
                "send the rest in the next call", False)
        c.check("3 completes it", srv.ev("3")[0], "6", False)

        text, _ = srv.ev("print(", hold=True)
        c.check("print( with hold", text, "(held)", False)
        c.check("comterp_help is refused while a parse is open",
                srv.call("comterp_help", command="atan2")[0],
                "would be read as its continuation", False)
        c.check('"x") closes it', srv.ev('"x")')[0], "x", False)
    finally:
        srv.close()
    return c.report()
