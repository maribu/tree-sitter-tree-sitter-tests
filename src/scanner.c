/* SPDX-License-Identifier: 0BSD */

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "tree_sitter/parser.h"

/** Shortest run of `=` or `-` that can be a delimiter line. */
#define MIN_DELIMITER_LENGTH  3

/** Maximum number of suffix characters kept for comparison. */
#define MAX_SUFFIX_LENGTH     7

/** Number of bytes written by the external scanner's serializer. */
#define SERIALIZED_STATE_SIZE (1 + MAX_SUFFIX_LENGTH)

/**
 * External tokens produced by this scanner.
 *
 * The first `=` line of a file establishes a suffix. All later delimiter lines
 * must carry that same suffix; their lengths may differ freely.
 */
enum TokenType {
    OPEN_DELIMITER,  ///< First `=` line of a test case.
    CLOSE_DELIMITER, ///< Second `=` line of a test case.
    SEPARATOR,       ///< `-` line between input and tree.
    TOKEN_COUNT,     ///< Number of external token types.
};

/**
 * State persisted across scanner invocations.
 */
typedef struct {
    int8_t suffix_len; ///< Length of the suffix, `-1` if not yet established.
    char suffix[MAX_SUFFIX_LENGTH]; ///< First seven suffix characters.
} ScannerState;

/**
 * Advance the lexer by one character.
 *
 * @param[in,out]   lexer   Lexer to advance.
 */
static inline void advance(TSLexer *lexer)
{
    lexer->advance(lexer, false);
}

/**
 * Check if the lexer reached the end of input.
 *
 * @param[in]   lexer   Lexer to inspect.
 * @retval      true    At EOF.
 * @retval      false   Otherwise.
 */
static inline bool is_eof(TSLexer *lexer)
{
    return lexer->lookahead == 0 && lexer->eof(lexer);
}

/**
 * Check if the lexer reached a line break or the end of input.
 *
 * @param[in]   lexer   Lexer to inspect.
 * @retval      true    At a line break or EOF.
 * @retval      false   Otherwise.
 */
static inline bool at_eol(TSLexer *lexer)
{
    return is_eof(lexer) || lexer->lookahead == '\n' ||
           lexer->lookahead == '\r';
}

/**
 * Consume a run of identical characters and report its length.
 *
 * @param[in,out]   lexer       Lexer positioned at the run to consume.
 * @param[in]       character   Character to consume.
 * @return          Number of @p character chars consumed
 */
static size_t consume_run(TSLexer *lexer, int32_t character)
{
    size_t length = 0;
    while (lexer->lookahead == character) {
        advance(lexer);
        length++;
    }
    return length;
}

/**
 * Consume a `\r\n` or `\n` line break.
 *
 * @param[in,out]   lexer   Lexer positioned at the line break.
 * @retval          true    A line break was consumed.
 * @retval          false   No line break followed; a `\r` may have been consumed.
 *
 * @details Tree-sitter discards consumed input whenever scanning fails, so a
 *          partially consumed `\r` does not affect the next scan.
 */
static bool consume_line_break(TSLexer *lexer)
{
    if (lexer->lookahead == '\r') {
        advance(lexer);
    }
    if (lexer->lookahead != '\n') {
        return false;
    }
    advance(lexer);
    return true;
}

/**
 * Consume one line of arbitrary text, including its line break.
 *
 * @param[in,out]   lexer   Lexer positioned at the start of the line.
 */
static void consume_text_line(TSLexer *lexer)
{
    while (!at_eol(lexer)) {
        advance(lexer);
    }
    consume_line_break(lexer);
}

/**
 * Consume the suffix of a delimiter line, keeping at most seven characters.
 *
 * @param[in,out]   lexer         Lexer positioned right after the run.
 * @param[out]      suffix        Buffer receiving the narrowed characters.
 * @return          Number of bytes written to @p suffix
 *
 * @details Characters beyond the buffer are consumed but not stored. Code
 *          points are narrowed to `char`, so different code points can become
 *          indistinguishable. This is intentional over-acceptance: suffixes
 *          in real corpus files are short ASCII strings.
 */
