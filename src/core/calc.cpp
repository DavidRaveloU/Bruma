#include "core/calc.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace bruma::core {

namespace {

// expr := term (('+'|'-') term)*
// term := power (('*'|'/') power)*
// power := unary ('^' power)?
// unary := '-' unary | postfix
// postfix := primary '%'*
// primary := number | '(' expr ')'
class Parser {
public:
    explicit Parser(const std::wstring& text) : text_(text) {}

    bool Parse(double& result, bool& hadOperator) {
        if (!Expr(result)) return false;
        Skip();
        hadOperator = operators_ > 0;
        return pos_ == text_.size() && std::isfinite(result);
    }

private:
    void Skip() {
        while (pos_ < text_.size() && text_[pos_] == L' ') ++pos_;
    }
    bool Eat(wchar_t c) {
        Skip();
        if (pos_ < text_.size() && text_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }
    bool EatAny(const wchar_t* set, wchar_t& which) {
        Skip();
        if (pos_ >= text_.size()) return false;
        for (const wchar_t* p = set; *p; ++p) {
            if (text_[pos_] == *p) {
                which = *p;
                ++pos_;
                return true;
            }
        }
        return false;
    }

    bool Expr(double& out) {
        if (!Term(out)) return false;
        wchar_t op;
        while (EatAny(L"+-", op)) {
            ++operators_;
            double rhs;
            if (!Term(rhs)) return false;
            out = op == L'+' ? out + rhs : out - rhs;
        }
        return true;
    }
    bool Term(double& out) {
        if (!Power(out)) return false;
        wchar_t op;
        while (EatAny(L"*/x×÷", op)) {
            ++operators_;
            double rhs;
            if (!Power(rhs)) return false;
            if (op == L'*' || op == L'x' || op == L'×') {
                out *= rhs;
            } else {
                if (rhs == 0.0) return false;
                out /= rhs;
            }
        }
        return true;
    }
    bool Power(double& out) {
        if (!Unary(out)) return false;
        if (Eat(L'^')) {
            ++operators_;
            double exponent;
            if (!Power(exponent)) return false;
            out = std::pow(out, exponent);
        }
        return true;
    }
    bool Unary(double& out) {
        if (Eat(L'-')) {
            ++operators_;
            if (!Unary(out)) return false;
            out = -out;
            return true;
        }
        return Postfix(out);
    }
    bool Postfix(double& out) {
        if (!Primary(out)) return false;
        while (Eat(L'%')) {
            ++operators_;
            out /= 100.0;
        }
        return true;
    }
    bool Primary(double& out) {
        Skip();
        if (Eat(L'(')) {
            ++operators_;
            if (!Expr(out)) return false;
            return Eat(L')');
        }
        return Number(out);
    }
    bool Number(double& out) {
        Skip();
        const size_t start = pos_;
        bool digits = false;
        bool separator = false;
        std::string text;
        while (pos_ < text_.size()) {
            const wchar_t c = text_[pos_];
            if (c >= L'0' && c <= L'9') {
                digits = true;
                text += static_cast<char>(c);
            } else if ((c == L'.' || c == L',') && !separator) {
                separator = true;
                text += '.';
            } else {
                break;
            }
            ++pos_;
        }
        if (!digits || pos_ == start) return false;
        out = std::strtod(text.c_str(), nullptr);
        return true;
    }

    const std::wstring& text_;
    size_t pos_ = 0;
    int operators_ = 0;
};

} // namespace

bool Evaluate(const std::wstring& expression, double& result) {
    Parser parser(expression);
    bool hadOperator = false;
    double value = 0.0;
    if (!parser.Parse(value, hadOperator) || !hadOperator) return false;
    result = value;
    return true;
}

std::wstring FormatNumber(double value) {
    if (value == 0.0) return L"0"; // no "-0"
    wchar_t text[64];
    swprintf_s(text, L"%.10g", value);
    return text;
}

} // namespace bruma::core
