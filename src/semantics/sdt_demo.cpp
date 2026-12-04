#include "sdt_demo.h"
#include "../frontend/lr_generator.h"
#include <cctype>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace {

struct Value {
    bool is_float = false;
    bool is_bool = false;
    long long i = 0;
    double d = 0.0;
    bool b = false;
    bool error = false;
    std::string text() const {
        std::ostringstream os;
        if (is_bool) os << (b ? "pakka" : "topi") << ":bool";
        else if (is_float) os << d << ":float";
        else os << i << ":number";
        return os.str();
    }
    double asDouble() const { return is_float ? d : static_cast<double>(i); }
};

Value parseValue(const std::string& s) {
    Value v;
    size_t colon = s.rfind(':');
    std::string num = s.substr(0, colon);
    const std::string type = colon == std::string::npos ? "number" : s.substr(colon + 1);
    v.is_bool = type == "bool";
    v.is_float = type == "float";
    if (v.is_bool) v.b = num == "pakka";
    else if (v.is_float) v.d = std::stod(num);
    else v.i = std::stoll(num);
    return v;
}

Value lexemeValue(const std::string& lexeme) {
    Value v;
    if (lexeme == "pakka" || lexeme == "topi") { v.is_bool = true; v.b = lexeme == "pakka"; }
    else if (lexeme.find('.') != std::string::npos) { v.is_float = true; v.d = std::stod(lexeme); }
    else v.i = std::stoll(lexeme);
    return v;
}

// result of  a op b  with int -> float conversion; sets `conv` when a conversion happened
Value apply(char op, const Value& a, const Value& b, bool* conv, std::string* err) {
    Value r;
    bool f = a.is_float || b.is_float;
    if (f && (a.is_float != b.is_float) && conv) *conv = true;
    if (f) {
        r.is_float = true;
        double x = a.asDouble(), y = b.asDouble();
        switch (op) {
            case '+': r.d = x + y; break;
            case '-': r.d = x - y; break;
            case '*': r.d = x * y; break;
            case '/': if (y == 0) { *err = "division by zero"; r.error = true; } else r.d = x / y; break;
            case '%': if (y == 0) { *err = "division by zero"; r.error = true; } else r.d = std::fmod(x, y); break;
        }
    } else {
        switch (op) {
            case '+': r.i = a.i + b.i; break;
            case '-': r.i = a.i - b.i; break;
            case '*': r.i = a.i * b.i; break;
            case '/': if (b.i == 0) { *err = "division by zero"; r.error = true; } else r.i = a.i / b.i; break;
            case '%': if (b.i == 0) { *err = "division by zero"; r.error = true; } else r.i = a.i % b.i; break;
        }
    }
    return r;
}

Value applyFull(const std::string& op, const Value& a, const Value& b,
                bool* conv, std::string* err) {
    if (op == "+" || op == "-" || op == "*" || op == "/" || op == "%") {
        if (a.is_bool || b.is_bool || (op == "%" && (a.is_float || b.is_float))) {
            *err = op == "%" ? "modulus requires integer operands" : "arithmetic operators require numeric operands";
            Value result; result.error = true; return result;
        }
        return apply(op[0], a, b, conv, err);
    }
    Value result;
    if (op == "&&" || op == "||") {
        if (!a.is_bool || !b.is_bool) {
            *err = "logical operators require boolean operands";
            result.error = true; return result;
        }
        result.is_bool = true;
        result.b = op == "&&" ? (a.b && b.b) : (a.b || b.b);
        return result;
    }
    if (op == "==" || op == "!=" || op == "<" || op == "<=" || op == ">" || op == ">=") {
        if (a.is_bool != b.is_bool || ((op != "==" && op != "!=") && (a.is_bool || b.is_bool))) {
            *err = "comparison operands have incompatible types";
            result.error = true; return result;
        }
        if (!a.is_bool && !b.is_bool && a.is_float != b.is_float && conv) *conv = true;
        result.is_bool = true;
        const double left = a.is_bool ? 0.0 : a.asDouble(), right = b.is_bool ? 0.0 : b.asDouble();
        const bool equal = a.is_bool && b.is_bool ? a.b == b.b : left == right;
        if (op == "==") result.b = equal;
        else if (op == "!=") result.b = !equal;
        else if (op == "<") result.b = left < right;
        else if (op == "<=") result.b = left <= right;
        else if (op == ">") result.b = left > right;
        else result.b = left >= right;
        return result;
    }
    *err = "unsupported operator '" + op + "'";
    result.error = true;
    return result;
}

