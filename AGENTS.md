# AGENTS.md

Tree-sitter grammar for tree-sitter corpus tests (grammar name:
`tree_sitter_tests`, file type `tests/corpus/*`, scope `source.tree_sitter_tests`,
license 0BSD). It parses the three parts of a corpus test case: the title, the
input, and the expected S-expression tree.

The goal is to highlight the title as `@markup.heading`, the input as
`@markup.raw`, and the expected S-expression tree via injection into a Scheme
grammar.

## Hand-written vs generated files

Almost everything except the grammar logic is **generated**. `.gitattributes`
marks the generated files as `linguist-generated`.

### Hand-written (edit these)
- `grammar.js`: the grammar definition
- `queries/*.scm`: highlight and injection queries
- `test/corpus/*.txt`: corpus tests for this grammar
- `test/highlight/*`: highlight query assertions
- `justfile`: frontend to run commands quickly
- `README.md`: description of the project
- `AGENTS.md`: context for LLMs
- `src/scanner.c`: external scanner needed to count the length of the
  `===` and `---` lines, as the input may also contain `===` and `---`.
- `src/unit_tests_scanner.c`: self-contained unit tests for `src/scanner.c`

### Generated (never hand-edit; regenerate with `tree-sitter generate`)

Everything else. Check `.gitattributes` if unsure, generated files are marked
as `linguist-generated`.

## Commands

- `just` / `just test`: full test suite: `test-scanner` then `test-grammar`
- `just test-scanner`: Compiles and runs `src/unit_tests_scanner.c`. Runs
  `just generate` as dependency.
- `just test-grammar`: Runs `tree-sitter test` on the corpus and the highlight
  assertions. Builds the shared library, and thus regenerates the parser, as a
  dependency.
- `just test-update`: Runs `tree-sitter test -u`. Updates the expected
  S-expression trees in `test/corpus/*.txt`. Review of the diff needed.
- `just generate`: Runs `tree-sitter generate`.
- `just playground`: Builds grammar as WASM and opens the interactive playground
  in the browser.
- `just build-so`: Builds the grammar's shared library into the repo root

Build artifacts (the shared library and `unit_tests_scanner`) end up in the repo
root; they are gitignored.

## Testing approach

Three independent layers:

1. **Scanner unit tests** (`src/unit_tests_scanner.c`)
  - `#include`s `scanner.c` directly and drives it through a `MockLexer`
    implementing the `TSLexer` interface with plain C-string input.
  - Tests are `check(TOKEN_TYPE, input_string, should_match, expected_token_length)`
    where the length is the byte offset of `mark_end` from the input start and
    `0` means the token must not match.
  - Both positive *and* negative cases live here. When changing scanner
    behavior, add the rejection cases too.
2. **Corpus tests** (`test/corpus/*.txt`)
  - keep the cases in one file; add a case only when it exercises a distinct
    code path
  - Format per case: a line of `=` characters, the title, another `=` line, the
    test input, a line of `-` characters, then the expected tree as an
    S-expression.
  - Update expectations with `just test-update`, never by hand.
3. **Highlight tests** (`test/highlight/*`)
  - Tree-sitter's built-in highlight assertions: a `^` or `<-` comment on the
    line below a source line asserts the scope at that column.
  - Cover the capture names in `queries/highlights.scm`: title as
    `@markup.heading`, input as `@markup.raw`, and the delimiters.
  - `queries/injections.scm` is not covered by these assertions; verify the
    Scheme injection manually in the playground.

## Conventions

- Use SPDX license identifiers
- Use `clang-format` on C code
- No external dependencies in the scanner/hand-written C
- Commit messages follow conventional commits (`feat:`, `fix:`, `chore:`)
- Split out updates of generated code (`tree-sitter generate`) in its own
  `chore: tree-sitter generate` commit, so that actual changes can trivially be
  reviewed without the clutter
- Optimize for readable, maintainable code, simple code
- Aim for close to 100% test coverage, but do not add cases that cover an
  already covered code path; redundant cases only add maintenance effort
- Use self-explaining variable and function names rather than comments
- Add comments when code gets a bit too magic, but treat comments as an indication
  that code could be simplified
- Use Doxygen markup in C code, covering all functions and data structures
  - use `@retval <value> <description>` over
    `@return <value> means <description>` and omit `@return` completely if all
    possible return values are covered by `@retval` statements.
  - use `@param[in,out] name  Description of parameter`
  - The doc should be complete, but to the point
  - Use `@pre` and `@post` to document preconditions and postconditions, if
    they are not obvious
  - Use `@warning` if footguns exist. But better avoid coding footguns :)
