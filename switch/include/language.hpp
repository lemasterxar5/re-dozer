// The five languages of the European game, also spoken by the menu.
#pragma once
#include "dozer.h"
#include <cstdint>

namespace language {
enum Id : uint32_t { English, German, French, Spanish, Italian, Count };
// The game's texts hold all the languages and pick one when they are shown, so
// a change counts from the next text on.
void set(Dozer* game, uint32_t language);
// Runs a game that was just switched on past its language screen.
// Returns the frames it took, or 0 when the screen did not go away.
uint32_t boot(Dozer* game, uint32_t language);
// A menu text; the other languages are looked up by the English one.
const char* translate(Id language, const char* es, const char* en);
extern uint32_t untranslated;   // texts that were not found, for the test bench
}  // namespace language