static size_t consume_suffix(TSLexer *lexer, char suffix[MAX_SUFFIX_LENGTH])
{
    size_t suffix_length = 0;
    while (!at_eol(lexer)) {
        if (suffix_length < MAX_SUFFIX_LENGTH) {
            suffix[suffix_length] = (char)lexer->lookahead;
            suffix_length++;
        }
        advance(lexer);
    }

    return suffix_length;
}

/**
 * Consume a whole delimiter line and extract its suffix.
 *
 * @param[in,out]   lexer         Lexer positioned at the start of the line.
 * @param[in]       character     Character making up the delimiter run.
 * @param[out]      suffix        Buffer receiving the narrowed suffix.
 * @param[out]      suffix_length Receives the number of stored characters.
 * @retval          true          A delimiter line was consumed.
 * @retval          false         Otherwise.
 */
static bool consume_delimiter_line(TSLexer *lexer, int32_t character,
                                   char suffix[MAX_SUFFIX_LENGTH],
                                   size_t *suffix_length)
{
    size_t run_length = consume_run(lexer, character);
    if (run_length < MIN_DELIMITER_LENGTH) {
        return false;
    }
    *suffix_length = consume_suffix(lexer, suffix);
    return consume_line_break(lexer);
}

/**
 * Compare a delimiter's suffix with the established one.
 *
 * @param[in]   state         Scanner state holding the established suffix.
 * @param[in]   suffix        Suffix of the line being checked.
 * @param[in]   suffix_length Number of characters in `suffix`.
 * @retval      true          The suffixes match.
 * @retval      false         Otherwise.
 *
 * @pre `state->suffix_len >= 0`.
 */
static bool suffix_matches(const ScannerState *state,
                           const char suffix[MAX_SUFFIX_LENGTH],
                           size_t suffix_length)
{
    assert(suffix_length <= MAX_SUFFIX_LENGTH);
    return (size_t)state->suffix_len == suffix_length &&
           memcmp(state->suffix, suffix,suffix_length) == 0;
}

/**
 * Scan the opening delimiter line and establish the suffix if needed.
 *
 * @param[in,out]   lexer   Lexer to scan.
 * @param[in,out]   state   Scanner state.
 * @retval          true    A test case opening delimiter was consumed.
 * @retval          false   Otherwise.
 *
 * @details The first `=` line seen in a file fixes the suffix permanently.
 *          A run of `=` characters only opens a test case when a title line
 *          and a closing delimiter with the same suffix follow.
 */
static bool scan_open_delimiter(TSLexer *lexer, ScannerState *state)
{
    char suffix[MAX_SUFFIX_LENGTH] = { 0 };
    char closing_suffix[MAX_SUFFIX_LENGTH] = { 0 };
    size_t suffix_length;
    size_t closing_suffix_length;

    if (!consume_delimiter_line(lexer, '=', suffix, &suffix_length)) {
        return false;
    }
    if (state->suffix_len < 0) {
        memcpy(state->suffix, suffix, sizeof(state->suffix));
        state->suffix_len = suffix_length;
    }
    if (!suffix_matches(state, suffix, suffix_length)) {
        return false;
    }
    lexer->mark_end(lexer);

    consume_text_line(lexer);
    if (!consume_delimiter_line(lexer, '=', closing_suffix,
                                &closing_suffix_length) ||
        !suffix_matches(state, closing_suffix, closing_suffix_length)) {
        return false;
    }
    lexer->result_symbol = OPEN_DELIMITER;
    return true;
}

/**
 * Scan a delimiter line carrying the established suffix.
 *
 * @param[in,out] lexer      Lexer to scan.
 * @param[in]     state      Scanner state holding the established suffix.
 * @param[in]     character  Character making up the delimiter line.
 * @param[in]     token      Token to produce upon success.
 * @retval        true       A matching delimiter line was consumed.
 * @retval        false      Otherwise.
 */
static bool scan_matching_delimiter(TSLexer *lexer, const ScannerState *state,
                                    int32_t character, enum TokenType token)
{
    char suffix[MAX_SUFFIX_LENGTH] = { 0 };
    size_t suffix_length;

    if (state->suffix_len < 0 ||
        !consume_delimiter_line(lexer, character, suffix, &suffix_length) ||
        !suffix_matches(state, suffix, suffix_length)) {
        return false;
    }
    lexer->mark_end(lexer);
    lexer->result_symbol = token;
    return true;
}