struct Tok { std::string kind, lexeme; };

bool tokenize(const std::string& s, std::vector<Tok>& out, std::string* err) {
    for (size_t i = 0; i < s.size();) {
        char c = s[i];
        if (std::isspace(static_cast<unsigned char>(c))) { ++i; continue; }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
            if (j + 1 < s.size() && s[j] == '.' && std::isdigit(static_cast<unsigned char>(s[j + 1]))) {
                ++j;
                while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) ++j;
            }
            out.push_back({"num", s.substr(i, j - i)});
            i = j;
        } else if (std::isalpha(static_cast<unsigned char>(c))) {
            size_t j = i + 1;
            while (j < s.size() && std::isalpha(static_cast<unsigned char>(s[j]))) ++j;
            const std::string word = s.substr(i, j - i);
            if (word != "pakka" && word != "topi") {
                *err = "unexpected identifier '" + word + "'";
                return false;
            }
            out.push_back({"bool", word});
            i = j;
        } else if (std::string("+-*/%()!<>=&|").find(c) != std::string::npos) {
            size_t j = i + 1;
            if (j < s.size() && ((c == '=' && s[j] == '=') || (c == '!' && s[j] == '=') ||
                (c == '<' && s[j] == '=') || (c == '>' && s[j] == '=') ||
                (c == '&' && s[j] == '&') || (c == '|' && s[j] == '|'))) ++j;
            const std::string op = s.substr(i, j - i);
            if (op == "&" || op == "|") {
                *err = "expected doubled logical operator near '" + op + "'";
                return false;
            }
            out.push_back({op, op});
            i = j;
        } else {
            *err = std::string("unexpected character '") + c + "'";
            return false;
        }
    }
    return true;
}

// ------------------------- L-attributed (top-down) evaluation --------------------
class TopDown {
public:
    TopDown(const std::vector<Tok>& t, std::ostream& o) : toks(t), os(o) {}
    bool run(Value* result, std::string* err) {
        Value v = E(0);
        if (failed) { *err = message; return false; }
        if (pos != toks.size()) { *err = "unexpected '" + toks[pos].lexeme + "' after the expression"; return false; }
        *result = v;
        return true;
    }

private:
    const std::vector<Tok>& toks;
    std::ostream& os;
    size_t pos = 0;
    bool failed = false;
    std::string message;

    bool at(const char* k) const { return pos < toks.size() && toks[pos].kind == k; }
    std::string pad(int d) const { return std::string(static_cast<size_t>(d) * 2, ' '); }
    void fail(const std::string& m) { if (!failed) { failed = true; message = m; } }

