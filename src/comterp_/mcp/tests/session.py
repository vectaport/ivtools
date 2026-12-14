"""The session is live, and its loss is reported rather than hidden.

One interpreter lasts across calls, so a variable set by one call is there for
the next. When that interpreter dies -- exit(), a crash, a closed editor -- the
next call runs in a fresh one, and saying so is the whole point: a client that
is told nothing would read the new session's answers as the old session's.
"""

from harness import Checker, Server


def run(backend):
    c = Checker("session")
    srv = Server(backend)
    try:
        c.check("a=5", srv.ev("a=5")[0], "5")
        c.check("a+1, in the next call", srv.ev("a+1")[0], "6")
        c.check("a list comes back as a list", srv.ev("{1,2,3}")[0], "{1,2,3}")
        c.check("postfix(a,b c,d)", srv.ev("postfix(a,b c,d)")[0],
                '"a b tuple[2|0|1] c d tuple[2|0|1]"')
        c.check("nosuch(3) is nil, not an error", srv.ev("nosuch(3)")[0], "nil")
        c.check("a parse error is returned as text",
                srv.ev("(4 :x 7 8)")[0], "Unexpected literal constant", False)
        c.check("a for loop's output",
                srv.ev('for(i=0 i<3 i=i+1 print("%d\\n" i))')[0],
                "0\n1\n2", False)

        c.check("comterp_help(atan2)",
                srv.call("comterp_help", command="atan2")[0],
                "dbl=atan2(y x)", False)
        c.check("comterp_help with no command lists many",
                len(srv.call("comterp_help")[0]) > 1500, True)

        # death and recovery
        c.check("exit() is reported as an error", srv.ev("exit()")[1], True)
        text, _ = srv.ev("b=7")
        c.check("the next call runs anyway", text, "7", False)
        c.check("... and says the state was lost", text, "fresh session", False)

        c.check("comterp_restart", srv.call("comterp_restart")[0],
                "comterp session restarted")
        c.check("it works afterwards", srv.ev("1+1")[0], "2")
        c.check("and really discarded the state", srv.ev("b")[0], "nil")
    finally:
        srv.close()
    return c.report()
