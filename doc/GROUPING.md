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

Every binary operator binds tighter than the comma, so the operator runs
first and the comma collects the result: `1+2,3` is `{3,3}`, `1,2+3` is
`{1,5}`.

## Where a group sits decides what it is

Directly inside a command's parens, a whitespace-separated group is the
**argument list**. Anywhere else, the same group is a **stream**:
`x=(1 2)` assigns a `StreamType`, and `list(x)` drains it to `{1,2}`.

So `f(a,b c,d)` and `f((a,b) (c,d))` compile to the same token sequence — the
extra parens buy nothing. Hand a command more arguments than it wants and it
is **overdriven**: it runs once per extra value, and the call's value is a
stream of the results. That is why a stray space changes behavior rather
than raising an error.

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
