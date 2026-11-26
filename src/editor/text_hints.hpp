// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Help for the text editor: what a text of TEXTD.BLK is for. The table behind it (proposed variable name, kind and a short
// usage note per text number) comes from the OpenBMH text inventory (docs/formats/TEXTD_INVENTORY.md) and was derived there by
// reading the program; the German group names below are an interpretation of those names, not documentation of the game.
// No game texts are stored here.
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace eddi {

struct TextHint {
    const char* name;   // proposed variable name, e.g. "pairingsButtonStrengths"
    const char* kind;   // label, message, fragment, dialog, file, empty
    const char* usage;  // short English note where the text is used, may be empty
};

size_t text_hint_count();
// Tells the table how many texts the loaded file has: DIAMOND 3.7 (one text fewer than the older DIAMOND files) uses a shifted table.
void text_hint_layout(size_t text_count);
const TextHint& text_hint(size_t index);  // an index beyond the table gives empty strings

std::string hint_group_key(size_t index);                 // first word of the name, e.g. "pairings"
std::string group_title(const std::string& key);          // German title of a group, the key itself if unknown
std::string kind_title(const std::string& kind);          // German explanation of the kind
std::string name_words(const std::string& name);          // "pairingsButtonStrengths" -> "pairings Button Strengths"

// Groups in order of their first text number
struct HintGroup {
    std::string key, title;
    size_t first = 0, count = 0;
};
const std::vector<HintGroup>& hint_groups();

} // namespace eddi
