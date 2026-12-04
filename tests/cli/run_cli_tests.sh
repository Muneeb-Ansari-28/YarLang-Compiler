#!/usr/bin/env bash
set -eu

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
YAARC="${ROOT_DIR}/bin/yaarc"

if [[ ! -x "$YAARC" ]]; then
    echo "ERROR: compiler not found at $YAARC (run make first)" >&2
    exit 1
fi

expect_lexical_rejection() {
    local source_file="$1"
    local output
    if output="$("$YAARC" "$ROOT_DIR/$source_file" 2>&1)"; then
        echo "FAIL: $source_file was accepted" >&2
        exit 1
    fi
    if ! grep -Eiq 'Lexical Error.*line [0-9]+' <<<"$output"; then
        echo "FAIL: $source_file did not report a lexical error with a line number" >&2
        echo "$output" >&2
        exit 1
    fi
    echo "PASS: $source_file rejected with a located lexical error"
}

expect_lexical_rejection tests/invalid/06_invalid_character.yaar
expect_lexical_rejection tests/invalid/07_unterminated_string.yaar
expect_lexical_rejection tests/invalid/08_invalid_character_literal.yaar
expect_lexical_rejection tests/invalid/09_unterminated_character.yaar

expect_semantic_rejection() {
    local source_file="$1"
    local output
    if output="$("$YAARC" "$ROOT_DIR/$source_file" 2>&1)"; then
        echo "FAIL: $source_file was accepted" >&2
        exit 1
    fi
    if ! grep -Eiq 'Semantic Error \(Line [0-9]+\)' <<<"$output"; then
        echo "FAIL: $source_file was not rejected during semantic analysis" >&2
        echo "$output" >&2
        exit 1
    fi
    echo "PASS: $source_file rejected by semantic analysis"
}

expect_semantic_rejection tests/invalid/10_wrong_argument_count.yaar
expect_semantic_rejection tests/invalid/11_wrong_argument_type.yaar
expect_semantic_rejection tests/invalid/12_wrong_return_type.yaar
expect_semantic_rejection tests/invalid/13_return_outside_function.yaar
expect_semantic_rejection tests/invalid/14_incompatible_condition.yaar
expect_semantic_rejection tests/invalid/15_incompatible_array_index.yaar
expect_semantic_rejection tests/invalid/16_constant_array_bounds.yaar
expect_semantic_rejection tests/invalid/17_input_array.yaar
combined_errors="$("$YAARC" "$ROOT_DIR/tests/invalid/10_wrong_argument_count.yaar" 2>&1 || true)"
grep -q 'expects 2 argument(s), got 1' <<<"$combined_errors"
grep -q "Argument 1 of function 'sum' expects type 'number', got 'string'" <<<"$combined_errors"
echo "PASS: arity and argument type errors are both reported"

"$YAARC" "$ROOT_DIR/tests/valid/09_type_rules.yaar" >/dev/null
echo "PASS: number-to-float widening and nested shadowing"

expect_contains() {
    local expected="$1"
    shift
    local output
    output="$("$YAARC" "$@")"
    if ! grep -Fq -- "$expected" <<<"$output"; then
        echo "FAIL: command output did not contain: $expected" >&2
        exit 1
    fi
}

expect_contains 'ABSTRACT SYNTAX TREE' --ast "$ROOT_DIR/tests/valid/01_arithmetic.yaar"
expect_contains 'Basic Block' --cfg "$ROOT_DIR/tests/valid/02_control_flow.yaar"
expect_contains 'TAC instructions' --dagcode "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'GLOBAL DATA-FLOW ANALYSIS' --dataflow "$ROOT_DIR/tests/valid/02_control_flow.yaar"
expect_contains '--- Raw Three-Address Code ---' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains '--- Optimized Three-Address Code ---' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'Pass notes:' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'Constant  - expressions folded' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'Copy      - uses propagated' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'CSE       - expressions reused' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'DCE       - dead temporaries removed' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'Loop opt  - invariants hoisted' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'Peephole  - algebraic simplifications' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'Peephole  - strength reductions' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'DAG       - shared sub-expressions' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'Global    - constants propagated' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
expect_contains 'Global    - dead definitions removed' --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar"
assert_positive_counter() {
    local label="$1"
    local output value
    output="$($YAARC --opt "$ROOT_DIR/tests/valid/08_optimizations.yaar")"
    value="$(sed -nE "s/^${label}:[[:space:]]*([0-9]+).*/\\1/p" <<<"$output")"
    if [[ -z "$value" || "$value" -le 0 ]]; then
        echo "FAIL: expected a positive optimizer counter for $label" >&2
        exit 1
    fi
}
assert_positive_counter 'Constant  - expressions folded'
assert_positive_counter 'CSE       - expressions reused'
assert_positive_counter 'DCE       - dead temporaries removed'
assert_positive_counter 'Loop opt  - invariants hoisted'
assert_positive_counter 'Peephole  - strength reductions'
assert_positive_counter 'Global    - constants propagated'
assert_positive_counter 'Global    - dead definitions removed'
expect_contains 'FIRST(' --ll1
expect_contains 'ACTION' --lr expr --lr-method clr
for method in lr0 slr lalr clr; do
    expect_contains 'ACTION / GOTO table' --lr expr --lr-method "$method"
