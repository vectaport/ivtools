# ComTerp Test Suite — Coverage Strategy

## Overview

Each `.comt` test script covers a defined set of ComTerp functions.
Coverage is measured against the semantically valid combinatorial space
for each function — arities, keyword combinations, value classes, and
compositional pairings. Numbers are intentionally humbling; the goal is
honest tracking, not bragging. One good test per slot, not ten redundant ones.

## Coverage Taxonomy

For each function under test, the testable slots are:

### 1. Existence
The function is registered and callable without error.

### 2. Fixed argument arities
For a function with N fixed args where some are optional, there is one
slot per valid arity. Example: for type(val [ ...]) there is a 1-arity,
or a 2-arity, or n-arity.

### 3. Keyword absent (baseline)
One slot per keyword: a test that exercises the function *without* the
keyword, showing the default behavior.

### 4. Keyword present
One slot per keyword: a test that exercises the function *with* the
keyword, showing it does the thing the keyword suggests.

### 5. Keyword with value
For keywords that take a value (`:keyword value`), one additional slot:
a test supplying the value and verifying it is used as expected.

### 6. Return type
At least one test asserting the correct type of the return value.

### 7. Return value
At least one test asserting the correct value for known inputs.

### 8. Round-trips
Any pair (or triple) of functions that are semantic inverses of each
other gets one round-trip slot. Examples: `split`/`join`,
`export`/`import`, `print(:str)`/`run(:str)`. Round-trips are
identified by semantic analysis of help strings, not mechanically.

### 9. Compositional pairings
For each ordered pair of functions A and B in the script's scope, if
the return type of A is compatible with an input type of B, there is
one slot for A→B. The test plugs the return value of A directly into B
as an argument, verifying the composition works as expected.

Only semantically meaningful pairings are counted — type-compatible
but contrived combinations are excluded with a note. Round-trips
(slot 8) are a special case of A→B→A and are not double-counted here.

For N functions in a script there are at most N*(N-1) directional
pairings, filtered to those where the output type of A is compatible
with an input type of B.

## Scoring

### Combinatorial Space

The theoretical worst-case test space for a function is the product of
all valid argument arities, keyword presence/absence states, keyword
values, and argument type combinations. For a function with N keywords
this grows as 2^N before any value or type axes are added.

In practice most of this space is semantically invalid — combinations
that either can never occur (mutually exclusive keywords), produce
trivially identical behavior (`:reverse` on a single-element result),
or require inputs that don't exist (`:keep` without a delimiter in
char mode of split()). These are excluded from the denominator and
documented with a `!` prefix in the `missing:` header line.

A combination is considered **semantically valid** if there exists at
least one input for which both (or all) of the combined options
independently affect the output. Any combination that fails this test
is excluded with a `!` annotation.

After semantic filtering the combinatorial space is still large — a
function with 4 independent keywords has up to 16 valid combinations
in slot 10 alone, before arities or value axes are considered. Coverage
numbers are intentionally humbling. The goal is not 100% but honest
tracking of progress through a space that can never be fully exhausted.

### Coverage Formula

    coverage = covered_slots / total_valid_slots

Where `total_valid_slots` is the count of semantically valid slot
instances after `!` exclusions. Partial credit (marked `~`) is given
when a slot is implicitly exercised as a side effect of another test
but never explicitly asserted. Partials count as 0 in the score.

### Slot Priority

Slots are numbered in priority order. A script that covers slots 1-7
for all its functions is more useful than one that covers slot 10 for
one function and nothing else. The coverage number reflects breadth
across all slots, not depth in any one slot.

### 10. Keyword compatibility groups
For each function, test combinations of keywords that can be used
together. One slot per valid combination. Mutually exclusive keywords
are excluded with a `!` annotation.

### 11. Argument value stress
For each fixed argument and keyword value, exercise boundary value
classes: absent, default, zero, neg, pos, bool-t, bool-f, nil,
wrong-type, fake-key. One slot per value class per argument position.

### 12. Random sampling
Run the function with randomly sampled argument combinations. Uses a
random seed printed at the start of the run so failures are
reproducible — if a test fails, rerun with `srand(seed)` to reproduce.
The seed comes from `time(:ms)`, so it genuinely differs from run to run;
a seed of day granularity would have a whole day of runs sampling the
same values, which defeats the point of sampling at all.
Random tests assert no crash and known return type, not specific values.
Random tests contribute to coverage when they exercise combinations not
covered by slots 1-11.