    // E -> T E'      { E'.inh = T.val ; E.val = E'.syn }
    Value E(int d) {
        os << pad(d) << "E -> T E'\n";
        Value t = T(d + 1);
        if (failed) return t;
        os << pad(d) << "E'.inh = T.val = " << t.text() << "\n";
        Value r = Eprime(t, d + 1);
        os << pad(d) << "E.val = E'.syn = " << r.text() << "\n";
        return r;
    }
    // E' -> + T E'1  { E'1.inh = E'.inh + T.val ; E'.syn = E'1.syn }
    //     | - T E'1  { ... }
    //     | eps      { E'.syn = E'.inh }
    Value Eprime(Value inh, int d) {
        if (at("+") || at("-")) {
            char op = toks[pos].kind[0];
            ++pos;
            os << pad(d) << "E' -> " << op << " T E'   (E'.inh = " << inh.text() << ")\n";
            Value t = T(d + 1);
            if (failed) return inh;
            bool conv = false; std::string err;
            Value n = apply(op, inh, t, &conv, &err);
            if (n.error) { fail(err); return inh; }
            os << pad(d) << "E'1.inh = E'.inh " << op << " T.val = " << n.text() << (conv ? "   (int converted to float)" : "") << "\n";
            Value r = Eprime(n, d + 1);
            os << pad(d) << "E'.syn = E'1.syn = " << r.text() << "\n";
            return r;
        }
        os << pad(d) << "E' -> eps   E'.syn = E'.inh = " << inh.text() << "\n";
        return inh;
    }
    // T -> F T'
    Value T(int d) {
        os << pad(d) << "T -> F T'\n";
        Value f = F(d + 1);
        if (failed) return f;
        os << pad(d) << "T'.inh = F.val = " << f.text() << "\n";
        Value r = Tprime(f, d + 1);
        os << pad(d) << "T.val = T'.syn = " << r.text() << "\n";
        return r;
    }
    Value Tprime(Value inh, int d) {
        if (at("*") || at("/") || at("%")) {
            char op = toks[pos].kind[0];
            ++pos;
            os << pad(d) << "T' -> " << op << " F T'   (T'.inh = " << inh.text() << ")\n";
            Value f = F(d + 1);
            if (failed) return inh;
            bool conv = false; std::string err;
            Value n = apply(op, inh, f, &conv, &err);
            if (n.error) { fail(err); return inh; }
            os << pad(d) << "T'1.inh = T'.inh " << op << " F.val = " << n.text() << (conv ? "   (int converted to float)" : "") << "\n";
            Value r = Tprime(n, d + 1);
            os << pad(d) << "T'.syn = T'1.syn = " << r.text() << "\n";
            return r;
        }
        os << pad(d) << "T' -> eps   T'.syn = T'.inh = " << inh.text() << "\n";
        return inh;
    }
    // F -> ( E ) | num
    Value F(int d) {
        if (at("(")) {
            ++pos;
            os << pad(d) << "F -> ( E )\n";
            Value v = E(d + 1);
            if (failed) return v;
            if (!at(")")) { fail("expected ')'"); return v; }
            ++pos;
            os << pad(d) << "F.val = E.val = " << v.text() << "\n";
            return v;
        }
        if (at("num")) {
            Value v = lexemeValue(toks[pos].lexeme);
            ++pos;
            os << pad(d) << "F -> num   F.val = " << v.text() << "   (num.lexval = " << toks[pos - 1].lexeme << ")\n";
            return v;
        }
        fail(pos < toks.size() ? "unexpected '" + toks[pos].lexeme + "'" : "unexpected end of expression");
        return Value();
    }
};

class FullTopDown {
public:
    FullTopDown(const std::vector<Tok>& tokens, std::ostream& output) : toks(tokens), os(output) {}

    bool run(Value* result, std::string* error) {
        Value value = expression(1);
        if (failed) { *error = message; return false; }
        if (pos != toks.size()) { *error = "unexpected '" + toks[pos].lexeme + "' after the expression"; return false; }
        *result = value;
        return true;
    }

private:
    const std::vector<Tok>& toks;
    std::ostream& os;
    size_t pos = 0;
    bool failed = false;
    bool converted = false;
    std::string message;

    int precedence(const std::string& op) const {
        if (op == "||") return 1;
        if (op == "&&") return 2;
        if (op == "==" || op == "!=") return 3;
        if (op == "<" || op == "<=" || op == ">" || op == ">=") return 4;
        if (op == "+" || op == "-") return 5;
        if (op == "*" || op == "/" || op == "%") return 6;
        return 0;
    }

    void fail(const std::string& error) { if (!failed) { failed = true; message = error; } }

    Value expression(int minimum_precedence) {
        Value left = prefix();
        while (!failed && pos < toks.size()) {
            const std::string op = toks[pos].kind;
            const int level = precedence(op);
            if (level < minimum_precedence || level == 0) break;
            ++pos;
            Value right = expression(level + 1);
            std::string error;
            Value result = applyFull(op, left, right, &converted, &error);
            if (result.error) { fail(error); return left; }
            if ((op == "&&" || op == "||") && (!left.is_bool || !right.is_bool))
                fail("logical operators require boolean operands");
            if ((op == "<" || op == "<=" || op == ">" || op == ">=") && (left.is_bool || right.is_bool))
                fail("relational operators require numeric operands");
            os << "  E'.inh = " << left.text() << " " << op << " " << right.text()
               << " = " << result.text() << "\n";
            left = result;
        }
        return left;
    }