done
expect_contains 'conflict' --lr dangling-else --lr-method slr
expect_contains 'Precedence' --opp yaar-expr --opp-input 'id + id * id'
expect_contains 'Both evaluation orders agree.' --sdt '2 + 3 * (4 - 1) / 2.5'
expect_contains 'Both evaluation orders agree.' --sdt '!(2 < 3) || (4 >= 4 && 1 + 2 * 3 == 7)'
expect_contains 'func_add:' --tac "$ROOT_DIR/tests/valid/05_functions.yaar"
expect_contains 'ARRAY_LOAD' --tac "$ROOT_DIR/tests/valid/06_arrays.yaar"
expect_contains 'READ value' --tac "$ROOT_DIR/tests/valid/10_io.yaar"
expect_contains 'PARAM' --tac "$ROOT_DIR/tests/valid/12_function_calls.yaar"
expect_contains 'READ string_value' --tac "$ROOT_DIR/tests/valid/11_typed_io.yaar"
expect_contains 'MIPS target peepholes:' --mips "$ROOT_DIR/tests/valid/01_arithmetic.yaar"
expect_contains 'division_error' --mips "$ROOT_DIR/tests/valid/15_division_by_zero.yaar"
expect_contains 'jumps to the next label removed' --mips "$ROOT_DIR/tests/valid/01_arithmetic.yaar"
expect_contains 'add.s' --mips "$ROOT_DIR/tests/valid/09_type_rules.yaar"
expect_contains 'string_input_too_long' --mips "$ROOT_DIR/tests/valid/11_typed_io.yaar"
echo "PASS: parser, TAC, optimizer, VM, and MIPS CLI demonstrations"

for source_file in "$ROOT_DIR"/tests/valid/*.yaar; do
    case "$(basename "$source_file")" in 10_io.yaar|11_typed_io.yaar|13_array_dynamic_bounds.yaar|15_division_by_zero.yaar) continue ;; esac
    optimized="$("$YAARC" --run "$source_file" 2>&1)"
    unoptimized="$("$YAARC" --no-opt --run "$source_file" 2>&1)"
    if [[ "$optimized" != "$unoptimized" ]]; then
        echo "FAIL: optimized and unoptimized output differ for $(basename "$source_file")" >&2
        exit 1
    fi
done
echo "PASS: optimized and unoptimized VM output agrees for valid non-interactive fixtures"

function_output="$($YAARC --run "$ROOT_DIR/tests/valid/12_function_calls.yaar" 2>&1)"
for expected in '1' '3' '10' '21' '17' '21'; do grep -Fxq "$expected" <<<"$function_output"; done
echo "PASS: function calls cover zero, one, four, six arguments and nested activation records"

typed_output="$(printf '42\n3.25\nZ\nhello\n1\n' | "$YAARC" --run "$ROOT_DIR/tests/valid/11_typed_io.yaar" 2>&1)"
for expected in '42' '3.250000' 'Z' 'hello' 'pakka'; do grep -Fq "$expected" <<<"$typed_output"; done
echo "PASS: VM input and output follow number, float, char, string, and bool types"

bad_input_output="$(printf 'not-a-number\n' | "$YAARC" --run "$ROOT_DIR/tests/valid/11_typed_io.yaar" 2>&1 || true)"
grep -q 'Runtime Error: invalid input' <<<"$bad_input_output"
echo "PASS: VM rejects invalid typed input"

long_input="$(printf '%0256d' 0 | tr '0' 'a')"
long_string_output="$(printf '42\n3.25\nZ\n%s\n1\n' "$long_input" | "$YAARC" --run "$ROOT_DIR/tests/valid/11_typed_io.yaar" 2>&1 || true)"
grep -q 'Runtime Error: invalid input' <<<"$long_string_output"
echo "PASS: VM rejects string input larger than the 256-byte buffer"

division_output="$("$YAARC" --run "$ROOT_DIR/tests/valid/15_division_by_zero.yaar" 2>&1 || true)"
grep -q 'Runtime Error: division by zero' <<<"$division_output"
echo "PASS: VM reports division by zero"

typed_value_output="$("$YAARC" --run "$ROOT_DIR/tests/valid/14_typed_values.yaar" 2>&1)"
grep -Fxq '2.500000' <<<"$typed_value_output"
echo "PASS: VM handles escaped characters, empty strings, and mixed arithmetic"

if dynamic_bounds_output="$("$YAARC" --run "$ROOT_DIR/tests/valid/13_array_dynamic_bounds.yaar" 2>&1)"; then
    echo "FAIL: VM accepted an out-of-range dynamic array index" >&2
    exit 1
fi
grep -q 'Runtime Error: array index out of bounds' <<<"$dynamic_bounds_output"
echo "PASS: VM rejects out-of-range dynamic array indices"

for source_file in "$ROOT_DIR"/tests/valid/*.yaar; do
    case "$(basename "$source_file")" in 10_io.yaar|11_typed_io.yaar) continue ;; esac
    rdp="$("$YAARC" --rdp "$source_file" 2>&1)"
    grep -q 'program accepted' <<<"$rdp"
done
rdp_invalid="$("$YAARC" --rdp "$ROOT_DIR/tests/invalid/01_missing_semi.yaar" 2>&1 || true)"
grep -q 'error(s) found' <<<"$rdp_invalid"
echo "PASS: recursive-descent parser valid and invalid inputs"