## Coverage Header Format

Each test script (except `run_all.comt` and sub-scripts) carries a
three-item coverage summary in its header:

    // coverage: N/T (P%)
    // funcs: func1 func2 func3 ...
    // missing: func(slot) func(slot) ...

Where:
- `N` = covered slots, `T` = total slots, `P` = percentage
- `funcs` lists every function under test in this script
- `missing` lists uncovered slots in `func(slot)` notation

Partials are listed in `missing` with a `~` prefix, e.g. `~index(:last-absent)`.

Pairing slots use arrow notation in missing, e.g. `join->index`.

## Scripting Conventions

These conventions apply to all `.comt` test scripts:

- Use `print()` not `printf()` — comterp/comdraw scripts use `print()` exclusively
- Fixed arguments always come before keyword arguments:
  `print("fmt" val :str)` — correct
  `print(:str "fmt" val)` — wrong
- Single-char delimiters use single quotes: `split("a;b;c" :tokstr ';')`
- Char literals use single quotes: `'a'`, format with `%c`
- Each test accumulates into `ok`: `ok=ok&&(result==expected)`
- Deferred/broken tests are commented out with `/* */` and a note referencing the issue number
- Scripts return `ok` as the last expression for use by `run_all.comt`
- Sub-scripts (e.g. `return_sub1.comt`) are not subject to coverage measurement

### Test label convention

The print label for each test should show the actual ComTerp expression
being tested, not just a prose description. This makes the test output
self-documenting — reading the log is another way to learn the language:

```
// good -- shows the expression
print("14 list((2..4)*5) (expect {10,15,20}): %v\n" result)

// avoid -- prose description only
print("14 scaled ramp multiply (expect {10,15,20}): %v\n" result)
```

For multi-line expressions, show the key expression and summarize the
setup in the comment above:

```
// s=$$(1,2,3,4,5)
print("10 sum via while/next($$(1..5)) (expect 15): %v\n" total)
```

### Side effects across calls: use a list, not a captured scalar

A `func()` body's free variables are captured *by value* at declaration
time (see `LANGUAGE.md`'s *Closures* section) — a read-before-write name
like the `hits` in `func(hits=hits+1  hits+10)` resolves to a private,
per-call local, not the outer `hits`. Asserting on the outer variable
after calling the func silently checks the wrong thing — it never
changes, call the func as many times as you like:

```
// wrong -- hits is captured by value, this outer copy never moves
hits=0
f=func(hits=hits+1  99)
r=f()
ok=ok&&(hits==1)             // always fails: outer hits is still 0
```

A list sidesteps this: its *binding* is captured the same way, but a
list is a reference type, so appending to it inside the body mutates the
same underlying object the outer variable points at:

```
// right -- hits is a list; the append is visible outside the call
hits=list()
f=func(hits,1  99)
r=f()
ok=ok&&(size(hits)==1)       // passes
```

This is the same idiom `multibody.comt`'s orphan-stream tests use
(`drained,$$xs` as one of a `for()`/`while()`/`func()` body's own
*non-final* positions, where it autostreams) for an unrelated reason —
it turns out to double as the fix for capture-by-value hiding a func()
test's own side effects. It has to be a non-final body or the very last
statement of the script, though — `;` never autostreams its own
discarded left side (see `LANGUAGE.md`'s *Auto-draining an orphaned
result*), so `drained,$$xs; size(drained)` still reads back `0`: nothing
ever pulled `$$xs`.

### Asserting on stderr output: capture a subprocess

A `.comt` script can't inspect its own process's stderr — a warning
written via `fprintf(stderr, ...)` inside a C++ command has nowhere to
land that `errmsg()` (which reads the *interpreter's* error state, not
raw stderr text) can see. To assert on it, spawn a real subprocess and
read its combined output back as a stream:

```
out=*$$open("comterp \"<script that prints on stderr>\" 2>&1 | tr \"\\n\" \" \"" :pipe)
warned=index(out "expected substring" :substr)
```

`2>&1` merges stderr into stdout inside the subprocess so both are
visible on the pipe; `tr "\n" " "` squashes the output to one line so
`*$$open(:pipe)`'s single read captures everything at once. (The more
obvious-looking `next()`-in-a-`while()`-loop idiom for reading a
multi-line pipe misbehaves on stream-tagged strings once concatenated
across iterations, unrelated to this fix; `*$$open(:pipe)`'s single
already-flattened read is the idiom that reliably works.) The inner
`comterp` script's own double quotes need escaping as `\"` since the
whole thing is itself a ComTerp string literal.

