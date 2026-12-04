#include "mips_codegen.h"
#include <iostream>
#include <iomanip>
#include <sstream>
#include <cctype>
#include <algorithm>
#include <cstdlib>

MIPSCodeGenerator::MIPSCodeGenerator(bool use_register_allocation)
    : use_regalloc(use_register_allocation), str_counter(0) {}

bool MIPSCodeGenerator::isNumber(const std::string& s) const {
    if (s.empty()) return false;
    size_t start = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (start == s.length()) return false;
    for (size_t i = start; i < s.length(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    return true;
}

bool MIPSCodeGenerator::isFloatLiteral(const std::string& s) const {
    if (s.empty() || s.find('.') == std::string::npos) return false;
    char* end = nullptr;
    std::strtof(s.c_str(), &end);
    return end == s.c_str() + s.size();
}

bool MIPSCodeGenerator::isTemp(const std::string& s) const {
    if (s.size() < 2 || s[0] != 't') return false;
    for (size_t i = 1; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    return true;
}

bool MIPSCodeGenerator::isCharLiteral(const std::string& s) const {
    return s.size() >= 3 && s.front() == '\'' && s.back() == '\'';
}

int MIPSCodeGenerator::charValue(const std::string& s) const {
    if (s.size() == 3) return static_cast<unsigned char>(s[1]);
    if (s.size() == 4 && s[1] == '\\') {
        switch (s[2]) {
            case 'n': return '\n';
            case 't': return '\t';
            case '0': return 0;
            case '\\': return '\\';
            case '\'': return '\'';
            default: return static_cast<unsigned char>(s[2]);
        }
    }
    return 0;
}

void MIPSCodeGenerator::collectData(const std::vector<TACInstruction>& instrs) {
    string_literals.clear();
    declared_vars.clear();
    array_sizes.clear();
    variable_types.clear();
    global_names.clear();
    function_local_offsets.clear();
    function_frame_sizes.clear();
    str_counter = 0;

    for (const auto& instr : instrs) {
        if (instr.op != "ARRAY_STORE" && !instr.result.empty() && instr.result_type != TACType::Unknown)
            variable_types[instr.result] = instr.result_type;
        if (instr.op == "ALLOC_ARRAY" && instr.arg1_type != TACType::Unknown)
            variable_types[instr.result] = instr.arg1_type;
        auto collectString = [&](const std::string& value) {
            if (value.size() >= 2 && value.front() == '"' && value.back() == '"' &&
                string_literals.find(value) == string_literals.end())
                string_literals[value] = "str_" + std::to_string(str_counter++);
        };
        collectString(instr.arg1);
        collectString(instr.arg2);
        collectString(instr.result);

        // Collect array allocations
        if (instr.op == "ALLOC_ARRAY") {
            int sz = std::stoi(instr.arg1);
            array_sizes[instr.result] = sz;
            if (!instr.result.empty()) declared_vars.insert(instr.result);
            continue;
        }
        if (instr.op == "GLOBAL" || instr.op == "GLOBAL_ARRAY") global_names.insert(instr.result);
        if (instr.op == "GLOBAL" || instr.op == "GLOBAL_ARRAY" || instr.op == "LOCAL") {
            if (!instr.result.empty()) declared_vars.insert(instr.result);
            continue;
        }

        // CALL's operands are a label and an argument count, RECEIVE's is an ARGn slot
        if (instr.op == "CALL") {
            if (!instr.result.empty()) declared_vars.insert(instr.result);
            continue;
        }
        if (instr.op == "RECEIVE") {
            declared_vars.insert(instr.result);
            continue;
        }

        // Collect variables and temporaries
        if (!instr.result.empty() && instr.op != "LABEL" && instr.op != "GOTO" &&
            instr.op != "IF_FALSE" && instr.op != "IF_TRUE") {
            declared_vars.insert(instr.result);
        }
        if (!instr.arg1.empty() && !isNumber(instr.arg1) && instr.arg1.front() != '"' &&
            instr.arg1.front() != '\'') {
            declared_vars.insert(instr.arg1);
        }
        if (!instr.arg2.empty() && !isNumber(instr.arg2) && instr.arg2.front() != '"' &&
            instr.arg2.front() != '\'') {
            declared_vars.insert(instr.arg2);
        }
    }
    buildFunctionFrames(instrs);
}

void MIPSCodeGenerator::buildFunctionFrames(const std::vector<TACInstruction>& instrs) {
    std::unordered_map<std::string, std::set<std::string>> locals;
    std::string function;
    for (const auto& instr : instrs) {
        if (instr.op == "LABEL") {
            if (instr.result.rfind("func_", 0) == 0) function = instr.result;
            else if (instr.result.rfind("L_func_end_", 0) == 0) function.clear();
            continue;
        }
        if (function.empty()) continue;
        if ((instr.op == "LOCAL" || instr.op == "RECEIVE" || instr.op == "ALLOC_ARRAY") && !instr.result.empty())
            locals[function].insert(instr.result);
        if (!instr.result.empty() && isTemp(instr.result)) locals[function].insert(instr.result);
        if (instr.op == "ARRAY_STORE") locals[function].insert(instr.arg1);
        if (instr.op == "ARRAY_LOAD") locals[function].insert(instr.arg1);
    }

    for (const auto& function_locals : locals) {
        int offset = 8; // saved $ra and caller $fp occupy the first two words
        for (const auto& name : function_locals.second) {
            function_local_offsets[function_locals.first][name] = offset;
            const auto array = array_sizes.find(name);
            offset += array == array_sizes.end() ? 4 : std::max(4, array->second * 4);
        }
        function_frame_sizes[function_locals.first] = offset;
    }
}

// ---------------------------------------------------------------------------
// Register allocation: linear scan over live intervals of TAC temporaries.
// ---------------------------------------------------------------------------
void MIPSCodeGenerator::allocateRegisters(const std::vector<TACInstruction>& instrs) {
    reg_of.clear();
    spilled.clear();

    struct Interval { std::string name; int start; int end; };
    std::map<std::string, Interval> intervals;
    std::unordered_set<std::string> float_values;
    for (const auto& in : instrs) {
        if (in.arg1_type == TACType::Float) float_values.insert(in.arg1);
        if (in.arg2_type == TACType::Float) float_values.insert(in.arg2);
        if (in.result_type == TACType::Float) float_values.insert(in.result);
    }

    auto touch = [&](const std::string& name, int idx) {
        if (!isTemp(name) || float_values.count(name)) return;
        auto it = intervals.find(name);
        if (it == intervals.end()) intervals[name] = {name, idx, idx};
        else it->second.end = std::max(it->second.end, idx);
    };

    std::vector<int> call_positions;
    std::map<std::string, int> label_pos;
    for (size_t i = 0; i < instrs.size(); ++i) {
        const auto& in = instrs[i];
        if (in.op == "LABEL") { label_pos[in.result] = static_cast<int>(i); continue; }
        if (in.op == "GOTO") continue;
        touch(in.arg1, static_cast<int>(i));
        touch(in.arg2, static_cast<int>(i));
        if (in.op != "IF_FALSE" && in.op != "IF_TRUE") touch(in.result, static_cast<int>(i));
        if (in.op == "CALL") call_positions.push_back(static_cast<int>(i));
    }

    // A temporary that is live when control returns to a loop head must stay
    // live until the end of the loop (the back edge).
    bool grew = true;
    while (grew) {
        grew = false;
        for (size_t j = 0; j < instrs.size(); ++j) {
            const auto& in = instrs[j];
            if (in.op != "GOTO" && in.op != "IF_FALSE" && in.op != "IF_TRUE") continue;
            auto it = label_pos.find(in.result);
            if (it == label_pos.end() || it->second >= static_cast<int>(j)) continue;
            int head = it->second, tail = static_cast<int>(j);
            for (auto& kv : intervals) {
                Interval& iv = kv.second;
                if (iv.start < head && iv.end >= head && iv.end < tail) {
                    iv.end = tail;
                    grew = true;
                }
            }
        }
    }

    stats.temps_total = static_cast<int>(intervals.size());
    if (!use_regalloc) {
        for (auto& kv : intervals) spilled.insert(kv.first);
        return;
    }

    // A call can clobber every register, so temporaries live across one are spilled.
    std::vector<Interval> work;
    for (auto& kv : intervals) {
        const Interval& iv = kv.second;
        bool across_call = false;
        for (int c : call_positions)
            if (iv.start < c && c < iv.end) { across_call = true; break; }
        if (across_call) spilled.insert(iv.name);
        else work.push_back(iv);
    }

    std::sort(work.begin(), work.end(), [](const Interval& a, const Interval& b) {
        if (a.start != b.start) return a.start < b.start;
        return a.name < b.name;
    });

    const std::vector<std::string> pool = {
        "$t0", "$t1", "$t2", "$t3", "$t4", "$t5", "$t6", "$t7",
        "$s0", "$s1", "$s2", "$s3", "$s4", "$s5", "$s6", "$s7"};
    std::vector<std::string> free_regs(pool.rbegin(), pool.rend()); // back() = lowest
    std::vector<Interval> active;

    for (const Interval& cur : work) {
        // Expire intervals that ended before this one starts
        for (auto it = active.begin(); it != active.end();) {
            if (it->end < cur.start) {
                free_regs.push_back(reg_of[it->name]);
                it = active.erase(it);
            } else ++it;
        }

        if (!free_regs.empty()) {
            reg_of[cur.name] = free_regs.back();
            free_regs.pop_back();
            active.push_back(cur);
            continue;
        }

        // No register free: spill whichever interval ends last
        auto victim = std::max_element(active.begin(), active.end(),
            [](const Interval& a, const Interval& b) { return a.end < b.end; });
        if (victim != active.end() && victim->end > cur.end) {
            reg_of[cur.name] = reg_of[victim->name];
            reg_of.erase(victim->name);
            spilled.insert(victim->name);
            *victim = cur;
        } else {
            spilled.insert(cur.name);
        }
    }
}

std::string MIPSCodeGenerator::srcReg(const std::string& operand, const std::string& scratch,
                                      std::ostringstream& ss) {
    if (operand == "pakka" || operand == "topi") {
        ss << "    li " << scratch << ", " << (operand == "pakka" ? 1 : 0) << "\n";
        return scratch;
    }
    if (isNumber(operand)) {
        ss << "    li " << scratch << ", " << operand << "\n";
        return scratch;
    }
    if (isCharLiteral(operand)) {
        ss << "    li " << scratch << ", " << charValue(operand) << "\n";
        return scratch;
    }
    if (operand.size() >= 2 && operand.front() == '"' && operand.back() == '"') {
        ss << "    la " << scratch << ", " << string_literals.at(operand) << "\n";
        return scratch;
    }
    auto it = reg_of.find(operand);
    if (it != reg_of.end()) return it->second;
    const auto function = function_local_offsets.find(current_function);
    if (function != function_local_offsets.end()) {
        const auto local = function->second.find(operand);
        if (local != function->second.end()) {
            ss << "    lw " << scratch << ", " << local->second << "($fp)\n";
            return scratch;
        }
    }
    ss << "    lw " << scratch << ", " << operand << "\n";
    return scratch;
}

std::string MIPSCodeGenerator::dstReg(const std::string& result, const std::string& scratch) const {
    auto it = reg_of.find(result);
    return it != reg_of.end() ? it->second : scratch;
}

void MIPSCodeGenerator::finishDst(const std::string& result, const std::string& reg,
                                  std::ostringstream& ss) {
    if (reg_of.find(result) == reg_of.end()) {
        const auto function = function_local_offsets.find(current_function);
        if (function != function_local_offsets.end()) {
            const auto local = function->second.find(result);
            if (local != function->second.end()) {
                ss << "    sw " << reg << ", " << local->second << "($fp)\n";
                return;
            }
        }
        ss << "    sw " << reg << ", " << result << "\n";
    }
}

std::string MIPSCodeGenerator::generate(const std::vector<TACInstruction>& instrs) {
    stats = Stats{};
    collectData(instrs);
    allocateRegisters(instrs);
    std::ostringstream ss;

    ss << "# ========================================================\n";
    ss << "#  MIPS32 Assembly generated by YaarLang Compiler (yaarc)\n";
    ss << "#  Compatible with MARS 4.5 and SPIM Simulators\n";
    if (use_regalloc)
        ss << "#  Register allocation: linear scan ($t0-$t7, $s0-$s7)\n";
    else
        ss << "#  Register allocation: disabled (every value in memory)\n";
    ss << "# ========================================================\n\n";

    // Data section
    ss << ".data\n";
    ss << "newline: .asciiz \"\\n\"\n";
    ss << "bool_true: .asciiz \"pakka\"\n";
    ss << "bool_false: .asciiz \"topi\"\n";
    ss << "bounds_msg: .asciiz \"Runtime Error: array index out of bounds\\n\"\n";
    ss << "input_too_long_msg: .asciiz \"Runtime Error: string input exceeds the 256-byte buffer\\n\"\n";
    ss << "division_by_zero_msg: .asciiz \"Runtime Error: division by zero\\n\"\n";

    for (const auto& instr : instrs)
        if (instr.op == "READ" && instr.result_type == TACType::String)
            ss << "input_" << instr.result << ": .space 256\n";

    for (const auto& pair : string_literals) {
        ss << pair.second << ": .asciiz " << pair.first << "\n";
    }

    for (const auto& pair : array_sizes) {
        bool function_local = false;
        for (const auto& function : function_local_offsets)
            function_local = function_local || function.second.count(pair.first) != 0;
        function_local = function_local && !global_names.count(pair.first);
        if (function_local) continue;
        ss << pair.first << ": .space " << (pair.second * 4) << "\n";
    }

    for (const auto& var : declared_vars) {
        if (array_sizes.find(var) != array_sizes.end()) continue;
        bool function_local = false;
        for (const auto& function : function_local_offsets)
            function_local = function_local || function.second.count(var) != 0;
        if (function_local && !global_names.count(var)) continue;
        if (reg_of.find(var) != reg_of.end()) continue; // lives in a register
        const auto type = variable_types.find(var);
        if (type != variable_types.end() && type->second == TACType::Float) ss << var << ": .float 0.0\n";
        else ss << var << ": .word 0\n";
    }

    // Text section
    ss << "\n.text\n";
    ss << ".globl main\n\n";

    const std::string S0 = "$t8", S1 = "$t9";
    int param_index = 0;
    int compare_label = 0;
    std::unordered_map<std::string, size_t> function_param_counts;
    std::string scanning_function;
    for (const auto& instruction : instrs) {
        if (instruction.op == "LABEL") {
            if (instruction.result.rfind("func_", 0) == 0) scanning_function = instruction.result;
            else if (instruction.result.rfind("L_func_end_", 0) == 0) scanning_function.clear();
        } else if (!scanning_function.empty() && instruction.op == "RECEIVE") {
            function_param_counts[scanning_function] = std::max(function_param_counts[scanning_function],
                static_cast<size_t>(std::stoul(instruction.arg1.substr(3)) + 1));
        }
    }
    current_function.clear();

    auto localOffset = [&](const std::string& name) -> int {
        const auto function = function_local_offsets.find(current_function);
        if (function == function_local_offsets.end()) return -1;
        const auto local = function->second.find(name);
        return local == function->second.end() ? -1 : local->second;
    };

    auto storeFloat = [&](const std::string& name, const std::string& freg) {
        const int offset = localOffset(name);
        if (offset >= 0) ss << "    s.s " << freg << ", " << offset << "($fp)\n";
        else ss << "    s.s " << freg << ", " << name << "\n";
    };

    auto arrayBase = [&](const std::string& name, const std::string& reg) {
        const int offset = localOffset(name);
        if (offset >= 0) ss << "    addi " << reg << ", $fp, " << offset << "\n";
        else ss << "    la " << reg << ", " << name << "\n";
    };

    auto loadFloat = [&](const std::string& operand, TACType type, const std::string& freg) {
        if (isNumber(operand) && type != TACType::Float) {
            ss << "    li $t8, " << operand << "\n    mtc1 $t8, " << freg << "\n    cvt.s.w " << freg << ", " << freg << "\n";
        } else if (type == TACType::Float || operand.find('.') != std::string::npos) {
            if (isFloatLiteral(operand)) ss << "    li.s " << freg << ", " << operand << "\n";
            else {
                const int offset = localOffset(operand);
                if (offset >= 0) ss << "    l.s " << freg << ", " << offset << "($fp)\n";
                else ss << "    l.s " << freg << ", " << operand << "\n";
            }
        } else {
            const std::string reg = srcReg(operand, S0, ss);
            ss << "    mtc1 " << reg << ", " << freg << "\n    cvt.s.w " << freg << ", " << freg << "\n";
        }
    };

    for (const auto& instr : instrs) {
        if (instr.op == "LABEL") {
            ss << instr.result << ":\n";
            if (instr.result.rfind("func_", 0) == 0) {
                current_function = instr.result;
                const int frame_size = std::max(8, function_frame_sizes[current_function]);
                ss << "    addi $sp, $sp, -" << frame_size << "\n    sw $ra, 0($sp)\n"
                   << "    sw $fp, 4($sp)\n    move $fp, $sp\n";
                for (int offset = 8; offset < frame_size; offset += 4)
                    ss << "    sw $zero, " << offset << "($fp)\n";
            } else if (instr.result.rfind("L_func_end_", 0) == 0) current_function.clear();
            continue;
        }

        if (instr.op == "=" || instr.op == "ASSIGN") {
            if (instr.result_type == TACType::Float) {
                loadFloat(instr.arg1, instr.arg1_type, "$f0");
                storeFloat(instr.result, "$f0");
                continue;
            }
            std::string d = dstReg(instr.result, S0);
            if (!instr.arg1.empty() && instr.arg1.front() == '"') {
                ss << "    la " << d << ", " << string_literals[instr.arg1] << "\n";
            } else {
                std::string s = srcReg(instr.arg1, d, ss);
                if (s != d) ss << "    move " << d << ", " << s << "\n";
            }
            finishDst(instr.result, d, ss);
            continue;
        }

        // Unary minus: "-" with a single operand
        if (instr.op == "-" && instr.arg2.empty()) {
            if (instr.result_type == TACType::Float) {
                loadFloat(instr.arg1, instr.arg1_type, "$f0");
                ss << "    neg.s $f4, $f0\n";
                storeFloat(instr.result, "$f4");
                continue;
            }
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string d = dstReg(instr.result, S0);
            ss << "    sub " << d << ", $zero, " << a << "\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "+" || instr.op == "-" || instr.op == "*" ||
            instr.op == "/" || instr.op == "%") {
            if (instr.result_type == TACType::Float && instr.op != "%") {
                loadFloat(instr.arg1, instr.arg1_type, "$f0");
                loadFloat(instr.arg2, instr.arg2_type, "$f2");
                if (instr.op == "/") {
                    ss << "    mtc1 $zero, $f6\n    c.eq.s $f2, $f6\n    bc1t division_error\n";
                }
                const char* operation = instr.op == "+" ? "add.s" : instr.op == "-" ? "sub.s" :
                                        instr.op == "*" ? "mul.s" : "div.s";
                ss << "    " << operation << " $f4, $f0, $f2\n";
                storeFloat(instr.result, "$f4");
                continue;
            }
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string b = srcReg(instr.arg2, S1, ss);
            std::string d = dstReg(instr.result, S0);
            if (instr.op == "+") ss << "    add " << d << ", " << a << ", " << b << "\n";
            else if (instr.op == "-") ss << "    sub " << d << ", " << a << ", " << b << "\n";
            else if (instr.op == "*") ss << "    mul " << d << ", " << a << ", " << b << "\n";
            else if (instr.op == "/") ss << "    beqz " << b << ", division_error\n    div " << a << ", " << b << "\n    mflo " << d << "\n";
            else ss << "    beqz " << b << ", division_error\n    rem " << d << ", " << a << ", " << b << "\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "==" || instr.op == "!=" || instr.op == "<" ||
            instr.op == "<=" || instr.op == ">" || instr.op == ">=") {
            if (instr.arg1_type == TACType::Float || instr.arg2_type == TACType::Float) {
                const bool reversed = instr.op == ">" || instr.op == ">=";
                loadFloat(reversed ? instr.arg2 : instr.arg1,
                          reversed ? instr.arg2_type : instr.arg1_type, "$f0");
                loadFloat(reversed ? instr.arg1 : instr.arg2,
                          reversed ? instr.arg1_type : instr.arg2_type, "$f2");
                std::string condition = instr.op == "==" ? "eq" :
                    (instr.op == "<" || instr.op == ">") ? "lt" : "le";
                const std::string yes = "L_float_true_" + std::to_string(compare_label);
                const std::string done = "L_float_cmp_end_" + std::to_string(compare_label++);
                const bool invert = instr.op == "!=";
                ss << "    c." << condition << ".s $f0, $f2\n    " << (invert ? "bc1f " : "bc1t ") << yes
                   << "\n    li " << dstReg(instr.result, S0) << ", 0\n    j " << done << "\n"
                   << yes << ":\n    li " << dstReg(instr.result, S0) << ", 1\n" << done << ":\n";
                finishDst(instr.result, dstReg(instr.result, S0), ss);
                continue;
            }
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string b = srcReg(instr.arg2, S1, ss);
            std::string d = dstReg(instr.result, S0);
            std::string m = instr.op == "==" ? "seq" : instr.op == "!=" ? "sne" :
                            instr.op == "<" ? "slt" : instr.op == "<=" ? "sle" :
                            instr.op == ">" ? "sgt" : "sge";
            ss << "    " << m << " " << d << ", " << a << ", " << b << "\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "&&" || instr.op == "||") {
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string b = srcReg(instr.arg2, S1, ss);
            std::string d = dstReg(instr.result, S0);
            ss << "    " << (instr.op == "&&" ? "and" : "or") << " " << d << ", " << a << ", " << b << "\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "!") {
            std::string a = srcReg(instr.arg1, S0, ss);
            std::string d = dstReg(instr.result, S0);
            ss << "    xori " << d << ", " << a << ", 1\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "IF_FALSE") {
            std::string a = srcReg(instr.arg1, S0, ss);
            ss << "    beqz " << a << ", " << instr.result << "\n";
            continue;
        }

        if (instr.op == "IF_TRUE") {
            std::string a = srcReg(instr.arg1, S0, ss);
            ss << "    bnez " << a << ", " << instr.result << "\n";
            continue;
        }

        if (instr.op == "GOTO") {
            ss << "    j " << instr.result << "\n";
            continue;
        }

        if (instr.op == "PRINT") {
            if (!instr.arg1.empty() && instr.arg1.front() == '"') {
                ss << "    la $a0, " << string_literals[instr.arg1] << "\n";
                ss << "    li $v0, 4\n    syscall\n";
            } else if (instr.arg1_type == TACType::String) {
                std::string a = srcReg(instr.arg1, "$a0", ss);
                if (a != "$a0") ss << "    move $a0, " << a << "\n";
                ss << "    li $v0, 4\n    syscall\n";
            } else if (instr.arg1_type == TACType::Float) {
                loadFloat(instr.arg1, instr.arg1_type, "$f12");
                ss << "    li $v0, 2\n    syscall\n";
            } else if (instr.arg1_type == TACType::Character) {
                std::string a = srcReg(instr.arg1, "$a0", ss);
                if (a != "$a0") ss << "    move $a0, " << a << "\n";
                ss << "    li $v0, 11\n    syscall\n";
            } else if (instr.arg1_type == TACType::Boolean) {
                const std::string false_label = "L_bool_false_" + std::to_string(compare_label);
                const std::string end_label = "L_bool_end_" + std::to_string(compare_label++);
                const std::string a = srcReg(instr.arg1, "$t8", ss);
                ss << "    beqz " << a << ", " << false_label << "\n"
                   << "    la $a0, bool_true\n    li $v0, 4\n    syscall\n    j " << end_label << "\n"
                   << false_label << ":\n    la $a0, bool_false\n    li $v0, 4\n    syscall\n" << end_label << ":\n";
            } else {
                std::string a = srcReg(instr.arg1, "$a0", ss);
                if (a != "$a0") ss << "    move $a0, " << a << "\n";
                ss << "    li $v0, 1\n    syscall\n";
            }
            // print newline
            ss << "    la $a0, newline\n    li $v0, 4\n    syscall\n";
            continue;
        }

        if (instr.op == "READ") {
            if (instr.result_type == TACType::Float) {
                ss << "    li $v0, 6\n    syscall\n";
                storeFloat(instr.result, "$f0");
            } else if (instr.result_type == TACType::Character) {
                ss << "    li $v0, 12\n    syscall\n";
                finishDst(instr.result, "$v0", ss);
            } else if (instr.result_type == TACType::String) {
                ss << "    la $a0, input_" << instr.result << "\n    li $a1, 256\n"
                   << "    li $v0, 8\n    syscall\n    la $t8, input_" << instr.result
                   << "\n    move $t9, $t8\n    li $a2, 0\n"
                   << "L_string_length_" << compare_label << ":\n    lb $a3, 0($t9)\n    beqz $a3, L_string_length_ok_"
                   << compare_label << "\n    li $a1, 10\n    beq $a3, $a1, L_string_length_ok_" << compare_label
                   << "\n    addi $t9, $t9, 1\n    addi $a2, $a2, 1\n    li $a1, 255\n    blt $a2, $a1, L_string_length_"
                   << compare_label << "\n    beq $a2, $a1, L_string_length_" << compare_label
                   << "_limit\n    j string_input_too_long\nL_string_length_" << compare_label
                   << "_limit:\n    lb $a3, 0($t9)\n    beqz $a3, L_string_length_ok_" << compare_label
                   << "\n    j string_input_too_long\nL_string_length_ok_" << compare_label++
                   << ":\n";
                finishDst(instr.result, "$t8", ss);
            } else {
                ss << "    li $v0, 5\n    syscall\n";
                if (instr.result_type == TACType::Boolean) ss << "    sne $v0, $v0, $zero\n";
                std::string d = dstReg(instr.result, "$v0");
                if (d != "$v0") ss << "    move " << d << ", $v0\n";
                finishDst(instr.result, d, ss);
            }
            continue;
        }

        if (instr.op == "ARRAY_STORE") {
            std::string idx = srcReg(instr.arg2, S1, ss); // index
            ss << "    bltz " << idx << ", bounds_error\n    li $a3, " << array_sizes[instr.arg1]
               << "\n    bge " << idx << ", $a3, bounds_error\n";
            ss << "    sll " << S1 << ", " << idx << ", 2\n";
            arrayBase(instr.arg1, "$a3");
            ss << "    addu $a3, $a3, " << S1 << "\n";
            if (instr.result_type == TACType::Float) {
                loadFloat(instr.result, instr.arg1_type, "$f0");
                ss << "    s.s $f0, 0($a3)\n";
            } else {
                std::string v = srcReg(instr.result, S0, ss);
                ss << "    sw " << v << ", 0($a3)\n";
            }
            continue;
        }

        if (instr.op == "ARRAY_LOAD") {
            std::string idx = srcReg(instr.arg2, S1, ss);
            ss << "    bltz " << idx << ", bounds_error\n    li $a3, " << array_sizes[instr.arg1]
               << "\n    bge " << idx << ", $a3, bounds_error\n";
            ss << "    sll " << S1 << ", " << idx << ", 2\n";
            arrayBase(instr.arg1, "$a3");
            ss << "    addu $a3, $a3, " << S1 << "\n";
            if (instr.result_type == TACType::Float) {
                ss << "    l.s $f0, 0($a3)\n";
                storeFloat(instr.result, "$f0");
                continue;
            }
            std::string d = dstReg(instr.result, S0);
            ss << "    lw " << d << ", 0($a3)\n";
            finishDst(instr.result, d, ss);
            continue;
        }

        if (instr.op == "PARAM") {
            std::string a;
            if (instr.result_type == TACType::Float) {
                loadFloat(instr.arg1, instr.arg1_type, "$f0");
                ss << "    mfc1 $t8, $f0\n";
                a = "$t8";
            } else a = srcReg(instr.arg1, S0, ss);
            // first four arguments travel in $a0-$a3
            if (param_index < 4) {
                ss << "    move $a" << param_index << ", " << a << "\n";
            } else {
                ss << "    addi $sp, $sp, -4\n    sw " << a << ", 0($sp)\n";
            }
            param_index++;
            continue;
        }

        if (instr.op == "RECEIVE") {
            int k = std::stoi(instr.arg1.substr(3));
            if (k < 4) {
                finishDst(instr.result, "$a" + std::to_string(k), ss);
            } else {
                const size_t count = function_param_counts[current_function];
                const size_t from_top = count > static_cast<size_t>(k + 1) ? count - 1 - static_cast<size_t>(k) : 0;
                const int frame_size = std::max(8, function_frame_sizes[current_function]);
                ss << "    lw $t8, " << (frame_size + 4 * from_top) << "($fp)\n";
                finishDst(instr.result, "$t8", ss);
            }
            continue;
        }

        if (instr.op == "CALL") {
            param_index = 0;
            ss << "    jal " << instr.arg1 << "\n";
            const int arg_count = std::stoi(instr.arg2);
            if (arg_count > 4) ss << "    addi $sp, $sp, " << ((arg_count - 4) * 4) << "\n";
            if (!instr.result.empty()) {
                if (instr.result_type == TACType::Float) storeFloat(instr.result, "$f0");
                else {
                    std::string d = dstReg(instr.result, "$v0");
                    if (d != "$v0") ss << "    move " << d << ", $v0\n";
                    finishDst(instr.result, d, ss);
                }
            }
            continue;
        }

        if (instr.op == "RETURN") {
            if (!instr.arg1.empty()) {
                if (instr.result_type == TACType::Float) {
                    loadFloat(instr.arg1, instr.arg1_type, "$f0");
                } else {
                    std::string a = srcReg(instr.arg1, "$v0", ss);
                    if (a != "$v0") ss << "    move $v0, " << a << "\n";
                }
            }
            if (!current_function.empty()) {
                const int frame_size = std::max(8, function_frame_sizes[current_function]);
                ss << "    lw $ra, 0($fp)\n    lw $t8, 4($fp)\n"
                   << "    addi $sp, $fp, " << frame_size << "\n    move $fp, $t8\n";
            }
            ss << "    jr $ra\n";
            continue;
        }
    }

    // Program exit syscall
    ss << "    li $v0, 10\n    syscall\n";
    ss << "bounds_error:\n    la $a0, bounds_msg\n    li $v0, 4\n    syscall\n"
       << "    li $v0, 10\n    syscall\n";
    ss << "string_input_too_long:\n    la $a0, input_too_long_msg\n    li $v0, 4\n    syscall\n"
       << "    li $v0, 10\n    syscall\n";
    ss << "division_error:\n    la $a0, division_by_zero_msg\n    li $v0, 4\n    syscall\n"
       << "    li $v0, 10\n    syscall\n";

    std::string out = ss.str();
    computeStats(out);
    stats.pre_peephole_instr_count = stats.instr_count;
    stats.pre_peephole_cost = stats.cost;
    out = applyTargetPeepholes(out);
    computeStats(out);
    return out;
}

std::string MIPSCodeGenerator::applyTargetPeepholes(const std::string& asm_code) {
    std::vector<std::string> lines;
    std::istringstream input(asm_code);
    std::string line;
    while (std::getline(input, line)) lines.push_back(line);

    std::vector<bool> remove(lines.size(), false);
    for (size_t i = 0; i < lines.size(); ++i) {
        std::istringstream instruction(lines[i]);
        std::string mnemonic, destination, source;
        instruction >> mnemonic >> destination;
        if (mnemonic == "move") {
            instruction >> source;
            if (!destination.empty() && destination.back() == ',') destination.pop_back();
            if (!source.empty() && destination == source) {
                remove[i] = true;
                ++stats.self_moves_removed;
            }
        } else if (mnemonic == "j") {
            size_t next = i + 1;
            while (next < lines.size()) {
                const size_t first = lines[next].find_first_not_of(" \t");
                if (first != std::string::npos && lines[next][first] != '#') break;
                ++next;
            }
            std::string target;
            instruction.clear();
            instruction.str(lines[i]);
            instruction >> mnemonic >> target;
            if (next < lines.size()) {
                const size_t first = lines[next].find_first_not_of(" \t");
                if (first != std::string::npos && lines[next].substr(first) == target + ":") {
                    remove[i] = true;
                    ++stats.fallthrough_jumps_removed;
                }
            }
        }
    }

    std::ostringstream output;
    for (size_t i = 0; i < lines.size(); ++i)
        if (!remove[i]) output << lines[i] << '\n';
    return output.str();
}

// ---------------------------------------------------------------------------
// Static instruction cost model
//   1 : register-only ALU ops, li, move, shifts, set-on-compare, jumps/branches, syscall
//   2 : instructions that touch memory (lw, sw, la) and jal
//   3 : mul
//   6 : div, rem
// ---------------------------------------------------------------------------
int MIPSCodeGenerator::instructionCost(const std::string& m) {
    if (m == "lw" || m == "sw" || m == "la" || m == "jal") return 2;
    if (m == "mul") return 3;
    if (m == "div" || m == "rem") return 6;
    return 1;
}

void MIPSCodeGenerator::computeStats(const std::string& asm_code) {
    stats.instr_count = 0;
    stats.cost = 0;

    std::istringstream in(asm_code);
    std::string line;
    bool in_text = false;
    while (std::getline(in, line)) {
        size_t b = line.find_first_not_of(" \t");
        if (b == std::string::npos) continue;
        line = line.substr(b);
        if (line[0] == '#') continue;
        if (line == ".text") { in_text = true; continue; }
        if (!in_text || line[0] == '.' || line.back() == ':') continue;
        std::string mnemonic = line.substr(0, line.find_first_of(" \t"));
        stats.instr_count++;
        stats.cost += instructionCost(mnemonic);
    }

    stats.temps_spilled = static_cast<int>(spilled.size());
    stats.temps_in_regs = static_cast<int>(reg_of.size());
    std::set<std::string> used;
    for (const auto& kv : reg_of) used.insert(kv.second);
    stats.regs_used = static_cast<int>(used.size());
}

void MIPSCodeGenerator::printMIPS(const std::string& asm_code) const {
    std::cout << "\n========================================================" << std::endl;
    std::cout << "         MIPS32 TARGET ASSEMBLY CODE (.asm)             " << std::endl;
    std::cout << "========================================================" << std::endl;
    std::cout << asm_code << std::endl;
}

void MIPSCodeGenerator::printReport(const Stats& baseline) const {
    std::cout << "\n========================================================" << std::endl;
    std::cout << "   REGISTER ALLOCATION & INSTRUCTION COST REPORT        " << std::endl;
    std::cout << "========================================================" << std::endl;
    std::cout << "Allocator: linear scan, pool = $t0-$t7, $s0-$s7 ($t8/$t9 = scratch)" << std::endl;
    std::cout << "Temporaries: " << stats.temps_total
              << "   in registers: " << stats.temps_in_regs
              << "   spilled to memory: " << stats.temps_spilled
              << "   registers used: " << stats.regs_used << std::endl;

    if (!reg_of.empty()) {
        std::cout << "\nRegister assignment (temporary -> register):" << std::endl;
        int col = 0;
        for (const auto& kv : reg_of) {
            std::cout << "  " << std::left << std::setw(6) << kv.first << "-> " << std::setw(5) << kv.second;
            if (++col % 4 == 0) std::cout << std::endl;
        }
        if (col % 4 != 0) std::cout << std::endl;
    }
    if (!spilled.empty()) {
        std::cout << "Spilled: ";
        for (const auto& s : spilled) std::cout << s << " ";
        std::cout << std::endl;
    }

    std::cout << "\nCost model: reg-only op/li/move/branch = 1, lw/sw/la/jal = 2, mul = 3, div/rem = 6" << std::endl;
    std::cout << "MIPS target peepholes: " << stats.self_moves_removed << " self-moves, "
              << stats.fallthrough_jumps_removed << " jumps to the next label removed" << std::endl;
    std::cout << "Before target peepholes: " << stats.pre_peephole_instr_count << " instructions, cost "
              << stats.pre_peephole_cost << std::endl;
    std::cout << "After target peepholes:  " << stats.instr_count << " instructions, cost "
              << stats.cost << std::endl;
    std::cout << "--------------------------------------------------------" << std::endl;
    std::cout << std::left << std::setw(28) << "" << std::setw(14) << "No reg-alloc" << "With reg-alloc" << std::endl;
    std::cout << std::setw(28) << "Static instruction count" << std::setw(14) << baseline.instr_count << stats.instr_count << std::endl;
    std::cout << std::setw(28) << "Static instruction cost" << std::setw(14) << baseline.cost << stats.cost << std::endl;
    if (baseline.cost > 0) {
        double saving = 100.0 * (baseline.cost - stats.cost) / baseline.cost;
        std::cout << "Cost reduction from register allocation: "
                  << std::fixed << std::setprecision(2) << saving << " %" << std::endl;
    }
}
