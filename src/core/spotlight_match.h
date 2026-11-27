#pragma once
#include <string>

namespace bruma::core {

// How Spotlight matches what was typed against a name. Pure, so the ranking is tested.

// Lower case with the accents taken off ("Configuración" -> "configuracion"), so typing
// "configuracion" finds it and "CAFE" finds "Café". The same fold is applied to both sides.
std::wstring Fold(const std::wstring& text);

// How well `query` matches `name`, both already folded; 0 is no match. From best to worst:
// the whole name, the start of the name, the start of a word, every typed word starting a
// word of the name (in any order), the initials of the words ("vsc" for "visual studio
// code"), and any part of the name. A shorter name wins among equal kinds.
int MatchScore(const std::wstring& name, const std::wstring& query);

// The score with what the user opens often added in: `uses` is how many times this result
// was opened, capped so a favourite never beats a much better match. 0 stays 0.
int RankScore(int matchScore, int uses);

} // namespace bruma::core
