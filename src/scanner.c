#include <stdint.h>
#include <stdlib.h>
#include <tree_sitter/parser.h>
#include <wctype.h>

// The open lists and headlines must fit the serialization buffer: 2 bytes of counts, 3 per list and 2 per headline.
// Nesting deeper than these limits is a parse error.
#define MAX_LISTS 200
#define MAX_SECTIONS 200

_Static_assert(2 + 3 * MAX_LISTS + 2 * MAX_SECTIONS <= TREE_SITTER_SERIALIZATION_BUFFER_SIZE,
               "scanner state must fit the serialization buffer");

enum TokenType {
    LISTSTART,
    LISTEND,
    LISTITEMEND,
    BULLET,
    HLSTARS,
    SECTIONEND,
    ENDOFFILE,
};

typedef enum {
    NOTABULLET,
    DASH,
    PLUS,
    STAR,
    LOWERDOT,
    UPPERDOT,
    LOWERPAREN,
    UPPERPAREN,
    NUMDOT,
    NUMPAREN,
} Bullet;

// Entry 0 of each stack is a sentinel that is never popped.
typedef struct {
    uint32_t list_count;
    uint32_t section_count;
    int16_t indents[MAX_LISTS + 1];
    uint8_t bullets[MAX_LISTS + 1];
    int16_t stars[MAX_SECTIONS + 1];
} Scanner;

static inline void advance(TSLexer *lexer) { lexer->advance(lexer, false); }

static inline void skip(TSLexer *lexer) { lexer->advance(lexer, true); }

static void write_int16(char *buffer, unsigned *size, int16_t value) {
    buffer[(*size)++] = (char)((uint16_t)value & 0xff);
    buffer[(*size)++] = (char)((uint16_t)value >> 8);
}

static int16_t read_int16(const char *buffer, unsigned *size) {
    uint16_t low = (uint8_t)buffer[(*size)++];
    uint16_t high = (uint8_t)buffer[(*size)++];
    return (int16_t)(low | (high << 8));
}

static unsigned serialize(const Scanner *scanner, char *buffer) {
    unsigned size = 0;
    buffer[size++] = (char)scanner->list_count;
    buffer[size++] = (char)scanner->section_count;
    for (uint32_t i = 1; i <= scanner->list_count; i++) {
        write_int16(buffer, &size, scanner->indents[i]);
        buffer[size++] = (char)scanner->bullets[i];
    }
    for (uint32_t i = 1; i <= scanner->section_count; i++) {
        write_int16(buffer, &size, scanner->stars[i]);
    }
    return size;
}

static void deserialize(Scanner *scanner, const char *buffer, unsigned length) {
    scanner->list_count = 0;
    scanner->section_count = 0;
    scanner->indents[0] = -1;
    scanner->bullets[0] = NOTABULLET;
    scanner->stars[0] = 0;
    if (length < 2) {
        return;
    }

    unsigned size = 0;
    uint32_t list_count = (uint8_t)buffer[size++];
    uint32_t section_count = (uint8_t)buffer[size++];
    if (list_count > MAX_LISTS || section_count > MAX_SECTIONS || 2 + 3 * list_count + 2 * section_count != length) {
        return;
    }
    scanner->list_count = list_count;
    scanner->section_count = section_count;
    for (uint32_t i = 1; i <= list_count; i++) {
        scanner->indents[i] = read_int16(buffer, &size);
        scanner->bullets[i] = (uint8_t)buffer[size++];
    }
    for (uint32_t i = 1; i <= section_count; i++) {
        scanner->stars[i] = read_int16(buffer, &size);
    }
}

static bool dedent(Scanner *scanner, TSLexer *lexer) {
    if (scanner->list_count == 0) {
        return false;
    }
    scanner->list_count--;
    lexer->result_symbol = LISTEND;
    return true;
}

static int16_t widen(int16_t length, int16_t width) {
    return length > INT16_MAX - width ? INT16_MAX : (int16_t)(length + width);
}

static bool in_error_recovery(const bool *valid_symbols) {
    return (valid_symbols[LISTSTART] && valid_symbols[LISTEND] &&
            valid_symbols[LISTITEMEND] && valid_symbols[BULLET] &&
            valid_symbols[HLSTARS] && valid_symbols[SECTIONEND] &&
            valid_symbols[ENDOFFILE]);
}

static Bullet getbullet(TSLexer *lexer) {
    if (lexer->lookahead == '-') {
        advance(lexer);
        if (iswspace(lexer->lookahead))
            return DASH;
    } else if (lexer->lookahead == '+') {
        advance(lexer);
        if (iswspace(lexer->lookahead))
            return PLUS;
    } else if (lexer->lookahead == '*') {
        advance(lexer);
        if (iswspace(lexer->lookahead))
            return STAR;
    } else if ('a' <= lexer->lookahead && lexer->lookahead <= 'z') {
        advance(lexer);
        if (lexer->lookahead == '.') {
            advance(lexer);
            if (iswspace(lexer->lookahead))
                return LOWERDOT;
        } else if (lexer->lookahead == ')') {
            advance(lexer);
            if (iswspace(lexer->lookahead))
                return LOWERPAREN;
        }
    } else if ('A' <= lexer->lookahead && lexer->lookahead <= 'Z') {
        advance(lexer);
        if (lexer->lookahead == '.') {
            advance(lexer);
            if (iswspace(lexer->lookahead))
                return UPPERDOT;
        } else if (lexer->lookahead == ')') {
            advance(lexer);
            if (iswspace(lexer->lookahead))
                return UPPERPAREN;
        }
    } else if ('0' <= lexer->lookahead && lexer->lookahead <= '9') {
        do {
            advance(lexer);
        } while ('0' <= lexer->lookahead && lexer->lookahead <= '9');
        if (lexer->lookahead == '.') {
            advance(lexer);
            if (iswspace(lexer->lookahead))
                return NUMDOT;
        } else if (lexer->lookahead == ')') {
            advance(lexer);
            if (iswspace(lexer->lookahead))
                return NUMPAREN;
        }
    }
    return NOTABULLET;
}

