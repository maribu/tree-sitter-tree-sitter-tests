/**
 * @file tree-sitter grammar for tree-sitter corpus tests
 * @author Marian Buschsieweke <marian.buschsieweke@posteo.net>
 * @license 0BSD
 */

/// <reference types="tree-sitter-cli/dsl" />
// @ts-check

// Atomic line token: text with optional break, or a blank line.
const line = () => choice(token(seq(/[^\r\n]+/, optional(/\r?\n/))), /\r?\n/);

export default grammar({
  name: "tree_sitter_tests",

  // Using line based decoding, so whitespace is significant
  extras: () => [],

  externals: ($) => [$.open_delimiter, $.close_delimiter, $.separator],

  rules: {
    source: ($) => seq(
      repeat(seq(repeat(/\r?\n/), $.test_case)),
      repeat(/\r?\n/),
    ),

    test_case: ($) =>
      seq(
        $.open_delimiter,
        $.title,
        $.close_delimiter,
        optional($.input),
        $.separator,
        $.expected_tree,
      ),

    title: line,

    input: ($) => repeat1($._input_line),
    _input_line: line,

    expected_tree: ($) => prec.left(repeat1($._tree_line)),
    _tree_line: line,
  },
});
