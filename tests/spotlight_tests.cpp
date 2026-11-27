#include "check.h"

#include <cmath>

#include "core/app_meta.h"
#include "core/calc.h"
#include "core/spotlight_match.h"
#include "core/usage_log.h"

using namespace bruma::core;

namespace {

int Score(const wchar_t* name, const wchar_t* query) { return MatchScore(Fold(name), Fold(query)); }

bool Calc(const wchar_t* text, double expected) {
    double value = 0.0;
    return Evaluate(text, value) && std::abs(value - expected) < 1e-9;
}

bool NotCalc(const wchar_t* text) {
    double value = 0.0;
    return !Evaluate(text, value);
}

} // namespace

void RunSpotlightTests() {
    // Folding: case and accents.
    CHECK(Fold(L"Configuración") == L"configuracion");
    CHECK(Fold(L"CAFÉ") == L"cafe");
    CHECK(Fold(L"Año") == L"ano");
    CHECK(Fold(L"Chrome") == L"chrome");

    // Kinds of match, best to worst.
    CHECK(Score(L"Chrome", L"chrome") == 1000);
    CHECK(Score(L"Google Chrome", L"google") > Score(L"Google Chrome", L"chrome"));
    CHECK(Score(L"Google Chrome", L"chrome") > Score(L"Google Chrome", L"oogle"));
    CHECK(Score(L"Visual Studio Code", L"code visual") > Score(L"Visual Studio Code", L"isual"));
    CHECK(Score(L"Visual Studio Code", L"vsc") > Score(L"Visual Studio Code", L"isual"));
    CHECK(Score(L"Visual Studio Code", L"vsc") > 0);
    CHECK(Score(L"Visual Studio Code", L"isual") > 0);
    // Accents and case do not matter on either side.
    CHECK(Score(L"Configuración", L"CONFIGURACION") == 1000);
    CHECK(Score(L"Café Bar", L"cafe") > 0);
    // No match, and degenerate input.
    CHECK(Score(L"Chrome", L"firefox") == 0);
    CHECK(Score(L"Chrome", L"") == 0);
    CHECK(Score(L"", L"a") == 0);
    // "studio" starts a later word; one letter still matches.
    CHECK(Score(L"Visual Studio Code", L"studio") > Score(L"Visual Studio Code", L"udio"));
    CHECK(Score(L"Notepad", L"n") > 0);
    CHECK(Score(L"Visual Studio Code", L"v") > 0);
    // A shorter name wins among equals.
    CHECK(Score(L"Code", L"co") > Score(L"Code Helper", L"co"));

    // Usage lifts a result but never past a much better match.
    CHECK(RankScore(0, 50) == 0);
    CHECK(RankScore(500, 3) > RankScore(500, 0));
    CHECK(RankScore(500, 1000) == RankScore(500, 20));
    CHECK(RankScore(800, 0) > RankScore(300, 1000));
    CHECK(RankScore(500, -4) == 500);

    // The calculator.
    CHECK(Calc(L"1+2", 3));
    CHECK(Calc(L"2+3*4", 14));
    CHECK(Calc(L"(2+3)*4", 20));
    CHECK(Calc(L"10/4", 2.5));
    CHECK(Calc(L"2^10", 1024));
    CHECK(Calc(L"2^3^2", 512));
    CHECK(Calc(L"-5+2", -3));
    CHECK(Calc(L"3*-2", -6));
    CHECK(Calc(L"50%", 0.5));
    CHECK(Calc(L"200*10%", 20));
    CHECK(Calc(L"1,5+1,5", 3));
    CHECK(Calc(L"0.1+0.2", 0.3));
    CHECK(Calc(L"6 x 7", 42));
    CHECK(Calc(L"6×7", 42));
    CHECK(Calc(L"84÷2", 42));
    CHECK(Calc(L"  2 + 2  ", 4));
    CHECK(Calc(L"((1))+1", 2));
    // Not calculations: a bare number, words, dangling operators, division by zero.
    CHECK(NotCalc(L"42"));
    CHECK(NotCalc(L"chrome"));
    CHECK(NotCalc(L""));
    CHECK(NotCalc(L"1+"));
    CHECK(NotCalc(L"*2"));
    CHECK(NotCalc(L"(1+2"));
    CHECK(NotCalc(L"1/0"));
    CHECK(NotCalc(L"1 2"));
    CHECK(NotCalc(L"1+2)"));
    CHECK(NotCalc(L"7zip"));

    // Formatting.
    CHECK(FormatNumber(3.0) == L"3");
    CHECK(FormatNumber(2.5) == L"2.5");
    CHECK(FormatNumber(0.1 + 0.2) == L"0.3");
    CHECK(FormatNumber(1024.0) == L"1024");
    CHECK(FormatNumber(-0.0) == L"0");
    CHECK(FormatNumber(1.0 / 3.0) == L"0.3333333333");
    // The usage log: round trip, tolerant parsing, and a hard limit on its size.
    {
        UsageCounts counts;
        CountUse(counts, L"chrome");
        CountUse(counts, L"chrome");
        CountUse(counts, L"code");
        CHECK(counts[L"chrome"] == 2 && counts[L"code"] == 1);
        const std::wstring text = FormatUsage(counts);
        CHECK(text == L"2\tchrome\n1\tcode\n");
        CHECK(ParseUsage(text) == counts);
        // Repeated ids add up; bad lines are skipped; CRLF is accepted.
        const UsageCounts parsed = ParseUsage(L"3\ta\r\n2\ta\nnotab\n\tnoid\nx\tb\n0\tz\n-1\ty\n");
        CHECK(parsed.size() == 1 && parsed.at(L"a") == 5);
        // A line that is not one of ours (far too long) is ignored, not parsed.
        CHECK(ParseUsage(L"1\t" + std::wstring(kMaxUsageLine + 10, L'x') + L"\n").empty());
        // Ids that would break the format are not counted.
        UsageCounts odd;
        CountUse(odd, L"");
        CountUse(odd, L"a\tb");
        CountUse(odd, L"a\nb");
        CHECK(odd.empty());
        // Growth is bounded: the least used go, the newest stays.
        UsageCounts big;
        for (size_t i = 0; i < kMaxUsageEntries + 50; ++i) {
            CountUse(big, L"app" + std::to_wstring(i));
            if (i < 10) CountUse(big, L"app" + std::to_wstring(i)); // the first ten are used twice
        }
        CHECK(big.size() == kMaxUsageEntries);
        CHECK(big.count(L"app0") == 1 && big.count(L"app" + std::to_wstring(kMaxUsageEntries + 49)) == 1);
        CHECK(ParseUsage(FormatUsage(big)).size() == kMaxUsageEntries);
    }
    // App metadata: Store ids, manifest logos, logo choice, hidden utility shortcuts.
    {
        CHECK(IsPackagedId(L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App"));
        CHECK(!IsPackagedId(L"C:/Tools/a!b.exe"));
        CHECK(!IsPackagedId(L"{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}/Foo/bar.lnk"));
        CHECK(!IsPackagedId(L"plain"));

        const std::wstring xml =
            L"<Package><Applications>"
            L"<Application Id=\"First\"><uap:VisualElements DisplayName=\"One\" Logo=\"Old.png\" "
            L"Square44x44Logo=\"Assets/Small.png\" Square150x150Logo=\"Assets/Big.png\" "
            L"Description=\"ms-resource:Desc\"/></Application>"
            L"<Application Id=\"Second\"><uap:VisualElements Square150x150Logo=\"Two.png\" "
            L"Description=\"Tom &amp; Jerry\"/></Application>"
            L"</Applications></Package>";
        const ManifestVisuals second = ParseManifest(xml, L"second");
        CHECK(second.logos.size() == 1 && second.logos[0] == L"Two.png");
        CHECK(second.description == L"Tom & Jerry");
        const ManifestVisuals first = ParseManifest(xml, L"First");
        CHECK(first.logos.size() == 3 && first.logos[0] == L"Assets/Small.png" && first.logos[1] == L"Assets/Big.png");
        CHECK(first.logos[2] == L"Old.png"); // "Logo" is not read out of "Square44x44Logo"
        CHECK(first.description == L"ms-resource:Desc");
        CHECK(ParseManifest(xml, L"Missing").logos.size() == 3); // falls back to the first app
        CHECK(ParseManifest(L"<Package/>", L"x").logos.empty());

        CHECK(LogoNameScore(L"Logo.targetsize-256_altform-unplated.png") > LogoNameScore(L"Logo.targetsize-256.png"));
        CHECK(LogoNameScore(L"Logo.targetsize-256.png") > LogoNameScore(L"Logo.targetsize-256_altform-lightunplated.png"));
        CHECK(LogoNameScore(L"Logo.targetsize-256.png") > LogoNameScore(L"Logo.targetsize-32.png"));
        CHECK(LogoNameScore(L"Logo.scale-200.png") > LogoNameScore(L"Logo.scale-100.png"));
        CHECK(LogoNameScore(L"Logo.targetsize-256_contrast-black.png") < 0);
        CHECK(LogoNameScore(L"Logo.xml") < 0);

        CHECK(ResourceName(L"ms-resource:AppDesc") == L"AppDesc");
        CHECK(ResourceName(L"MS-RESOURCE:///Resources/Desc") == L"///Resources/Desc");
        CHECK(ResourceName(L"A plain description").empty());
        CHECK(ResourceName(L"ms-resource:").empty());

        CHECK(IsUtilityShortcut(L"Uninstall Foo", L"C:/Foo/unins000.exe", L"", L"x"));
        CHECK(IsUtilityShortcut(L"Remove", L"C:/Windows/System32/msiexec.exe", L"/x {GUID}", L"x"));
        CHECK(IsUtilityShortcut(L"Remove", L"C:/Foo/setup.exe", L"--uninstall", L"x"));
        CHECK(IsUtilityShortcut(L"Foo Help", L"C:/Foo/help.chm", L"", L"x"));
        CHECK(IsUtilityShortcut(L"Foo website", L"", L"", L"{F38BF404}/Foo/Foo.url"));
        CHECK(IsUtilityShortcut(L"ReadMe", L"C:/Foo/foo.exe", L"", L"x"));
        CHECK(IsUtilityShortcut(L"Visit Web site", L"https://example.com/", L"", L"x"));
        CHECK(IsUtilityShortcut(L"Uninstall Bar", L"", L"", L"x"));          // target unknown: the name decides
        CHECK(!IsUtilityShortcut(L"BCUninstaller", L"C:/BCU/BCUninstaller.exe", L"", L"x")); // a real tool
        CHECK(!IsUtilityShortcut(L"Uninstall Tool Pro", L"C:/UT/tool.exe", L"", L"x"));       // name alone is not enough
        CHECK(!IsUtilityShortcut(L"Readmore", L"C:/Foo/readmore.exe", L"", L"x"));
        CHECK(!IsUtilityShortcut(L"Uninstall Me", L"", L"", L"Pkg_8wekyb3d8bbwe!App")); // Store apps stay
    }
}
