#include "vm_engine.h"
#include <iostream>
#include <cctype>
#include <sstream>
#include <stdexcept>

namespace {
std::string decodeQuotedText(const std::string& text) {
    std::string decoded;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 >= text.size()) {
            decoded += text[i];
            continue;
        }
        switch (text[++i]) {
            case 'n': decoded += '\n'; break;
            case 't': decoded += '\t'; break;
            case 'r': decoded += '\r'; break;
            case '0': decoded += '\0'; break;
            case '\\': decoded += '\\'; break;
            case '\'': decoded += '\''; break;
            case '"': decoded += '"'; break;
            default: decoded += text[i]; break;
        }
    }
    return decoded;
}
}

std::string VMValue::toString() const {
    if (type == NUMBER) return std::to_string(int_val);
    if (type == FLOAT) return std::to_string(float_val);
    if (type == STRING) return str_val;
    if (type == BOOL) return bool_val ? "pakka" : "topi";
    if (type == CHAR) return std::string(1, char_val);
    return "nil";
}

bool VMValue::isTrue() const {
    if (type == BOOL) return bool_val;
    if (type == NUMBER) return int_val != 0;
    if (type == FLOAT) return float_val != 0.0;
    return false;
}

bool VMEngine::isLiteral(const std::string& s) const {
    if (s.empty()) return false;
    if (s.front() == '"' && s.back() == '"') return true;
    if (s.front() == '\'' && s.back() == '\'') return true;
    size_t start = (s[0] == '-' || s[0] == '+') ? 1 : 0;
    if (start == s.length()) return false;
    bool has_digit = false;
    bool has_dot = false;
    for (size_t i = start; i < s.length(); ++i) {
        if (s[i] == '.') {
            if (has_dot) return false;
            has_dot = true;
        } else if (std::isdigit(s[i])) {
            has_digit = true;
        } else {
            return false;
        }
    }
    return has_digit;
}

VMValue VMEngine::resolve(const std::string& operand) {
    if (operand.empty()) return VMValue();

    // String literal
    if (operand.front() == '"' && operand.back() == '"') {
        return VMValue(decodeQuotedText(operand.substr(1, operand.length() - 2)));
    }
    // Char literal
    if (operand.front() == '\'' && operand.back() == '\'') {
        const std::string decoded = decodeQuotedText(operand.substr(1, operand.length() - 2));
        return VMValue(decoded.empty() ? '\0' : decoded.front());
    }
    if (operand == "pakka") return VMValue(true);
    if (operand == "topi") return VMValue(false);
    // Number / Float literal
    if (isLiteral(operand)) {
        if (operand.find('.') != std::string::npos) {
            return VMValue(std::stod(operand));
        }
        return VMValue(std::stoll(operand));
    }

    // Lookup variable in memory
    auto it = memory.find(operand);
    if (it != memory.end()) {
        return it->second;
    }
    return VMValue(0LL); // Default 0
}

