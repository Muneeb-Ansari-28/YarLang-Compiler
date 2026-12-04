# Project brief compliance evidence

This matrix maps the requirements on pages 2–4 of `Semester Project.pdf` to the
implementation and repeatable evidence in this repository. It is a navigation aid;
the group still needs to review the brief and demonstrate each phase in the viva.

| Brief requirement | Implementation | Repeatable evidence |
|---|---|---|
| Language design, tokens, types, operators, delimiters | `docs/language_spec.md`, `docs/grammar_bnf.md` | `--tokens`, `--ast`; `tests/cli/run_cli_tests.sh` |
| Flex regular expressions, finite-state design, buffering, lexical errors | `src/frontend/lexer.l`, `docs/lexer_design.md` | invalid input fixtures `tests/invalid/06`–`09`; `make test-cli` |
| Bison syntax analysis and syntax errors | `src/frontend/parser.y`, `src/main.cpp` | `tests/invalid/01`–`02`; `make test` |
| Recursive descent and LL(1), FIRST/FOLLOW, left recursion/factoring | `src/frontend/rd_parser.cpp`, `src/frontend/ll1_analyzer.cpp` | `--rdp`, `--ll1`; `make test-cli` |
| LR(0), SLR(1), CLR(1), LALR(1), tables and shift/reduce trace | `src/frontend/lr_generator.cpp` | `--lr expr --lr-method <lr0|slr|lalr|clr> --lr-states --lr-input "id + id"`; `docs/generated/lr_*.txt` |
| Operator precedence and ambiguity examples | `src/frontend/op_precedence.cpp`, `src/frontend/parser.y` | `--opp yaar-expr --opp-input "id + id * id"`; `docs/generated/opp_*.txt` |
| AST, DAG, SDD/SDT, S-attributed and L-attributed examples | `src/ast/`, `src/optimizer/dag.cpp`, `src/semantics/sdt_demo.cpp`, `docs/sdd_sdt.md` | `--ast`, `--dag`, `--dagcode`, `--sdt`; CLI assertions |
| Symbol tables, scopes, type conversions, function argument and return validation | `src/semantics/` | valid `09_type_rules`; invalid `03`–`05`, `10`–`17`; `make test-cli` |
| Mandatory declarations, types, operators, conditions, switch, loops, functions, arrays, I/O | `src/frontend/parser.y`, `src/ast/`, `src/semantics/` | `tests/valid/01`–`10`; `tests/cli/run_cli_tests.sh` |
| TAC for expressions, control flow, calls, and arrays | `src/ir/tac_generator.cpp`, `src/ir/tac.h` | `--tac`; CLI TAC assertions |
| Basic blocks, CFG, DAG optimization, folding, propagation, CSE, DCE, loop/global/target optimization | `src/optimizer/`, `src/backend/mips_codegen.cpp` | `--cfg`, `--dag`, `--opt`, `--dataflow`, `--mips`; optimizer fixture `08_optimizations.yaar` |
| Target instruction selection, cost, register allocation, and spills | `src/backend/mips_codegen.cpp` | `--mips`, `--mips-out`; optional `make test-mips-sim` |
| Executable or simulated target and DAG-based code generation | MIPS emitter and abstract R0–R7 emitter in `src/optimizer/dag.cpp` | SPIM/MARS when configured; otherwise assembly structure checks; `--dagcode` |

## Manual requirements

Page 1 requires exactly three group members, active participation by all members,
complete-project understanding, and all members present for the viva. Those facts
cannot be established from source code and remain for the group to confirm. The
acknowledgement and AI-use statements also require the group's own review; they have
not been inferred from this repository's implementation.

## Verification status

The shell targets are `make test`, `make test-cli`, `node --test
tests/web/runtime.test.js`, and `make test-mips-sim`. Run them from a clean Linux/WSL
build after the implementation is reviewed. Existing files under `docs/generated/`
are checked-in historical outputs; refresh the report-linked outputs after a successful
build before treating them as final evidence.
