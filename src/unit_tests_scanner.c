/* SPDX-License-Identifier: 0BSD */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "tree_sitter/parser.h"

/* The scanner is tested by including it */
#include "scanner.c"

/**
 * Mock `TSLexer` scanning over a fixed input string.
 */
typedef struct {
    TSLexer base;      ///< Lexer interface running over `input`.
    const char *input; ///< Scanned input, terminated by a NUL byte.
    size_t pos;        ///< Offset of the lookahead within `input`.
    size_t marked_end; ///< Offset of the latest token end mark in `input`.
} MockLexer;

/**
 * Advance to the next input character.
 *
 * @param[in,out] lexer  Lexer to advance.
 * @param[in]     skip   Ignored; the scanner never skips input.
 */
static void mock_advance(TSLexer *lexer, bool skip)
{
    MockLexer *mock = (MockLexer *)lexer;
    (void)skip;
    if (mock->input[mock->pos] != '\0') {
        mock->pos++;
    }
    lexer->lookahead = (unsigned char)mock->input[mock->pos];
}

/**
 * Record the current position as the token end.
 *
 * @param[in,out] lexer  Lexer to record the token end of.
 */
static void mock_mark_end(TSLexer *lexer)
{
    MockLexer *mock = (MockLexer *)lexer;
    mock->marked_end = mock->pos;
}

/**
 * Check if the input is exhausted.
 *
 * @param[in] lexer  Lexer to inspect.
 * @retval     true   At the NUL terminator of the input.
 * @retval     false  Otherwise.
 */
static bool mock_eof(const TSLexer *lexer)
{
    const MockLexer *mock = (const MockLexer *)lexer;
    return mock->input[mock->pos] == '\0';
}

/**
 * Provide a constant column, which the scanner does not inspect.
 *
 * @param[in] lexer  Ignored.
 * @retval     0     Always.
 */
static uint32_t mock_column(TSLexer *lexer)
{
    (void)lexer;
    return 0;
}

/**
 * Check for included ranges, which the mock does not provide.
 *
 * @param[in] lexer  Ignored.
 * @retval     false  Always.
 */
static bool mock_is_at_included_range_start(const TSLexer *lexer)
{
    (void)lexer;
    return false;
}

/**
 * Point a mock lexer at an input string.
 *
 * @param[out] mock   Mock lexer to initialize.
 * @param[in]  input  NUL terminated string to scan.
 */
static void mock_init(MockLexer *mock, const char *input)
{
    memset(mock, 0, sizeof(*mock));
    mock->input = input;
    mock->base.lookahead = (unsigned char)input[0];
    mock->base.advance = mock_advance;
    mock->base.mark_end = mock_mark_end;
    mock->base.eof = mock_eof;
    mock->base.get_column = mock_column;
    mock->base.is_at_included_range_start = mock_is_at_included_range_start;
}

static int failures; ///< Number of failed checks.

/**
 * Run the scanner once and compare the result with the expectation.
 *
 * @param[in] lineno                Line number of the check.
 * @param[in] type                  External token expected to be valid.
 * @param[in] initial_suffix_len    Suffix length to seed the state with, `-1`
 *                                  if uninitialized.
 * @param[in] initial_suffix        Suffix to seed the state with.
 * @param[in] input                 NUL terminated string to scan.
 * @param[in] expect                Whether the scanner must produce `type`.
 * @param[in] expected_end          Expected offset of the token end mark.
 * @param[in] expected_suffix_len   Expected suffix length after scanning.
 * @param[in] expected_suffix       Expected suffix after scanning.
 */
static void check(unsigned lineno, enum TokenType type,
                  int8_t initial_suffix_len, const char *initial_suffix,
                  const char *input, bool expect, size_t expected_end,
                  int8_t expected_suffix_len, const char *expected_suffix)
{
    bool valid[TOKEN_COUNT] = { false };
    MockLexer mock;
    ScannerState state = { .suffix_len = initial_suffix_len };

    if (initial_suffix_len > 0) {
        memcpy(state.suffix, initial_suffix, (size_t)initial_suffix_len);
    }
    valid[type] = true;
    mock_init(&mock, input);
    bool got = scan(&mock.base, valid, &state);
    bool ok = got == expect && state.suffix_len == expected_suffix_len;
    if (ok && expected_suffix_len > 0) {
        ok = memcmp(state.suffix, expected_suffix,
                    (size_t)expected_suffix_len) == 0;
    }
    if (expect && ok) {
        ok = mock.base.result_symbol == type && mock.marked_end == expected_end;
    }
    if (!ok) {
        failures++;
        printf(__FILE__
               ":%u: token %d on \"%s\": got %d (end %zu, suffix_len %d), "
               "expected %d (end %zu, suffix_len %d)\n",
               lineno, type, input, got, mock.marked_end, state.suffix_len,
               expect, expected_end, expected_suffix_len);
    }
}

