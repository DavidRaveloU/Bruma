#pragma once

namespace testing {

extern int g_checks;
extern int g_failures;

void Report(const char* expression, const char* file, int line, bool ok);
void ReportNear(const char* expression, const char* file, int line, double actual,
                double expected, double tolerance);

} // namespace testing

#define CHECK(expression) ::testing::Report(#expression, __FILE__, __LINE__, (expression))

#define CHECK_NEAR(actual, expected, tolerance) \
    ::testing::ReportNear(#actual, __FILE__, __LINE__, (actual), (expected), (tolerance))