static bool scan(Scanner *scanner, TSLexer *lexer, const bool *valid_symbols) {
    if (in_error_recovery(valid_symbols))
        return false;

    // - Section ends
    int16_t indent_length = 0;
    lexer->mark_end(lexer);
    for (;;) {
        if (lexer->lookahead == ' ') {
            indent_length = widen(indent_length, 1);
        } else if (lexer->lookahead == '\t') {
            indent_length = widen(indent_length, 8);
        } else if (lexer->eof(lexer)) {
            if (valid_symbols[LISTEND]) {
                lexer->result_symbol = LISTEND;
            } else if (valid_symbols[SECTIONEND]) {
                lexer->result_symbol = SECTIONEND;
            } else if (valid_symbols[ENDOFFILE]) {
                lexer->result_symbol = ENDOFFILE;
            } else
                return false;

            return true;
        } else {
            break;
        }
        skip(lexer);
    }

    // - Listiem ends
    // Listend -> end of a line, looking for:
    // 1. dedent
    // 2. same indent, not a bullet
    // 3. two eols
    int16_t newlines = 0;
    if (valid_symbols[LISTEND] || valid_symbols[LISTITEMEND]) {
        for (;;) {
            if (lexer->lookahead == ' ') {
                indent_length = widen(indent_length, 1);
            } else if (lexer->lookahead == '\t') {
                indent_length = widen(indent_length, 8);
            } else if (lexer->eof(lexer)) {
                return dedent(scanner, lexer);
            } else if (lexer->lookahead == '\n') {
                if (++newlines > 1)
                    return dedent(scanner, lexer);
                indent_length = 0;
            } else {
                break;
            }
            skip(lexer);
        }

        if (indent_length < scanner->indents[scanner->list_count]) {
            return dedent(scanner, lexer);
        }
        if (indent_length == scanner->indents[scanner->list_count]) {
            if (getbullet(lexer) == scanner->bullets[scanner->list_count]) {
                lexer->result_symbol = LISTITEMEND;
                return true;
            }
            return dedent(scanner, lexer);
        }
    }

    // - Col=0 star
    if (indent_length == 0 && lexer->lookahead == '*') {
        lexer->mark_end(lexer);
        int16_t stars = 1;
        skip(lexer);
        while (lexer->lookahead == '*') {
            stars = widen(stars, 1);
            skip(lexer);
        }

        // A headline has a space or a tab after its stars; `*` alone on a line is text.
        bool spaced = lexer->lookahead == ' ' || lexer->lookahead == '\t';
        if (valid_symbols[SECTIONEND] && spaced &&
            stars <= scanner->stars[scanner->section_count]) {
            scanner->section_count--;
            lexer->result_symbol = SECTIONEND;
            return true;
        }
        if (valid_symbols[HLSTARS] && spaced && scanner->section_count < MAX_SECTIONS) {
            scanner->stars[++scanner->section_count] = stars;
            lexer->result_symbol = HLSTARS;
            return true;
        }
        return false;
    }

    // - Liststart and bullets
    if ((valid_symbols[LISTSTART] || valid_symbols[BULLET]) && newlines == 0) {
        Bullet bullet = getbullet(lexer);

        if (valid_symbols[BULLET] &&
            bullet == scanner->bullets[scanner->list_count] &&
            indent_length == scanner->indents[scanner->list_count]) {
            lexer->mark_end(lexer);
            lexer->result_symbol = BULLET;
            return true;
        }
        if (valid_symbols[LISTSTART] && bullet != NOTABULLET && scanner->list_count < MAX_LISTS &&
            indent_length > scanner->indents[scanner->list_count]) {
            scanner->list_count++;
            scanner->indents[scanner->list_count] = indent_length;
            scanner->bullets[scanner->list_count] = (uint8_t)bullet;
            lexer->result_symbol = LISTSTART;
            return true;
        }
    }

    return false; // default
}

void *tree_sitter_org_external_scanner_create(void) {
    Scanner *scanner = (Scanner *)calloc(1, sizeof(Scanner));
    if (scanner != NULL) {
        deserialize(scanner, NULL, 0);
    }
    return scanner;
}

bool tree_sitter_org_external_scanner_scan(void *payload, TSLexer *lexer, const bool *valid_symbols) {
    return payload != NULL && scan((Scanner *)payload, lexer, valid_symbols);
}

unsigned tree_sitter_org_external_scanner_serialize(void *payload, char *buffer) {
    return payload == NULL ? 0 : serialize((const Scanner *)payload, buffer);
}

void tree_sitter_org_external_scanner_deserialize(void *payload, const char *buffer, unsigned length) {
    if (payload != NULL) {
        deserialize((Scanner *)payload, buffer, length);
    }
}

void tree_sitter_org_external_scanner_destroy(void *payload) {
    free(payload);
}