    Value prefix() {
        if (pos >= toks.size()) { fail("unexpected end of expression"); return Value(); }
        if (toks[pos].kind == "!") {
            ++pos;
            Value operand = prefix();
            if (!operand.is_bool) fail("logical NOT requires a boolean operand");
            Value result; result.is_bool = true; result.b = !operand.b;
            os << "  F.val = ! " << operand.text() << " = " << result.text() << "\n";
            return result;
        }
        if (toks[pos].kind == "-") {
            ++pos;
            Value operand = prefix();
            if (operand.is_bool) fail("unary minus requires a numeric operand");
            Value result = operand;
            if (result.is_float) result.d = -result.d; else result.i = -result.i;
            os << "  F.val = - " << operand.text() << " = " << result.text() << "\n";
            return result;
        }
        if (toks[pos].kind == "(") {
            ++pos;
            Value value = expression(1);
            if (pos >= toks.size() || toks[pos].kind != ")") { fail("expected ')' "); return value; }
            ++pos;
            return value;
        }
        if (toks[pos].kind == "num" || toks[pos].kind == "bool") return lexemeValue(toks[pos++].lexeme);
        fail("unexpected '" + toks[pos].lexeme + "'");
        return Value();
    }
};

} // namespace

bool runSDTDemo(const std::string& expression, std::ostream& os) {
    os << "\n========================================================\n";
    os << "   SYNTAX-DIRECTED DEFINITION / TRANSLATION DEMO\n";
    os << "========================================================\n";
    os << "Expression: " << expression << "\n";

    std::vector<Tok> toks;
    std::string err;
    if (!tokenize(expression, toks, &err)) { os << "Error: " << err << "\n"; return false; }

    os << "\n--- SDD 1: S-attributed (bottom-up, every attribute is synthesized) ---\n";
    os << "  Production          Semantic rule\n";
    os << "  E -> E1 + T         E.val = E1.val + T.val ; E.type = widen(E1.type, T.type)\n";
    os << "  E -> E1 - T         E.val = E1.val - T.val ; E.type = widen(E1.type, T.type)\n";
    os << "  E -> T              E.val = T.val          ; E.type = T.type\n";
    os << "  T -> T1 * F         T.val = T1.val * F.val ; T.type = widen(T1.type, F.type)\n";
    os << "  T -> T1 / F         T.val = T1.val / F.val ; (integer division when both are int)\n";
    os << "  T -> T1 % F         T.val = T1.val % F.val\n";
    os << "  T -> F              T.val = F.val          ; T.type = F.type\n";
    os << "  F -> ( E )          F.val = E.val          ; F.type = E.type\n";
    os << "  F -> num | bool     F.val = lexval         ; F.type = token type\n";
    os << "  R -> R < S | ...    R.val = compare(R1.val, S.val) ; R.type = bool\n";
    os << "  Q -> Q == R | ...   Q.val = compare(Q1.val, R.val) ; Q.type = bool\n";
    os << "  A -> A && Q | ...   A.val = logical(A1.val, Q.val) ; A.type = bool\n";
    os << "  U -> ! U | - U      U.val = unary(U.val)            ; U.type = bool or numeric\n";

    os << "\n--- SDD 2: L-attributed (top-down, after left-recursion elimination) ---\n";
    os << "  E  -> T E'          E'.inh = T.val ; E.val = E'.syn\n";
    os << "  E' -> + T E'1       E'1.inh = E'.inh + T.val ; E'.syn = E'1.syn\n";
    os << "  E' -> - T E'1       E'1.inh = E'.inh - T.val ; E'.syn = E'1.syn\n";
    os << "  E' -> eps           E'.syn = E'.inh\n";
    os << "  T  -> F T'          T'.inh = F.val ; T.val = T'.syn\n";
    os << "  T' -> * F T'1       T'1.inh = T'.inh * F.val ; T'.syn = T'1.syn   (same for / and %)\n";
    os << "  T' -> eps           T'.syn = T'.inh\n";
    os << "  F  -> ( E ) | num | bool   F.val = E.val | lexval\n";
    os << "  Each inherited attribute depends only on the parent's inherited attribute or on\n";
    os << "  siblings to its LEFT, which is exactly the L-attributed condition.\n";

    // ---- S-attributed evaluation with the LALR(1) parser ---------------------------
    LRGenerator lr;
    lr.load("E -> E || A | A\n"
            "A -> A && Q | Q\n"
            "Q -> Q == R | Q != R | R\n"
            "R -> R < S | R <= S | R > S | R >= S | S\n"
            "S -> S + T | S - T | T\n"
            "T -> T * U | T / U | T % U | U\n"
            "U -> ! U | - U | F\n"
            "F -> ( E ) | num | bool\n");
    lr.build(LRGenerator::LALR1);

    std::vector<std::string> kinds, lexemes;
    for (const auto& t : toks) { kinds.push_back(t.kind); lexemes.push_back(t.lexeme); }

    std::string eval_error;
    bool any_conv = false;
    auto action = [&](int prod, const std::vector<std::string>& rhs) -> std::string {
        std::string p = lr.productionString(prod);
        if (rhs.size() == 3 && (rhs[1] == "||" || rhs[1] == "&&" || rhs[1] == "==" || rhs[1] == "!=" ||
            rhs[1] == "<" || rhs[1] == "<=" || rhs[1] == ">" || rhs[1] == ">=" || rhs[1] == "+" ||
            rhs[1] == "-" || rhs[1] == "*" || rhs[1] == "/" || rhs[1] == "%")) {
            Value a = parseValue(rhs[0]), b = parseValue(rhs[2]);
            Value r = applyFull(rhs[1], a, b, &any_conv, &eval_error);
            return r.error ? "error" : r.text();
        }
        if (p == "F -> ( E )") return rhs[1];
        if (p == "F -> num") return lexemeValue(rhs[0]).text();
        if (p == "F -> bool") return lexemeValue(rhs[0]).text();
        if (p == "U -> ! U") {
            Value value = parseValue(rhs[1]); value.b = !value.b; return value.text();
        }
        if (p == "U -> - U") {
            Value value = parseValue(rhs[1]);
            if (value.is_float) value.d = -value.d; else value.i = -value.i;
            return value.text();
        }
        return rhs[0];   // unit productions E -> T, T -> F
    };

    os << "\n--- S-attributed evaluation (LALR(1) shift-reduce parse, {val} printed at each reduction) ---";
    std::ostringstream trace;
    bool ok = lr.parse(kinds, trace, &lexemes, action);
    os << trace.str();
    if (!ok || !eval_error.empty()) {
        os << "S-attributed evaluation failed" << (eval_error.empty() ? "" : ": " + eval_error) << "\n";
        return false;
    }
    // the value of E is on the stack when the parse accepts: recompute via top-down for comparison
    os << "\n--- L-attributed evaluation (recursive descent, inherited + synthesized attributes) ---\n";
    FullTopDown td(toks, os);
    Value top;
    if (!td.run(&top, &err)) { os << "L-attributed evaluation failed: " << err << "\n"; return false; }

    // final value of the bottom-up run = value attached to the last reduction of the start production
    std::string bottom_up = trace.str();
    size_t last = bottom_up.rfind(".val = ");
    std::string bu_val;
    if (last != std::string::npos) {
        size_t end = bottom_up.find('}', last);
        bu_val = bottom_up.substr(last + 7, end - last - 7);
    }
    os << "\nResult:  S-attributed (bottom-up) = " << bu_val << "    L-attributed (top-down) = " << top.text() << "\n";
    bool agree = bu_val == top.text();
    os << (agree ? "Both evaluation orders agree.\n" : "WARNING: the two evaluation orders disagree!\n");
    if (any_conv) os << "Type conversion: an int operand was widened to float during evaluation.\n";
    return agree;
}
