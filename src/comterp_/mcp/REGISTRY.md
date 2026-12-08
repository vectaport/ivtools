# Publishing comterp to the MCP registry

Two separate questions, which are easy to conflate: what in ivtools is
already a *tool specification*, and how a server gets *listed* so clients
can find it. The first is nearly done and ivtools owns it; the second is
mechanical and ivtools does not own any of it.

Registry details below were read from the official docs, which say the
registry is in preview and may change before general availability. Check
them before acting rather than trusting this file's dates.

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
re-parse the string. Issue #682 is exactly this — `help(cmd :info)`
returning the parse as a structured attrlist, built once in C++ instead of
re-derived by each caller (`src/scripts/comlint` re-derives it today).

With #682, an MCP server can **generate** its tool surface from the running
binary instead of declaring it. That matters more than it sounds: the tool
list then describes the commands that are actually linked into *this*
binary, so `comdraw` advertises the drawing commands and `comterp` does not,
with no second list to maintain. Until then, `comterp_mcp.py` hand-declares
three tools (`comterp_eval`, `comterp_help`, `comterp_restart`) and leans on
`help()` at runtime for everything else — which works, and is the right
amount of mechanism for one eval tool, but does not scale to a per-command
surface.

## How registration actually works

The registry stores **metadata only** — it does not host or run artifacts.
A listing therefore points at something already published elsewhere, and
publishing has three parts: prove the namespace, point at an artifact,
submit the metadata.

### The namespace

Two forms, each proved a different way:

- `io.github.vectaport/comterp` — proved by GitHub auth
  (`mcp-publisher login github`). The personal namespace is granted
  automatically; an org namespace needs the Owner role, and at the time of
  writing the GitHub login path could not publish to org namespaces
  (workarounds: GitHub Actions OIDC, or a PAT).
- `com.vectaport/comterp` — reverse DNS, proved by a signing key rather
  than a plain string. Publish a TXT record at the domain apex holding
  `v=MCPv1; k=ed25519; p=<base64 public key>`, then
  `mcp-publisher login dns --domain vectaport.com --private-key <key>`.
  An HTTP variant serves the same record from
  `https://vectaport.com/.well-known/mcp-registry-auth` instead.

Since vectaport.com exists, `com.vectaport/comterp` is the better name: it
does not tie the identity of a thirty-year-old codebase to a particular
forge account.

(Key generation wants OpenSSL 3 — `openssl genpkey -algorithm Ed25519`.
macOS ships LibreSSL, where that fails.)

### The artifact

`packages[].registryType` accepts `npm`, `pypi`, `nuget`, `cargo`, `oci` and
`mcpb`. Each is verified by finding the server name inside the published
artifact — `mcpName` in `package.json` for npm, an `mcp-name: <name>` line
in the README for PyPI/NuGet/Cargo, the
`io.modelcontextprotocol.server.name` label for OCI.

**A plain script in a git repo is not one of the options.** That is the
whole obstacle for ivtools, and it is not a packaging detail — the server
is a thin pipe wrapper whose real dependency is a *built native binary*
(`comterp`, or `comdraw` for the graphical surface). Publishing the wrapper
to PyPI would list something that does not run on a machine without
ivtools, which is worse than not listing it.

So, in order of fit:

1. **`oci`** — an image with ivtools built inside it. This is the only
   option that makes the listing self-contained, because the artifact
   carries the interpreter. It also forces a decision ivtools has not had
   to make before: which backend the image runs, and whether a graphical
   one is worth the X11 surface.
2. **`mcpb`** — a bundle on a GitHub release. Honest and simple, still
   requires ivtools present. The identifier URL must contain `mcp` and
   `fileSha256` is required.
3. **`pypi`** — a wrapper that declares its real dependency in prose only.
   Lists easily, disappoints on install.

### What must not be done

A `remotes` entry — a hosted URL, no package — is the *easiest* listing to
publish, and the registry verifies only that you own the namespace, not
anything about what the URL does. It is also the one option that would be
irresponsible here. comterp has `shell(cmdstr)`, `run(... :popen)` and
`socket()`; a public comterp endpoint is a public shell. The server's
README says this already, and the registry's convenience does not change it.

### Submitting

```
brew install mcp-publisher            # or fetch the release tarball
mcp-publisher init                    # writes a server.json template
mcp-publisher validate                # check against the schema
mcp-publisher login dns --domain vectaport.com --private-key <key>
mcp-publisher publish
```

Updating is the same sequence with a bumped `version`, after the new
artifact is published.

### The metadata, as it would read

Not committed as a live `server.json`, because nothing is published yet and
a file that looks ready but is not is worse than no file:

```json
{
  "$schema": "https://static.modelcontextprotocol.io/schemas/2025-12-11/server.schema.json",
  "name": "com.vectaport/comterp",
  "title": "comterp",
  "description": "Live comterp session: evaluate expressions in an ivtools interpreter",
  "repository": {
    "url": "https://github.com/vectaport/ivtools",
    "source": "github",
    "subfolder": "src/comterp_/mcp"
  },
  "version": "0.1.0",
  "packages": [
    {
      "registryType": "oci",
      "identifier": "ghcr.io/vectaport/comterp-mcp",
      "version": "0.1.0",
      "transport": { "type": "stdio" }
    }
  ]
}
```

`description` is capped at 100 characters, which is tight enough to be worth
drafting deliberately rather than at publish time.

## What has to happen first

In dependency order, none of it registry work:

1. **Ship the server with ivtools.** It runs from the source tree today and
   is not wired into `make install`.
2. **Decide the artifact**, which means deciding whether ivtools publishes
   a container image at all. Everything else is downstream of that.
3. **Generate the tool surface** (#682). Not required to list, but it is the
   difference between listing an eval box and listing the editor's actual
   command set.

The third is the one worth wanting. The first two are packaging.