See `multibody.comt`'s tests for `for()`/`while()`'s retired `:body`
keyword for a complete example asserting a deprecation warning this way.

### Rules for LLM-assisted authoring

When an LLM generates or edits a `.comt` test script, it must follow
these five rules without exception. They are mechanical checklist items,
not stylistic suggestions — violating any one of them produces a broken
or misleading test file:

1. **Update the test number in the version header and coverage comment.**
   Every new test increments the count in `// coverage: N tests of ...`
   and in `print("scriptname.comt version N\n")` if the version bumps.
   Do not leave a stale count.

2. **Move the final summary line to the very end.**
   The `print("scriptname: %v\n" ok)` / `ok` footer must always be the
   last two lines of the file. When appending new tests, remove the old
   footer before appending, then re-add it after the new tests.

3. **Update the coverage stats in the header.**
   The `// coverage:`, `// funcs:`, and `// missing:` header lines must
   reflect the new test count and any new functions exercised. If a
   previously-missing slot is now covered, remove it from `// missing:`.

4. **Embed the original ComTerp expression in the print label.**
   The `print()` call for each test must show the actual expression being
   tested as the first element of the label string, not just prose.
   Followed by descriptive text if needed. This makes the test log
   self-documenting. See the **Test label convention** section above for
   examples.

5. **Never edit deliberately malformed text into valid syntax.**
   Some tests feed the parser DELIBERATELY MALFORMED expressions — the
   malformed text is the test fixture, and the error it raises (retrieved
   via `errmsg()`) is the behavior under test. A bare `(4 :x 7 8)` on its
   own line is not a typo to clean up — it is illegal because the bare 8
   is a second positional after the keyword's value (`:x` takes 7, and
   nothing may follow it bare); "fixing" it silently disables the test.
   These sites are marked with an
   `// intentional error: ... -- do not remove or make valid`
   comment naming the malformation and print an
   `(next error is INTENTIONAL ...)` banner just before the error fires,
   so the run log distinguishes them from real failures. If a language
   change legalizes a malformed form (this has happened: `(4 :x 7)`,
   value *before* a keyword, errored for years until stream literals made
   it legal), do not delete the test — replace the fixture with a form
   that still errors, or rewrite the test to pin the new behavior, and
   say which in the comment. When triggering an intentional error in a
   new test, add both the comment and the banner.

## Adding Coverage

To improve coverage on an existing script:

1. Open the script and read the `// missing:` line
2. Find the relevant slot in this document's taxonomy
3. Add a numbered test following the existing style
4. Update the `// coverage:` and `// missing:` header lines

To add a new test script:

1. Identify the functions to cover
2. Run `help(funcname)` inside comterp to see the signature
3. Enumerate slots from the taxonomy above
4. Write tests, add the coverage header, add the script to `run_all.comt`

## Running the Suite

Run it with this directory as the working directory:

```bash
cd src/comterp_/tests && comterp run run_all.comt
```

The `run()` chain in `run_all.comt` is script-relative -- `RunFunc`
prepends the enclosing script's own directory to a `./` path -- so every
script here is found whatever the cwd. Four reach *fixtures* outside
`run()`, through the working directory, and those are the cwd-sensitive
ones:

- `info-obj.comt:265` -- `open("./info-obj.comt" "r")`
- `more.comt:76` -- `open("./more.comt")`
- `runfile.comt:99` -- a subprocess `comterp run ./runfile_sub_bare_stream.comt`
- `comvalref.comt:28` -- a subprocess `cat ./comvalref_sub.comt | comterp`

Run from the repo root and those find nothing; the assertions built on
the resulting nil fail as ordinary comparisons, and nothing reports the
misinvocation, so the suite reads as broken rather than misused. On macOS
`comvalref` is already red for the platform reason below, so only
`info-obj`, `more` and `runfile` visibly change -- on Linux it is all
four. `comlint_kw_wildcard.comt:26` also probes `../../scripts/comlint`
against the cwd, but falls back by design when it is not found.

## Platform-Conditional Failures