/**
 * Check an opening delimiter, which starts with uninitialized state.
 *
 * @see check
 */
#define CHECK_OPEN(input, expect, expected_end, suffix_len, suffix)      \
    check(__LINE__, OPEN_DELIMITER, -1, "", input, expect, expected_end, \
          suffix_len, suffix)

/**
 * Check a closing delimiter against an established suffix.
 *
 * @see check
 */
#define CHECK_CLOSE(suffix, input, expect, expected_end)                    \
    check(__LINE__, CLOSE_DELIMITER, (int8_t)strlen(suffix), suffix, input, \
          expect, expected_end, (int8_t)strlen(suffix), suffix)

/**
 * Check a separator against an established suffix.
 *
 * @see check
 */
#define CHECK_SEPARATOR(suffix, input, expect, expected_end)                  \
    check(__LINE__, SEPARATOR, (int8_t)strlen(suffix), suffix, input, expect, \
          expected_end, (int8_t)strlen(suffix), suffix)

/**
 * Check a token before any suffix has been established.
 *
 * @see check
 */
#define CHECK_UNINITIALIZED(type, input, expect) \
    check(__LINE__, type, -1, "", input, expect, 0, -1, "")

/**
 * Verify that the established suffix survives a serialization round trip.
 *
 * @details The opening delimiter is scanned, serialized, restored into a
 *          second scanner, and used to match the closing delimiter and the
 *          separator with the same suffix. A suffix mismatch must be rejected
 *          and a reset state must reject all delimiters.
 */
static void check_state_roundtrip(void)
{
    char buffer[TREE_SITTER_SERIALIZATION_BUFFER_SIZE];
    bool valid[TOKEN_COUNT] = { false };
    MockLexer mock;
    void *first = tree_sitter_tree_sitter_tests_external_scanner_create();
    void *second = tree_sitter_tree_sitter_tests_external_scanner_create();

    valid[OPEN_DELIMITER] = true;
    mock_init(&mock, "===|||\nTitle\n====|||\n");
    if (!tree_sitter_tree_sitter_tests_external_scanner_scan(first, &mock.base,
                                                             valid)) {
        failures++;
        printf(__FILE__ ":%u: round trip could not scan opening delimiter\n",
               __LINE__);
    }
    unsigned length =
        tree_sitter_tree_sitter_tests_external_scanner_serialize(first, buffer);
    if (length != SERIALIZED_STATE_SIZE) {
        failures++;
        printf(__FILE__ ":%u: unexpected serialized length %u\n", __LINE__,
               length);
    }
    tree_sitter_tree_sitter_tests_external_scanner_deserialize(second, buffer,
                                                               length);

    memset(valid, 0, sizeof(valid));
    valid[CLOSE_DELIMITER] = true;
    mock_init(&mock, "====|||\n");
    if (!tree_sitter_tree_sitter_tests_external_scanner_scan(second, &mock.base,
                                                             valid)) {
        failures++;
        printf(__FILE__ ":%u: round trip could not scan closing delimiter\n",
               __LINE__);
    }

    memset(valid, 0, sizeof(valid));
    valid[SEPARATOR] = true;
    mock_init(&mock, "---|||\n");
    if (!tree_sitter_tree_sitter_tests_external_scanner_scan(second, &mock.base,
                                                             valid)) {
        failures++;
        printf(__FILE__ ":%u: round trip could not scan separator\n", __LINE__);
    }
    mock_init(&mock, "---\n");
    if (tree_sitter_tree_sitter_tests_external_scanner_scan(second, &mock.base,
                                                            valid)) {
        failures++;
        printf(__FILE__ ":%u: round trip matched unsuffixed separator\n",
               __LINE__);
    }

    tree_sitter_tree_sitter_tests_external_scanner_deserialize(second, NULL, 0);
    memset(valid, 0, sizeof(valid));
    valid[CLOSE_DELIMITER] = true;
    mock_init(&mock, "====|||\n");
    if (tree_sitter_tree_sitter_tests_external_scanner_scan(second, &mock.base,
                                                            valid)) {
        failures++;
        printf(__FILE__ ":%u: reset state matched closing delimiter\n",
               __LINE__);
    }

    tree_sitter_tree_sitter_tests_external_scanner_destroy(first);
    tree_sitter_tree_sitter_tests_external_scanner_destroy(second);
}

/**
 * Run all checks for the external scanner.
 *
 * @retval  EXIT_SUCCESS  All checks passed.
 * @retval  EXIT_FAILURE  At least one check failed.
 */
