# Syntax-directed definition and translation

The compiler performs semantic checks in `SemanticAnalyzer`, then lowers the AST to
`TACInstruction` quadruples in `TACGenerator`. This document names the attributes and
translation responsibilities used by those phases. `--sdt` is a separate executable
expression-evaluation demonstration; the full-program translation is performed by the
AST and TAC phases.

## Attribute model

| Attribute | Kind | Meaning |
|---|---|---|
| `type` | Synthesized | Type inferred for a literal, variable, array element, operator, or function call. |
| `value` | Synthesized (demo) | Runtime value for the expression-only `--sdt` evaluator. |
| `place` | Synthesized (translation) | TAC operand name or literal containing an expression result. |
| `next` | Inherited/control-flow | Label where the enclosing statement continues. |
| `true` / `false` | Inherited/control-flow | Branch destinations for a condition. |
| `break` / `continue` | Inherited/control-flow | Nearest enclosing switch/loop exit and loop continuation labels. |
| `env` | Inherited | Current lexical scope and function context used during semantic checking. |

Expression types are synthesized bottom-up. Statement translations receive their
control-flow labels and scope from the parent construct. TAC emits explicit labels and
branches; it does not represent `next`, `true`, or `false` as data fields.

## Translation rules by construct

| Construct | Semantic attributes and checks | TAC translation |
|---|---|---|
| Declaration | The declared type and initializer type are checked; only `number` to `float` widening is implicit. | Translate the initializer to `place`, then emit `name = place`. Arrays emit `ALLOC_ARRAY`. |
| Literal / variable | Literal type comes from its token; variable type comes from the visible symbol in `env`. | A literal is its immediate operand; a variable is its symbol name. |
| Arithmetic expression | Operand types synthesize `number` or `float`; mixed numeric expressions synthesize `float`. `%` requires `number`. | Translate operands, allocate a temporary, emit `(op, left.place, right.place, temp)`. |
| Relational / equality / logical expression | Relational and equality operations synthesize `bool`; `&&`, `||`, and `!` require boolean operands. | Emit the corresponding TAC operator into a boolean temporary. |
| Assignment | The lvalue type is inherited from the symbol; the right side synthesizes its type. | Emit `name = place` or `ARRAY_STORE(array, index, place)`. |
| Conditional chain | Each condition must synthesize `bool`; branch scopes are nested in `env`. | Emit `IF_FALSE` to the next branch, branch body, and a shared end label. |
| Switch | The selector and each case literal must have compatible types. The switch contributes a `break` destination. | Compare the selector with each case, branch to case labels, then emit the default and end labels. |
| `while` | Condition must be `bool`; body inherits loop `break` and `continue` labels. | Emit head label, condition branch to exit, body, back edge, and exit label. |
| `for` | Initializer, condition, and step are checked in a loop scope. | Emit initializer, head, conditional exit, body, step label, step, and back edge. |
| `do while` | Body executes before the boolean condition; `continue` targets the condition label. | Emit body label, body, condition label, conditional back edge, and exit. |
| Function definition | The signature is installed in the enclosing environment; parameters are inherited into the function scope; returns are checked against the declared type. | Emit a jump over the body, function label, `RECEIVE` for each parameter, body, safety `RETURN`, and end label. |
| Function call | Each actual argument synthesizes a type and is compared with the corresponding formal; arity is checked independently. | Translate arguments, emit `PARAM`s, then `CALL` into a temporary. |
| Return | Expression type must match or widen to the function return type. | Emit `RETURN place`. |
| Array access | Index synthesizes `number`; constant indices are checked against the declared size. | Emit `ARRAY_LOAD(array, index, temp)`. Runtime backends check dynamic bounds. |
| I/O | `bol` accepts an expression; `puch` requires a writable scalar variable. | Emit `PRINT place` or `READ name`. Backend I/O uses the TAC type metadata. |

The expression-level `--sdt` trace demonstrates synthesized attributes for bottom-up
evaluation and inherited accumulators for top-down evaluation. It does not claim that
the full statement translation is implemented by that demo parser.