Two scripts pass under CI's Ubuntu/`xvfb` environment and can fail on macOS
for reasons unrelated to the behavior they test. Neither is an
intentional failure -- those are deliberate, marked in the script, and
announced in the log with an INTENTIONAL banner (rule 5 above). These
are simply red here and green there, so a developer on a Mac needs to
know which failures to discount:

- **comlint_kw_wildcard.comt** shells out to `xvfb-run -a`, which
  XQuartz does not install (it ships `Xvfb` without the `xvfb-run`
  wrapper). It passes with this tree's own wrapper, `src/scripts/xvfb-run`,
  on `PATH`, and fails without it. The script's own header explains why it
  insists on a fresh display instead of the ambient one.
- **comvalref.comt** asserts exact `strref()` deltas read back from a
  spawned comterp. The subprocess itself runs correctly -- it emits its
  `RESULT` line either way -- but several deltas differ from the Linux
  readings, so those comparisons fail. Per the script's header, the
  readings are exact only at true top level; whatever margin that
  exactness depends on lands differently on this platform.

CI (`.github/workflows/ci.yml`) is the reference run: when it is unclear
whether a local failure is real, check whether master is green there.

## Current Coverage Summary

Every script `run_all.comt` runs, in the order it runs them. Three states:

- **declared** -- the script carries a `// coverage: N/T (P%)` header and this
  table repeats it. The header is the source of truth; this table follows it.
- **table-only** -- a number recorded here that the script itself does not
  declare. Unverifiable until the script gets a header, and marked with a dagger.
- **untracked** (`—`) -- no coverage header anywhere. The script runs and asserts,
  it has simply never been scored against the slot taxonomy.

18 of 58 scripts declare coverage (four more are scored table-only, marked
with a dagger). The rest are real tests with no coverage number,
not gaps in testing -- do not read `—` as untested.

