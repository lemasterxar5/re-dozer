// Cheats for Drill Dozer (USA), applied to the game's memory once per frame.
#pragma once
#include <cstdint>

namespace cheats {
enum Id : uint32_t { Invulnerable, Energy, Tanks, Gears, ThirdGear, EndlessDrill, MegaBit, AirJump, Chips, Treasures, Areas, Count };
struct Info {
    const char* key;      // name in the settings file
    const char *es, *en;  // menu label
    const char *esNote, *enNote;
    bool permanent;       // stays in the saved game once it has been on
};
extern const Info List[Count];
// `keys` as the game sees them, bit 0 is A.
void apply(uint32_t enabled, uint8_t* ewram, uint8_t* iwram, uint16_t keys);
}  // namespace cheats
