Tree-Sitter Grammar to Parse Tree-Sitter Corpus Tests
=====================================================

This repository contains a [tree-sitter][] grammar for tree-sitter corpus test
files, the `test/corpus/*.txt` files used to test other grammars. It detects the
three parts of every test case: the test title, the test input, and the expected
syntax tree.

E.g. given this input:

```
================================================================================
Test title
================================================================================
input text

--------------------------------------------------------------------------------

(source
  (some_node))
```

- `Test title` will be highlighted as `@markup.heading`
- `input text` will be highlighted as `@markup.raw`
- The expected syntax tree will be injected into the Scheme grammar

[tree-sitter]: https://tree-sitter.github.io

Design Decisions and Limitations
--------------------------------

[Per the tree-sitter doc][writing-tests-doc], `tree-sitter` allows the use of
`===` and `---` lines in the input by appending an arbitrary identical suffix to
the delimiter lines. (In practice, the suffix mostly is the empty string.) The
first `===` line in a file establishes that suffix for the whole file. Any run
of at least 3 `=` or `-` characters is a delimiter when it is followed by the
established suffix.

Only the first seven characters of the suffix are compared, and each code point
is narrowed to a `char`. Suffixes with the same first seven narrowed characters
are therefore treated as equal, and non-ASCII characters can collide. Real
corpus files normally use no suffix or a short ASCII suffix such as `|||`, so
these limitations rarely matter.

[writing-tests-doc]: https://tree-sitter.github.io/tree-sitter/creating-parsers/5-writing-tests.html