int main(void)
{
    CHECK_OPEN("====\nTitle\n====\n", true, 5, 0, "");
    CHECK_OPEN("========\nTitle\n===\n", true, 9, 0, "");
    CHECK_OPEN("===\nTitle\n========\n", true, 4, 0, "");
    CHECK_OPEN("====\r\nTitle\r\n====\r\n", true, 6, 0, "");
    CHECK_OPEN("====\n\n====\n", true, 5, 0, "");
    CHECK_OPEN("===|||\nTitle\n=====|||\n", true, 7, 3, "|||");
    CHECK_OPEN("====<<<\nTitle\n===<<<\n", true, 8, 3, "<<<");
    CHECK_OPEN("===abcdefghij\nTitle\n===abcdefghij\n", true, 14, 7, "abcdefg");
    CHECK_OPEN("===\xc3\xa4\nTitle\n===\xc3\xa4\n", true, 6, 2, "\xc3\xa4");
    CHECK_OPEN("====x=y\nTitle\n===x=y\n", true, 8, 3, "x=y");

    CHECK_OPEN("=\nTitle\n=\n", false, 0, -1, "");
    CHECK_OPEN("==\nTitle\n==\n", false, 0, -1, "");
    CHECK_OPEN("====\nTitle\n", false, 0, 0, "");
    CHECK_OPEN("====|||\nTitle\n====\n", false, 0, 3, "|||");
    CHECK_OPEN("====\nTitle\nMore\n====\n", false, 0, 0, "");
    CHECK_OPEN("====\n", false, 0, 0, "");
    CHECK_OPEN("", false, 0, -1, "");
    CHECK_OPEN(" ====\nTitle\n====\n", false, 0, -1, "");
    CHECK_OPEN("==== \nTitle\n====\n", false, 0, 1, " ");
    CHECK_OPEN("==-=\nTitle\n==-=\n", false, 0, -1, "");
    CHECK_OPEN("----\nTitle\n----\n", false, 0, -1, "");
    CHECK_OPEN("===|||\nTitle\n====<<<\n", false, 0, 3, "|||");

    CHECK_CLOSE("", "====\n", true, 5);
    CHECK_CLOSE("", "===\n", true, 4);
    CHECK_CLOSE("", "==========\n", true, 11);
    CHECK_CLOSE("", "====\r\n", true, 6);
    CHECK_CLOSE("", "==\n", false, 0);
    CHECK_CLOSE("", "----\n", false, 0);
    CHECK_CLOSE("", "====|||\n", false, 0);
    CHECK_CLOSE("", "==== \n", false, 0);
    CHECK_CLOSE("", "====", false, 0);
    CHECK_UNINITIALIZED(CLOSE_DELIMITER, "====\n", false);

    CHECK_CLOSE("|||", "===|||\n", true, 7);
    CHECK_CLOSE("|||", "=========|||\n", true, 13);
    CHECK_CLOSE("|||", "====\n", false, 0);
    CHECK_CLOSE("|||", "===||<<\n", false, 0);
    CHECK_CLOSE("|||", "===|||", false, 0);
    CHECK_CLOSE("\xc3\xa4", "===\xc3\xa4\n", true, 6);

    CHECK_SEPARATOR("", "---\n", true, 4);
    CHECK_SEPARATOR("", "----------\n", true, 11);
    CHECK_SEPARATOR("", "----\r\n", true, 6);
    CHECK_SEPARATOR("", "---", false, 0);
    CHECK_SEPARATOR("", "-----\n", true, 6);
    CHECK_SEPARATOR("", "====\n", false, 0);
    CHECK_UNINITIALIZED(SEPARATOR, "---\n", false);

    CHECK_SEPARATOR("|||", "---|||\n", true, 7);
    CHECK_SEPARATOR("|||", "--------------------------|||\n", true, 30);
    CHECK_SEPARATOR("|||", "--------\n", false, 0);

    CHECK_CLOSE("abcdefg", "===abcdefghij\n", true, 14);
    CHECK_CLOSE("abcdefg", "===abcdeXg\n", false, 0);

    check_state_roundtrip();

    {
        bool valid[TOKEN_COUNT] = { true, true, true };
        MockLexer mock;
        mock_init(&mock, "====\n");
        if (scan(&mock.base, valid, NULL)) {
            failures++;
            printf(__FILE__ ":%u: scan succeeded without state\n", __LINE__);
        }
    }

    if (failures) {
        printf("%d failures\n", failures);
        return EXIT_FAILURE;
    }
    printf("all scanner tests passed\n");
    return EXIT_SUCCESS;
}