void VMEngine::execute(const std::vector<TACInstruction>& instrs) {
    memory.clear();
    arrays.clear();
    label_to_pc.clear();
    while (!call_stack.empty()) call_stack.pop();
    param_buffer.clear();
    args_stack.clear();
    activation_records.clear();
    runtime_error = false;

    auto coerce = [](VMValue value, TACType target) {
        if (target == TACType::Float && value.type == VMValue::NUMBER) {
            return VMValue(static_cast<double>(static_cast<float>(value.int_val)));
        }
        if (target == TACType::Float && value.type == VMValue::FLOAT) {
            return VMValue(static_cast<double>(static_cast<float>(value.float_val)));
        }
        if (target == TACType::Number && value.type == VMValue::FLOAT) {
            return VMValue(static_cast<long long>(value.float_val));
        }
        return value;
    };

    std::cout << "\n========================================================" << std::endl;
    std::cout << "         YAARLANG RUNTIME VM EXECUTION OUTPUT           " << std::endl;
    std::cout << "========================================================" << std::endl;

    // First pass: Index all labels
    for (size_t i = 0; i < instrs.size(); ++i) {
        if (instrs[i].op == "LABEL") {
            label_to_pc[instrs[i].result] = i;
        }
    }

    std::unordered_map<std::string, std::unordered_set<std::string>> function_locals;
    std::string current_function;
    for (const auto& instruction : instrs) {
        if (instruction.op == "LABEL") {
            if (instruction.result.rfind("func_", 0) == 0) current_function = instruction.result;
            else if (!current_function.empty() && instruction.result.rfind("L_func_end_", 0) == 0)
                current_function.clear();
            continue;
        }
        if (current_function.empty()) continue;
        if (instruction.op == "LOCAL" || instruction.op == "RECEIVE" ||
            instruction.op == "ALLOC_ARRAY" ||
            (!instruction.result.empty() && instruction.result.front() == 't' &&
             std::isdigit(static_cast<unsigned char>(instruction.result.size() > 1 ? instruction.result[1] : '\0')))) {
            if (!instruction.result.empty()) function_locals[current_function].insert(instruction.result);
        }
        if (instruction.op == "ARRAY_STORE") function_locals[current_function].insert(instruction.arg1);
    }

    size_t pc = 0;
    while (pc < instrs.size()) {
        const auto& instr = instrs[pc];

        if (instr.op == "LABEL") {
            pc++;
            continue;
        }

        if (instr.op == "=" || instr.op == "ASSIGN") {
            memory[instr.result] = coerce(resolve(instr.arg1), instr.result_type);
            pc++;
            continue;
        }

        // Unary minus: "-" with a single operand
        if (instr.op == "-" && instr.arg2.empty()) {
            VMValue v = resolve(instr.arg1);
            if (v.type == VMValue::FLOAT) memory[instr.result] = VMValue(-v.float_val);
            else memory[instr.result] = VMValue(static_cast<long long>(-v.int_val));
            pc++;
            continue;
        }

        if (instr.op == "+" || instr.op == "-" || instr.op == "*" ||
            instr.op == "/" || instr.op == "%") {
            VMValue v1 = coerce(resolve(instr.arg1), instr.arg1_type);
            VMValue v2 = coerce(resolve(instr.arg2), instr.arg2_type);

            if (v1.type == VMValue::STRING && v2.type == VMValue::STRING && instr.op == "+") {
                memory[instr.result] = VMValue(v1.str_val + v2.str_val);
            } else if (v1.type == VMValue::FLOAT || v2.type == VMValue::FLOAT) {
                double n1 = (v1.type == VMValue::FLOAT) ? v1.float_val : (double)v1.int_val;
                double n2 = (v2.type == VMValue::FLOAT) ? v2.float_val : (double)v2.int_val;
                double res = 0.0;
                if (instr.op == "+") res = n1 + n2;
                else if (instr.op == "-") res = n1 - n2;
                else if (instr.op == "*") res = n1 * n2;
                else if (instr.op == "/" && n2 != 0.0) res = n1 / n2;
                else if (instr.op == "/") {
                    std::cerr << "Runtime Error: division by zero at TAC instruction " << pc << "." << std::endl;
                    runtime_error = true;
                    return;
                }
                memory[instr.result] = instr.result_type == TACType::Float
                    ? VMValue(static_cast<double>(static_cast<float>(res))) : VMValue(res);
            } else {
                long long n1 = v1.int_val;
                long long n2 = v2.int_val;
                long long res = 0;
                if (instr.op == "+") res = n1 + n2;
                else if (instr.op == "-") res = n1 - n2;
                else if (instr.op == "*") res = n1 * n2;
                else if (instr.op == "/" && n2 != 0) res = n1 / n2;
                else if (instr.op == "/") {
                    std::cerr << "Runtime Error: division by zero at TAC instruction " << pc << "." << std::endl;
                    runtime_error = true;
                    return;
                }
                else if (instr.op == "%" && n2 != 0) res = n1 % n2;
                else if (instr.op == "%") {
                    std::cerr << "Runtime Error: modulo by zero at TAC instruction " << pc << "." << std::endl;
                    runtime_error = true;
                    return;
                }
                memory[instr.result] = VMValue(res);
            }
            pc++;
            continue;
        }

        if (instr.op == "==" || instr.op == "!=" || instr.op == "<" ||
            instr.op == "<=" || instr.op == ">" || instr.op == ">=") {
            VMValue v1 = coerce(resolve(instr.arg1), instr.arg1_type);
            VMValue v2 = coerce(resolve(instr.arg2), instr.arg2_type);
            bool res = false;

            if (v1.type == VMValue::STRING && v2.type == VMValue::STRING) {
                if (instr.op == "==") res = (v1.str_val == v2.str_val);
                else if (instr.op == "!=") res = (v1.str_val != v2.str_val);
            } else {
                double n1 = (v1.type == VMValue::FLOAT) ? v1.float_val : (double)v1.int_val;
                double n2 = (v2.type == VMValue::FLOAT) ? v2.float_val : (double)v2.int_val;
                if (instr.op == "==") res = (n1 == n2);
                else if (instr.op == "!=") res = (n1 != n2);
                else if (instr.op == "<") res = (n1 < n2);
                else if (instr.op == "<=") res = (n1 <= n2);
                else if (instr.op == ">") res = (n1 > n2);
                else if (instr.op == ">=") res = (n1 >= n2);
            }
            memory[instr.result] = VMValue(res);
            pc++;
            continue;
        }

        if (instr.op == "&&" || instr.op == "||") {
            bool b1 = resolve(instr.arg1).isTrue();
            bool b2 = resolve(instr.arg2).isTrue();
            bool res = (instr.op == "&&") ? (b1 && b2) : (b1 || b2);
            memory[instr.result] = VMValue(res);
            pc++;
            continue;
        }

        if (instr.op == "!") {
            bool b = resolve(instr.arg1).isTrue();
            memory[instr.result] = VMValue(!b);
            pc++;
            continue;
        }

        if (instr.op == "GOTO") {
            pc = label_to_pc[instr.result];
            continue;
        }

        if (instr.op == "IF_FALSE") {
            if (!resolve(instr.arg1).isTrue()) {
                pc = label_to_pc[instr.result];
            } else {
                pc++;
            }
            continue;
        }

        if (instr.op == "IF_TRUE") {
            if (resolve(instr.arg1).isTrue()) {
                pc = label_to_pc[instr.result];
            } else {
                pc++;
            }
            continue;
        }

        if (instr.op == "PRINT") {
            std::cout << coerce(resolve(instr.arg1), instr.arg1_type).toString() << std::endl;
            pc++;
            continue;
        }

        if (instr.op == "READ") {
            std::cout << "Input > ";
            std::string input_str;
            if (!std::getline(std::cin, input_str)) {
                std::cerr << "Runtime Error: unable to read input for '" << instr.result << "'." << std::endl;
                runtime_error = true;
                return;
            }
            try {
                switch (instr.result_type) {
                    case TACType::Number: {
                        size_t used = 0;
                        long long value = std::stoll(input_str, &used);
                        if (used != input_str.size()) throw std::invalid_argument("trailing characters");
                        memory[instr.result] = VMValue(value);
                        break;
                    }
                    case TACType::Float: {
                        size_t used = 0;
                        double value = std::stod(input_str, &used);
                        if (used != input_str.size()) throw std::invalid_argument("trailing characters");
                        memory[instr.result] = VMValue(static_cast<double>(static_cast<float>(value)));
                        break;
                    }
                    case TACType::Character:
                        if (input_str.size() != 1) throw std::invalid_argument("expected one character");
                        memory[instr.result] = VMValue(input_str.front());
                        break;
                    case TACType::String:
                        if (input_str.size() > 255) throw std::length_error("maximum string input is 255 bytes");
                        memory[instr.result] = VMValue(input_str);
                        break;
                    case TACType::Boolean:
                        {
                            size_t used = 0;
                            const long long value = std::stoll(input_str, &used);
                            if (used != input_str.size()) throw std::invalid_argument("expected an integer boolean value");
                            memory[instr.result] = VMValue(value != 0);
                        }
                        break;
                    default:
                        throw std::invalid_argument("unsupported or unknown input type");
                }
            } catch (const std::exception& error) {
                std::cerr << "Runtime Error: invalid input for '" << instr.result << "': " << error.what() << "." << std::endl;
                runtime_error = true;
                return;
            }
            pc++;
            continue;
        }

        if (instr.op == "ALLOC_ARRAY") {
            int sz = std::stoi(instr.arg1);
            arrays[instr.result] = std::vector<VMValue>(sz, VMValue(0LL));
            pc++;
            continue;
        }

        if (instr.op == "ARRAY_STORE") {
            const long long raw_index = resolve(instr.arg2).int_val;
            const auto array = arrays.find(instr.arg1);
            if (array == arrays.end() || raw_index < 0 || static_cast<size_t>(raw_index) >= array->second.size()) {
                std::cerr << "Runtime Error: array index out of bounds for '" << instr.arg1 << "'." << std::endl;
                runtime_error = true;
                return;
            }
            array->second[static_cast<size_t>(raw_index)] = coerce(resolve(instr.result), instr.result_type);
            pc++;
            continue;
        }

        if (instr.op == "ARRAY_LOAD") {
            const long long raw_index = resolve(instr.arg2).int_val;
            const auto array = arrays.find(instr.arg1);
            if (array == arrays.end() || raw_index < 0 || static_cast<size_t>(raw_index) >= array->second.size()) {
                std::cerr << "Runtime Error: array index out of bounds for '" << instr.arg1 << "'." << std::endl;
                runtime_error = true;
                return;
            }
            memory[instr.result] = coerce(array->second[static_cast<size_t>(raw_index)], instr.result_type);
            pc++;
            continue;
        }

        if (instr.op == "PARAM") {
            param_buffer.push_back(coerce(resolve(instr.arg1), instr.result_type));
            pc++;
            continue;
        }

        if (instr.op == "RECEIVE") {
            size_t idx = std::stoul(instr.arg1.substr(3));
            if (!args_stack.empty() && idx < args_stack.back().size()) {
                memory[instr.result] = coerce(args_stack.back()[idx], instr.result_type);
            } else {
                memory[instr.result] = VMValue(0LL);
            }
            pc++;
            continue;
        }

        if (instr.op == "CALL") {
            ActivationRecord frame;
            const auto locals = function_locals.find(instr.arg1);
            if (locals != function_locals.end()) {
                for (const auto& name : locals->second) {
                    if (arrays.find(name) != arrays.end()) {
                        frame.array_names.insert(name);
                        frame.saved_arrays.emplace(name, arrays.at(name));
                    } else if (memory.find(name) != memory.end()) {
                        frame.memory_names.insert(name);
                        frame.saved_memory.emplace(name, memory.at(name));
                    }
                }
                // Names that do not exist yet must be erased when this call returns.
                for (const auto& name : locals->second) {
                    if (arrays.find(name) == arrays.end()) frame.array_names.insert(name);
                    if (memory.find(name) == memory.end()) frame.memory_names.insert(name);
                }
            }
            activation_records.push_back(std::move(frame));
            args_stack.push_back(param_buffer);
            param_buffer.clear();
            call_stack.push(pc + 1);
            pc = label_to_pc[instr.arg1];
            continue;
        }

        if (instr.op == "RETURN") {
            if (!instr.arg1.empty()) {
                return_register = resolve(instr.arg1);
            }
            if (call_stack.empty()) {
                break; // main return / exit
            }
            size_t return_pc = call_stack.top();
            call_stack.pop();
            if (!args_stack.empty()) args_stack.pop_back();
            if (!activation_records.empty()) {
                const ActivationRecord& frame = activation_records.back();
                for (const auto& name : frame.memory_names) {
                    const auto saved = frame.saved_memory.find(name);
                    if (saved == frame.saved_memory.end()) memory.erase(name);
                    else memory[name] = saved->second;
                }
                for (const auto& name : frame.array_names) {
                    const auto saved = frame.saved_arrays.find(name);
                    if (saved == frame.saved_arrays.end()) arrays.erase(name);
                    else arrays[name] = saved->second;
                }
                activation_records.pop_back();
            }
            // Assign return value to call target
            if (return_pc > 0 && instrs[return_pc - 1].op == "CALL" && !instrs[return_pc - 1].result.empty()) {
                const auto& call = instrs[return_pc - 1];
                memory[call.result] = coerce(return_register, call.result_type);
            }
            pc = return_pc;
            continue;
        }

        pc++;
    }

    std::cout << "========================================================\n" << std::endl;
}
