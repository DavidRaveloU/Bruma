#pragma once
#include <string>

namespace bruma::core {

// The calculator in Spotlight. Pure, so it is tested.
//
// Understands + - * / (also x, × and ÷), ^ for powers, % after a number (percent),
// parentheses, unary minus, and a decimal point or comma. Returns false for anything that is
// not an arithmetic expression, a bare number, or a division by zero: typing "chrome" or "42"
// must not produce an answer.
bool Evaluate(const std::wstring& expression, double& result);

// "1234.5" -> "1234.5", "3.0" -> "3", "0.1+0.2" -> "0.3": up to 10 significant digits with
// the trailing zeros taken off.
std::wstring FormatNumber(double value);

} // namespace bruma::core