/**
 * Scan the token the parser expects next.
 *
 * @param[in,out] lexer           Lexer to scan.
 * @param[in]     valid_symbols   Tokens the parser accepts at this position.
 * @param[in,out] state           Scanner state.
 * @retval        true            A token was produced.
 * @retval        false           Otherwise.
 */
static bool scan(TSLexer *lexer, const bool *valid_symbols, ScannerState *state)
{
    if (state == NULL) {
        return false;
    }
    if (valid_symbols[OPEN_DELIMITER]) {
        return scan_open_delimiter(lexer, state);
    }
    if (valid_symbols[CLOSE_DELIMITER]) {
        return scan_matching_delimiter(lexer, state, '=', CLOSE_DELIMITER);
    }
    if (valid_symbols[SEPARATOR]) {
        return scan_matching_delimiter(lexer, state, '-', SEPARATOR);
    }
    return false;
}

/**
 * Create the external scanner state.
 *
 * @retval  non-NULL    Freshly allocated scanner state.
 * @retval  NULL        Allocation failed.
 */
void *tree_sitter_tree_sitter_tests_external_scanner_create(void)
{
    ScannerState *state = malloc(sizeof(*state));
    if (state != NULL) {
        state->suffix_len = -1;
        memset(state->suffix, 0, sizeof(state->suffix));
    }
    return state;
}

/**
 * Destroy the external scanner state.
 *
 * @param[in]   payload State to destroy; may be NULL.
 */
void tree_sitter_tree_sitter_tests_external_scanner_destroy(void *payload)
{
    free(payload);
}

/**
 * Serialize the external scanner state.
 *
 * @param[in]   payload State to serialize.
 * @param[out]  buffer  Buffer receiving the serialized state.
 * @retval      SERIALIZED_STATE_SIZE  Number of bytes written to `buffer`.
 *
 * @pre `buffer` provides at least `SERIALIZED_STATE_SIZE` bytes.
 * @pre `payload` is not NULL.
 */
unsigned tree_sitter_tree_sitter_tests_external_scanner_serialize(void *payload,
                                                                  char *buffer)
{
    const ScannerState *state = payload;
    buffer[0] = (char)state->suffix_len;
    memcpy(&buffer[1], state->suffix, sizeof(state->suffix));
    return SERIALIZED_STATE_SIZE;
}

/**
 * Restore the external scanner state.
 *
 * @param[out]  payload State to restore into.
 * @param[in]   buffer  Serialized state produced by
 *                      tree_sitter_tree_sitter_tests_external_scanner_serialize().
 * @param[in]   length  Length of `buffer` in bytes; zero to reset the state.
 *
 * @pre `payload` is not NULL.
 */
void tree_sitter_tree_sitter_tests_external_scanner_deserialize(
    void *payload, const char *buffer, unsigned length)
{
    ScannerState *state = payload;
    if (length < SERIALIZED_STATE_SIZE || buffer == NULL) {
        state->suffix_len = -1;
        memset(state->suffix, 0, sizeof(state->suffix));
        return;
    }
    state->suffix_len = (int8_t)buffer[0];
    if (state->suffix_len < 0 || state->suffix_len > MAX_SUFFIX_LENGTH) {
        state->suffix_len = -1;
        memset(state->suffix, 0, sizeof(state->suffix));
        return;
    }
    memcpy(state->suffix, &buffer[1], sizeof(state->suffix));
}

/**
 * Scan the token the parser expects next.
 *
 * @param[in]       payload         Scanner state.
 * @param[in,out]   lexer           Lexer to scan.
 * @param[in]       valid_symbols   Tokens the parser accepts at this position.
 * @retval          true            One of them was matched.
 * @retval          false           Otherwise.
 */
bool tree_sitter_tree_sitter_tests_external_scanner_scan(
    void *payload, TSLexer *lexer, const bool *valid_symbols)
{
    return scan(lexer, valid_symbols, payload);
}
