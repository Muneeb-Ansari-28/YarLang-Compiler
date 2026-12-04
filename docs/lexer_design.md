# Flex scanner design

The production scanner is generated from `src/frontend/lexer.l` by Flex. Flex builds
the finite-state automaton from the regular expressions below and provides buffered
input. The scanner returns Bison token kinds and carries literal values in `yylval`.
An invalid token and a shared lexical-error count ensure that an error cannot be
silently discarded and followed by an accepted parse.

## Recognition rules

| Token group | Flex pattern or rule | Notes |
|---|---|---|
| Identifier | `[a-zA-Z_][a-zA-Z_0-9]*` | Keyword rules are listed first; maximal munch keeps a longer identifier such as `sunrise` from becoming `sun` plus `rise`. |
| Integer | `[0-9]+` | Converted to the integer semantic value. |
| Float | `[0-9]+\.[0-9]+` | A decimal point requires digits on both sides. |
| Character | `\'([^\'\\\n]|\\.)\'` | One ordinary character or one escaped character between single quotes. |
| String | `"([^"\\\n]|\\.)*"` | Ordinary characters and escaped characters between double quotes; line breaks are not accepted. |
| Whitespace | `[ \t\r]+` and `\n` | Ignored; Flex's `yylineno` tracks line numbers. |
| Line comment | `//.*` | Consumed through the end of the line. |
| Block comment | `/\*([^*]|\*+[^*/])*\*+/` | Consumes a closed `/* ... */` comment. |
| Operators/delimiters | Literal rules for `==`, `!=`, `<=`, `>=`, `&&`, `||`, arithmetic operators, and punctuation | Multi-character rules precede their single-character prefixes. Flex chooses the longest match. |
| Invalid input | `.` plus malformed literal patterns | Reports a line-numbered lexical error, increments `lexical_errors`, and returns `TOKEN_INVALID`. |

The malformed-string and malformed-character rules recognize unterminated or
multi-character quoted forms before the generic fallback. The parser driver checks
the lexical error count as well as Bison's parse result and syntax-error count.

## Finite-state view

```text
START --letter/_--> IDENTIFIER --letter/digit/_--> IDENTIFIER
  |                       `--other--> keyword lookup / identifier token
  +--digit--> NUMBER --digit--> NUMBER --'.' + digit--> FLOAT
  |                      `--other--> integer token
  +--'"'--> STRING --escaped char / ordinary non-quote--> STRING --'"'--> string token
  +--'\''-> CHARACTER --one char or escape--> CHARACTER --'\''--> character token
  +--'//'--> LINE COMMENT --newline--> START
  +--'/*'--> BLOCK COMMENT --'*/'--> START
  +--operator/delimiter--> corresponding token
  `--anything else / malformed quote--> line diagnostic + invalid token
```

This describes the scanner states conceptually; Flex compiles the rules into its
generated automaton rather than requiring a hand-maintained transition table.

## Locations and the educational scanner

Flex diagnostics currently report the source line through `yylineno`. The independent
hand-written scanner in `src/frontend/rd_parser.cpp` tracks both line and column and
is used by `--tokens` and `--rdp`; it is a separate teaching implementation, not the
production scanner used by the Bison parser.
