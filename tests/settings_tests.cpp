#include "check.h"
#include "core/settings.h"

using bruma::core::Settings;

void RunSettingsTests() {
    {
        // Round trip: what is written is what is read back.
        Settings settings;
        CHECK(settings.SetBool("quiet", true));
        CHECK(settings.Set("tray.hidden.app", "1"));
        const Settings again = Settings::Parse(settings.Serialize());
        CHECK(again == settings);
        CHECK(again.GetBool("quiet", false));
        CHECK(again.Get("tray.hidden.app") == "1");
    }
    {
        // Set reports a change only when the value differs, so callers save only then.
        Settings settings;
        CHECK(settings.Set("a", "1"));
        CHECK(!settings.Set("a", "1"));
        CHECK(settings.Set("a", "2"));
        CHECK(settings.Remove("a"));
        CHECK(!settings.Remove("a"));
        CHECK(settings.Get("a", "none") == "none");
    }
    {
        // Booleans: both spellings, and a bad or missing value falls back.
        const Settings settings = Settings::Parse("a=1\nb=true\nc=0\nd=false\ne=maybe\n");
        CHECK(settings.GetBool("a", false));
        CHECK(settings.GetBool("b", false));
        CHECK(!settings.GetBool("c", true));
        CHECK(!settings.GetBool("d", true));
        CHECK(settings.GetBool("e", true));
        CHECK(!settings.GetBool("e", false));
        CHECK(settings.GetBool("missing", true));
        CHECK(!settings.GetBool("missing", false));
    }
    {
        // A hand-edited file: comments, blanks, CRLF, spaces and junk lines are tolerated.
        const Settings settings = Settings::Parse(
            "\xEF\xBB\xBF# preferences\r\n\r\n; another comment\r\nquiet = 1 \r\nnot a pair\r\n"
            "=orphan value\r\nname=Bruma = shell\r\n");
        CHECK(settings.GetBool("quiet", false));
        CHECK(settings.Get("name") == "Bruma = shell");
        CHECK(settings.Get("not a pair", "none") == "none");
        CHECK(settings.Get("", "none") == "none");
    }
    {
        // A key that could not be read back is refused instead of corrupting the file.
        Settings settings;
        CHECK(!settings.Set("", "x"));
        CHECK(!settings.Set("a=b", "x"));
        CHECK(!settings.Set("a\nb", "x"));
        CHECK(settings.Serialize().empty());
        // A line break in a value cannot start a second entry.
        CHECK(settings.Set("k", "one\ntwo=three"));
        const Settings again = Settings::Parse(settings.Serialize());
        CHECK(again.Get("k") == "one two=three");
        CHECK(again.Get("two", "none") == "none");
    }
    {
        // Sorted keys: the same data always serializes to the same bytes.
        Settings first, second;
        first.Set("b", "2");
        first.Set("a", "1");
        second.Set("a", "1");
        second.Set("b", "2");
        CHECK(first.Serialize() == second.Serialize());
        CHECK(first.Serialize() == "a=1\nb=2\n");
        CHECK(Settings::Parse("").Serialize().empty());
    }
}
