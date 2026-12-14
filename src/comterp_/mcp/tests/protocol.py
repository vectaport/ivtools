"""MCP protocol conformance: the JSON-RPC envelope, not the interpreter.

A client that cannot parse a malformed reply, or that gets a crash where it
expected an error object, has no way to recover -- so the error paths matter as
much as the happy one. Codes are JSON-RPC 2.0's own.
"""

from harness import Checker, Server


def run(backend):
    c = Checker("protocol")
    srv = Server(backend)
    try:
        r = srv.rpc("initialize", {"protocolVersion": "2025-06-18"})
        c.check("initialize names the server",
                r["result"]["serverInfo"]["name"], "comterp")
        r = srv.rpc("tools/list")
        c.check("tools/list", [t["name"] for t in r["result"]["tools"]],
                ["comterp_eval", "comterp_help", "comterp_restart"])
        c.check("every tool has a description",
                all(t.get("description") for t in r["result"]["tools"]), True)
        c.check("ping", srv.rpc("ping")["result"], {})

        c.check("not JSON at all -> -32700",
                srv.rpc(None, raw="not json at all")["error"]["code"], -32700)
        c.check("JSON that is not an object -> -32600",
                srv.rpc(None, raw="[1,2,3]")["error"]["code"], -32600)
        c.check("unknown method -> -32601",
                srv.rpc("no/such/method")["error"]["code"], -32601)

        # A tool that fails is not a protocol error: the call succeeded and the
        # result carries isError, which is what lets a client show the text.
        c.check("unknown tool -> isError, not an error object",
                srv.call("nope")[1], True)
        c.check("empty expression -> isError", srv.ev("")[1], True)
        c.check("the session still works after all that",
                srv.ev("1+1")[0], "2")
    finally:
        srv.close()
    return c.report()
