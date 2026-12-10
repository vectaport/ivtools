# Publishing comterp to the MCP registry

Two separate questions, which are easy to conflate: what in ivtools is
already a *tool specification*, and how a server gets *listed* so clients
can find it. The first is nearly done and ivtools owns it. The second is
mechanical, ivtools owns none of it, and the registry is still in preview —
so the mechanics are not written down here, where they would read as settled
and go stale. Read them from the Model Context Protocol registry docs at
publish time; what follows is only what ivtools has to decide.

## What in ivtools is already a spec

A `docstring()` is the specification, and it is already in a notation with
structure:

```
retval=name(arg [optarg] :keyword) -- description
```

`[]` marks an optional positional, `|` separates aliases of one keyword
(`:str|:string`), `...` marks repetition, and three idioms
(`:<name>`, `:key val...`, `:keyword value`) mean "any keyword accepted".
Every one of those maps onto a JSON Schema construct, which is what an MCP
`tools/list` entry needs. `help()` is therefore the tool catalog already,
and `help(cmd)` is a per-tool signature — the registry's own vocabulary,
arrived at independently.

What is missing is only that the notation is *prose*: a consumer has to
re-parse the string. A structured form of it — the parse returned as an
attrlist, built once in C++ instead of re-derived by each caller, as
`src/scripts/comlint` re-derives it today — is filed and is the one piece of
this worth wanting.

With it, an MCP server can **generate** its tool surface from the running
binary instead of declaring it. That matters more than it sounds: the tool
list then describes the commands actually linked into *this* binary, so
`comdraw` advertises the drawing commands and `comterp` does not, with no
second list to maintain. Until then, `comterp_mcp.py` hand-declares three
tools (`comterp_eval`, `comterp_help`, `comterp_restart`) and leans on
`help()` at runtime for everything else — which works, and is the right
amount of mechanism for one eval tool, but does not scale to a per-command
surface.

## What ivtools has to decide

The registry stores **metadata only**; it neither hosts nor runs anything. A
listing points at an artifact published elsewhere, and the artifact is the
whole obstacle here.

### The namespace: `com.vectaport/comterp`

The two forms on offer are a reverse-DNS name proved by a key published in
DNS, and a `io.github.<owner>` name proved by GitHub auth. Since
vectaport.com exists, the reverse-DNS form is the better name: it does not
tie the identity of a thirty-year-old codebase to a particular forge
account.

### The artifact: nothing fits yet

Every accepted artifact kind is a *package registry* entry — npm, PyPI,
NuGet, Cargo, OCI, or an `mcpb` bundle on a release. **A plain script in a
git repo is not one of them**, and that is not a packaging detail: this
server is a thin socket wrapper whose real dependency is a *built native
binary* that can listen (`comterp`, or `comdraw` for the graphical surface).
Publishing the wrapper to PyPI would list something that does not run on a
machine without ivtools, which is worse than not listing it.

In order of fit:

1. **OCI image** — ivtools built inside it. The only option that makes the
   listing self-contained, because the artifact carries the interpreter. It
   also forces a decision ivtools has not had to make before: which backend
   the image runs, and whether a graphical one is worth the X11 surface.
2. **`mcpb` bundle** on a GitHub release — honest and simple, still requires
   ivtools present.
3. **PyPI** — a wrapper that declares its real dependency in prose only.
   Lists easily, disappoints on install.

### What must not be done

A `remotes` entry — a hosted URL, no package — is the *easiest* listing to
publish, and the registry verifies only namespace ownership, not anything
about what the URL does. It is also the one option that would be
irresponsible here. comterp has `shell(cmdstr)`, `run(... :popen)` and
`socket()`; a public comterp endpoint is a public shell. The server's README
says this already, and the registry's convenience does not change it.

## What has to happen first

In dependency order, none of it registry work:

1. **Ship the server with ivtools.** It runs from the source tree today and
   is not wired into `make install`.
2. **Decide the artifact**, which means deciding whether ivtools publishes a
   container image at all. Everything else is downstream of that.
3. **Generate the tool surface** from the structured docstrings. Not required
   to list, but it is the difference between listing an eval box and listing
   the editor's actual command set.

The third is the one worth wanting. The first two are packaging.
