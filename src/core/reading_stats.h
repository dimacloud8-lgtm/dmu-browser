#pragma once

#include <QString>

namespace dmu::reading {

struct ReadingStats {
    int words{0};
    int readMinutes{0};    // silent reading
    int listenMinutes{0};  // text-to-speech at the chosen speed
};

// Estimate from the number of characters of the article (Ukrainian/English average word + space ≈ 6.2 characters).
// Reading ≈ 180 words/min, speech ≈ 140 words/min at normal speed; `speechSpeed` is the speed multiplier (0.5 … 3).
ReadingStats statsFromCharacters(int characters, double speechSpeed = 1.0);

// "3 хв", "1 год 5 хв", "2 год".
QString formatMinutes(int minutes);

} // namespace dmu::reading
