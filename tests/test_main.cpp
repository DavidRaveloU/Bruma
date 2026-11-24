#include <cstdio>

#include "check.h"

namespace testing {

int g_checks = 0;
int g_failures = 0;

void Report(const char* expression, const char* file, int line, bool ok) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::printf("FAIL %s:%d  %s\n", file, line, expression);
}

void ReportNear(const char* expression, const char* file, int line, double actual,
                double expected, double tolerance) {
    const double delta = actual > expected ? actual - expected : expected - actual;
    ++g_checks;
    if (delta <= tolerance) return;
    ++g_failures;
    std::printf("FAIL %s:%d  %s -> actual %.4f, expected %.4f (tol %.4f)\n", file, line,
                expression, actual, expected, tolerance);
}

} // namespace testing

void RunBluetoothDeviceTests();
void RunBluetoothPanelLayoutTests();
void RunBluetoothPanelTests();
void RunLayoutTests();
void RunLinkStateTests();
void RunWifiOrderTests();
void RunWifiConnectionTests();

int main() {
    RunBluetoothDeviceTests();
    RunBluetoothPanelTests();
    RunBluetoothPanelLayoutTests();
    RunLayoutTests();
    RunLinkStateTests();
    RunWifiOrderTests();
    RunWifiConnectionTests();

    std::printf("%d checks, %d failures\n", testing::g_checks, testing::g_failures);
    return testing::g_failures == 0 ? 0 : 1;
}
