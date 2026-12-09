# Grouping: whitespace, newlines, commas, colons, delimiters

How a line of comterp becomes arguments, lists, streams and keywords. There
are two separators, one marker, three delimiter pairs, and one rule about
where a group sits. `postfix(expr)` prints the compiled form and settles any
question here without argument; `src/comterp_/examples/grouping.comt`
demonstrates every line below.

## The separators

**Whitespace is not an operator.** It compiles to nothing at all — it ends
one expression and begins the next. That is what "binds loosest" means here:
there is no operator to bind.

**A comma is an operator** (`tuple`, left-associative) and fuses its operands
into one value.

```
postfix(1 2)      ->  "1 2"                      two expressions
postfix(1,2)      ->  "1 2 tuple[2|0|1]"         one value
postfix(1,2,3,4)  ->  one 4-element list
postfix(1,2 3,4)  ->  two values, {1,2} and {3,4}
```

**Arithmetic and comparison** bind tighter than the comma, so the operator
runs first and the comma collects the result: `1+2,3` is `{3,3}`, `1,2+3` is
`{1,5}`.

Assignment and `;` go the other way — both bind *looser* than the comma, which
is what makes a comma-built list assignable without parens:

```
postfix(x=1,2)    ->  "x 1 2 tuple[2|0|1] assign[2|0|1]*"
```

The tuple runs first and the assignment takes the finished list, so `x` is
`{1,2}` and not `1`. `;` (`seq`) is looser still, binding after the
assignments on either side of it.

## Where a group sits decides what it is

Directly inside a command's parens, a whitespace-separated group is the
**argument list**. Anywhere else, the same group is a **stream**:
`x=(1 2)` assigns a `StreamType`, and `list(x)` drains it to `{1,2}`.

So `f(a,b c,d)` and `f((a,b) (c,d))` compile to the same token sequence — the
extra parens buy nothing.

What a stray space costs depends on where the group lands. **An argument a
command does not want is simply ignored**, silently:

```
size(1,2 3,4)     ->  {2}        the first list's size; the second is dropped
```

In a value position the group becomes a stream instead, and a **stream**
argument is what overdrives a command — it runs once per element, and the
call's value is a stream of the results:

```
postfix(print("%v " (1,2 3,4)))
  ->  "\"%v \" 1 2 tuple[2|0|1] 3 4 tuple[2|0|1] stream[2|0|1]* print[2|0|1]"
```

`print` receives **two** arguments there, not three: the format, and one
stream of two lists. `%v` of a stream drains it, so `print` runs twice and
the value of the call is a two-element stream. Neither case raises an error,
which is why `postfix()` is worth consulting when an arity surprises you.

## Newlines

A newline inside an expression that cannot be finished yet is **whitespace**.
The expression is held open and the next line joins it, which is how
multi-line entry works at a terminal — where the hold shows as a `> ` prompt.
On a pipe the prompts are switched off (`comterp_/main.c` calls
`disable_prompt()` for a regular file or FIFO), so the join is silent.

Where a line breaks therefore decides the arity, exactly as a space does.
Break after an operator, or on either side of a comma; break between two
operands and you have asked for another argument.

Inside a quoted string the rule inverts: a string does not span lines on its
own, and a trailing `\` is what joins them, adding no newline.

## Colons

`:name value` passes the value as a keyword rather than a positional. The
compiled arity shows which — `size(1 :a 2)` gives `size[2|1|1]`, one
positional and one keyword. A colon with nothing after it is a valueless
keyword, which is the bare-flag idiom. A keyword's value is taken after the
comma has done its work, so a comma-list goes over whole as one value.

One more paren promotes the keywords out of keyword position: `size((:a 1))`
compiles an `attrlist` and passes it as an ordinary positional. That
promoted group is a first-class object with named fields (`al.a`).

## The delimiters only matter when the group is empty

Non-empty, `( )`, `[ ]` and `{ }` are interchangeable; the *contents* decide.
Commas build a `ListType`, whitespace builds a `StreamType`, in any of the
three. Empty, there is nothing inside to decide, so the delimiter picks — and
that is the reason all three pairs exist:

```
postfix([])  ->  stream[0|0|20]
postfix({})  ->  list[0|0|22]
postfix(())  ->  attrlist[0|0|18]
```

## Asking rather than reasoning

`postfix(expr)` shows the parse, `help(cmd)` the signature, `istype(var :sym)`
the type of what you are holding — the last one reports on its argument
*without* evaluating it, so hand it a variable, not a literal.
