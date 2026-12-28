#include "cheats.hpp"

namespace cheats {
const Info List[Count] = {
    {"invulnerable", "Invulnerable", "Invulnerable", "Los golpes no te afectan", "Hits do nothing to you", false},
    {"energy", "Energía infinita", "Unlimited energy", "La barra y los tanques siempre llenos", "The bar and the tanks stay full", false},
    {"tanks", "Todos los tanques de energía", "All energy tanks", "Cinco tanques. Queda en la partida guardada", "Five tanks. Stays in your saved game", true},
    {"gears", "Todas las marchas", "All gears", "Segunda y tercera marcha en cualquier nivel", "Second and third gear in any level", false},
    {"third", "Siempre en tercera", "Always in third gear", "El taladro arranca en la marcha más alta", "The drill starts in the top gear", false},
    {"rev", "Taladro sin parar", "Endless drill", "Gira mientras lo mantengas. No cambia de marcha: úsalo con la tercera", "Spins as long as you hold it. It never shifts up: use it with third gear", false},
    {"megabit", "Mega broca", "Mega drill bit", "La mejor broca. Queda en la partida guardada", "The best bit. Stays in your saved game", true},
    {"airjump", "Saltar en el aire", "Jump in mid-air", "Mantén A para seguir subiendo", "Hold A to keep rising", false},
    {"chips", "10 000 fichas", "10,000 chips", "Queda en la partida guardada", "Stays in your saved game", true},
    {"treasures", "Todos los tesoros", "All treasures", "Queda en la partida guardada", "Stays in your saved game", true},
    {"areas", "Todas las zonas abiertas", "All areas open", "Queda en la partida guardada", "Stays in your saved game", true},
};

void apply(uint32_t enabled, uint8_t* ewram, uint8_t* iwram, uint16_t keys) {
    const auto on = [&](Id id) { return enabled >> id & 1; };
    const auto put16 = [](uint8_t* p, uint32_t v) { p[0] = uint8_t(v), p[1] = uint8_t(v >> 8); };
    if (on(Tanks)) ewram[0x3463C] = 5;
    if (on(Invulnerable)) ewram[0x346D1] = 2;
    if (on(Energy)) put16(ewram + 0x346BC, 100 * (1 + (ewram[0x3463C] < 6 ? ewram[0x3463C] : 6)));
    if (on(Gears)) ewram[0x346B7] = ewram[0x346B8] = 1;
    if (on(ThirdGear)) iwram[0x118C] = 2;
    if (on(EndlessDrill) && iwram[0x114C] == 7) iwram[0x114C] = 15;
    if (on(MegaBit)) ewram[0x3463B] = 2;
    if (on(AirJump) && (keys & 1)) iwram[0xE3C] = 4, put16(iwram + 0xEA6, 0xFFFC);
    if (on(Chips)) put16(ewram + 0x34670, 10000);
    if (on(Treasures)) put16(ewram + 0x34668, 0xFFFF), put16(ewram + 0x3466A, 0xFFFF);
    if (on(Areas)) put16(ewram + 0x34660, 0xFFFF), put16(ewram + 0x34662, 3);   // one bit per level, 18 of them
}
}  // namespace cheats
