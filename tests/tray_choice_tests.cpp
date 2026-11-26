#include "check.h"
#include "core/tray_choice.h"

using bruma::core::TrayChoices;

void RunTrayChoiceTests() {
    {
        // Nothing is on the bar until the user shows it.
        const TrayChoices choices = TrayChoices::Parse("");
        CHECK(choices.Count() == 0);
        CHECK(!choices.Shown("Discord"));
        CHECK(choices.Serialize().empty());
    }
    {
        // Show, ask, hide again; each change reports whether it changed anything.
        TrayChoices choices;
        CHECK(choices.SetShown("Discord", true));
        CHECK(choices.Shown("Discord"));
        CHECK(!choices.SetShown("Discord", true));
        CHECK(choices.Count() == 1);
        CHECK(choices.SetShown("Discord", false));
        CHECK(!choices.Shown("Discord"));
        CHECK(!choices.SetShown("Discord", false));
    }
    {
        // Capitalisation between runs is the same app.
        TrayChoices choices;
        choices.SetShown("NVIDIA Settings", true);
        CHECK(choices.Shown("nvidia settings"));
        CHECK(!choices.SetShown("Nvidia SETTINGS", true));
        CHECK(choices.Count() == 1);
    }
    {
        // What is written reads back the same, order kept.
        TrayChoices choices;
        choices.SetShown("Dropbox", true);
        choices.SetShown("Windows Security", true);
        CHECK(choices.Serialize() == "Dropbox|Windows Security");
        const TrayChoices back = TrayChoices::Parse(choices.Serialize());
        CHECK(back.Shown("Dropbox") && back.Shown("Windows Security"));
        CHECK(back.Count() == 2);
        CHECK(back.Serialize() == choices.Serialize());
    }
    {
        // A hand-edited line: blanks, duplicates and stray spaces are dropped.
        const TrayChoices choices = TrayChoices::Parse("|  Steam |steam||Slack|");
        CHECK(choices.Count() == 2);
        CHECK(choices.Serialize() == "Steam|Slack");
    }
    {
        // A name with the separator or a line break cannot break the file's format.
        TrayChoices choices;
        CHECK(choices.SetShown("A|B\nC", true));
        CHECK(choices.Count() == 1);
        CHECK(choices.Serialize() == "A B C");
        CHECK(TrayChoices::Parse(choices.Serialize()).Shown("A|B\nC"));
        // An empty name is nothing to remember.
        CHECK(!choices.SetShown("   ", true));
        CHECK(!choices.Shown(""));
    }
    {
        // UTF-8 names pass through untouched.
        TrayChoices choices;
        choices.SetShown("Configuraci\xC3\xB3n", true);
        CHECK(TrayChoices::Parse(choices.Serialize()).Shown("Configuraci\xC3\xB3n"));
    }
}