| script | funcs | covered | total |  %  |
|--------|-------|---------|-------|-----|
| hello.comt                | —                                                     |       — |     — |    — |
| return.comt               | return func if for while run                          |      34 |    50 |  68% |
| stream.comt               | $$ $ ,, next each size .. **                          |      47 |    50 |  94% |
| string.comt               | index substr split join eq size print(+:str) +        |      78 |    97 |  80% |
| global.comt               | global                                                |      17 |    18 |  94% |
| local.comt                | local                                                 |      14 |    15 |  93% |
| temp.comt                 | temp                                                  |      15 |    16 |  94% |
| assignops.comt            | mod_assign mpy_assign add_assign sub_assign div_assi… |      33 |    53 |  62% |
| attrlist.comt             | dot list(:attr) attrlist at size attrname attrval + - |      64 |    76 |  84% |
| listat.comt               | at  list  size                                        |       — |     — |    — |
| stackkey.comt             | at  list                                              |       — |     — |    — |
| colonlist.comt            | colonlist at size                                     |       — |     — |    — |
| string_cap.comt           | string strcap size at @ char isslice symid symvar     |       — |     — |    — |
| colonslice.comt           | colonlist at size print eq split string strcap + index gt lt ge le isslice islist char |       — |     — |    — |
| append.comt               | append string strcap size symid symvar global print at char |       — |     — |    — |
| print.comt                | print                                                 |      24 |    35 |  69% |
| parser.comt               | attrlist(:literal) errmsg postfix class type          |      29 |    39 |  74% |
| symbol.comt               | ` symadd symid symbol symstr symval symvar strref     |      36 |    42 |  86% |
| char.comt                 | char-constant ('x', '\xNN')  print(:str)  ==          |       — |     — |    — |
| help.comt                 | help() help(:posteval) help(:top) help("op")          |      13 |    13 | 100% |
| stream-literal.comt       | postfix() errmsg() index() next() list() each() size… |       — |     — |    — |
| stream-info.comt          | —                                                     |       — |     — |    — |
| stream-argcnt.comt        | —                                                     |       — |     — |    — |
| matrixmult.comt           | sum() list() at() func() for() print() check_fail()   |       — |     — |    — |
| deeptest.comt             | list attrlist at size attrname attrval + - . for whi… |       — |     — |    — |
| bigbuf.comt               | + sum                                                 |       — |     — |    — |
| funcarg.comt †              | func arg narg (positional args, keyword-as-variable,… |      18 |    26 |  69% |
| funcclosure.comt †          | func local global (declaration-time capture)          |      13 |    21 |  62% |
| posteval.comt †             | func arg if (`:posteval` keyword)                     |      21 |    28 |  75% |
| funcstream.comt           | func arg narg if while list local print               |       — |     — |    — |
| multibody.comt            | for while func                                        |      30 |    33 |  91% |
| nilcompare.comt           | func arg while list print                             |       — |     — |    — |
| random.comt               | split index substr join eq size print + global while… |       — |     — |    — |
| stringstream.comt         | stream $$ feed chunk next list size at print          |       — |     — |    — |
| time.comt                 | time int srand help index                             |       — |     — |    — |
| numstring.comt            | int long float double print                           |       — |     — |    — |
| intliteral.comt           | print type                                            |       — |     — |    — |
| keyword_lineend.comt      | func arg run help print list                          |       — |     — |    — |
| keyword_trailing_semi.comt| if postfix index max errmsg print                     |       — |     — |    — |
| funchelp.comt †             | help func arg narg local global (`help(f)` on a bare… |      19 |    24 |  79% |
| updown.comt               | shell()  socket()  remote()  remote(:nowait)  close(… |       — |     — |    — |
| spread.comt               | spread stream print echo attrlist func narg list      |       — |     — |    — |
| replay.comt               | %% replay optable(:insert) optable(:delete) postfix … |       — |     — |    — |
| feed.comt                 | feed                                                  |      18 |    22 |  82% |
| chunk.comt                | chunk feed list sum xpose istype print                |       — |     — |    — |
| istype.comt               | istype isclass iscomm isfunc                          |      27 |    32 |  84% |
| runfile.comt              | —                                                     |       — |     — |    — |
| filter.comt               | —                                                     |       — |     — |    — |
| optable.comt              | —                                                     |       — |     — |    — |
| starnext.comt             | * (unary next) * (binary mpy) optable(:table) optabl… |       — |     — |    — |
| symboldrain.comt          | —                                                     |       — |     — |    — |
| seqorder.comt             | func run                                              |       — |     — |    — |
| bracket-brace-parity.comt | —                                                     |       — |     — |    — |
| atop.comt                 | @ (at) at() attrname attrval postfix                  |       — |     — |    — |
| wrapper.comt              | —                                                     |       — |     — |    — |
| classreg.comt             | class size at lt func for                             |      11 |    14 |  79% |
| classblank.comt           | class blank empty type                                |      10 |    12 |  83% |
| typeall.comt              | type size at blank                                    |      12 |    15 |  80% |

† recorded here but not declared by the script itself.

`random.comt` and `time.comt` are the two most recent additions to the runner.
`random.comt` spent a long stretch in the directory listed at 100% and invoked
by nothing, so its slot-12 sampling never executed in the suite or in CI; it is
wired in now, alongside the seeding fix it depended on. Neither declares a
coverage number yet, so both read `—` here.

### Planned coverage (ivtools-2.2)

| script        | funcs                                                                         | notes                                                      |
|---------------|-------------------------------------------------------------------------------|------------------------------------------------------------|
| parser.comt   | attrlist(:literal) parse error lock-in via errmsg()                           | add errmsg() assertions for bare-value-after-keyword cases |
| return.comt   | func() empty parens, func() positional varargs, arg(`sym) keyword lookup      |

### Planned coverage (ivtools-3.0)

| script      | funcs                                                                                                          | notes         |
|-------------|----------------------------------------------------------------------------------------------------------------|---------------|
| stream.comt | stream literal `(0 1 2 3)`, mixed `(0 :flag 1 :color red)`, keyword element detection via class()/attrname()/attrval() | unscored      |

## The Self-Hosted Test Suite

The ComTerp test suite is written in ComTerp. This is not just a
convenience — it is the same bootstrap insight that underlies a C
compiler compiling itself, or yacc processing its own grammar. You
cannot use the test harness to test the test harness until the test
harness works well enough to run. The scaffolding (`testlib.comt`,
`run_all.comt`, `ok=ok&&(...)`, `check_fail()`) had to be bootstrapped
from a working-enough ComTerp before it could test ComTerp.

The payoff is that the test suite is also the most honest documentation
of what the language actually does. Any discrepancy between prose docs
and tests, the tests win — they run. And because the tests are written
in ComTerp, reading them teaches ComTerp in a way no external test
framework could. The test suite is also the tutorial.

Most languages never achieve this. Their test suites are written in
some other language, which means there is always a translation layer
between "what the tests say" and "what the language means." ComTerp
tests mean exactly what they say, in the language they are testing.
