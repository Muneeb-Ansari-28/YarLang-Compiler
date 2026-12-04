#!/usr/bin/env bash
set -eu

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
YAARC="${ROOT_DIR}/bin/yaarc"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

if [[ ! -x "$YAARC" ]]; then
    echo "ERROR: compiler not found at $YAARC (run make first)" >&2
    exit 1
fi

for source_file in "$ROOT_DIR"/tests/valid/*.yaar; do
    asm_file="$TMP_DIR/$(basename "${source_file%.yaar}").asm"
    "$YAARC" --mips-out "$asm_file" "$source_file" >/dev/null
    grep -q '^\.text' "$asm_file"
    grep -q '^\.data' "$asm_file"
done

if command -v spim >/dev/null 2>&1; then
    for asm_file in "$TMP_DIR"/*.asm; do
        case "$(basename "$asm_file")" in 10_io.asm|11_typed_io.asm) continue ;; esac
        spim -file "$asm_file" >/dev/null
    done
    printf '42\n3.25\nZ\nhello\n1\n' | spim -file "$TMP_DIR/11_typed_io.asm" >/dev/null
    echo "PASS: MIPS simulator executed generated fixtures and typed input (SPIM)"
elif [[ -n "${MARS_JAR:-}" && -f "$MARS_JAR" ]] && command -v java >/dev/null 2>&1; then
    for asm_file in "$TMP_DIR"/*.asm; do
        case "$(basename "$asm_file")" in 10_io.asm|11_typed_io.asm) continue ;; esac
        java -jar "$MARS_JAR" nc sm "$asm_file" >/dev/null
    done
    printf '42\n3.25\nZ\nhello\n1\n' | java -jar "$MARS_JAR" nc sm "$TMP_DIR/11_typed_io.asm" >/dev/null
    echo "PASS: MIPS simulator executed generated fixtures and typed input (MARS)"
else
    echo "PASS: generated assembly structure checks"
    echo "SKIP: simulator execution (install SPIM or set MARS_JAR to a MARS jar)"
fi
