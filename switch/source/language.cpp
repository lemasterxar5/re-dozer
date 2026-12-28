#include "language.hpp"
#include <cstring>
#include <vector>

namespace language {
namespace {
constexpr uint32_t Current = 0x34C54;   // EWRAM, a word: what the text routines read
constexpr uint32_t Kept = 0x1591;       // IWRAM, a byte: what goes into the saved game

// English, German, French, Italian.
constexpr const char* Texts[][4] = {
    {"Game", "Spiel", "Partie", "Partita"},
    {"Display", "Anzeige", "Écran", "Schermo"},
    {"Cheats", "Cheats", "Triches", "Trucchi"},
    {"State", "Stand", "État", "Stato"},
    {"empty", "leer", "vide", "vuoto"},
    {"Overwrite?", "Überschreiben?", "Écraser ?", "Sovrascrivere?"},
    {"That slot already has a state", "Dieser Platz ist schon belegt", "Cet emplacement est déjà utilisé", "Questo posto è già occupato"},
    {"Undo the last load", "Letztes Laden rückgängig", "Annuler le dernier chargement", "Annulla l'ultimo caricamento"},
    {"Quit the game", "Spiel beenden", "Quitter le jeu", "Esci dal gioco"},
    {"Your normal saved game is left alone", "Dein normaler Spielstand bleibt unberührt", "Ta sauvegarde normale n'est pas touchée", "Il tuo salvataggio normale non viene toccato"},
    {"Back to where you were before loading", "Zurück an die Stelle vor dem Laden", "Revient là où tu étais avant le chargement", "Torna a dov'eri prima di caricare"},
    {"No state has been loaded yet", "Noch kein Stand geladen", "Aucun état chargé pour l'instant", "Nessuno stato ancora caricato"},
    {"Anything you have not saved is lost", "Nicht Gespeichertes geht verloren", "Ce qui n'est pas sauvegardé sera perdu", "Ciò che non hai salvato andrà perso"},
    {"yes", "ja", "oui", "sì"},
    {"no", "nein", "non", "no"},
    {"load", "laden", "charger", "carica"},
    {"save", "speichern", "sauver", "salva"},
    {"select", "wählen", "valider", "conferma"},
    {"change", "ändern", "changer", "cambia"},
    {"back", "zurück", "retour", "indietro"},
    {"On", "An", "Oui", "Sì"},
    {"Off", "Aus", "Non", "No"},
    {"60 fps mode", "60-FPS-Modus", "Mode 60 ips", "Modalità 60 fps"},
    {"Draws the positions in between. The game keeps its normal speed", "Zeichnet die Zwischenpositionen. Das Spiel bleibt gleich schnell", "Dessine les positions intermédiaires. Le jeu garde sa vitesse", "Disegna le posizioni intermedie. Il gioco resta alla sua velocità"},
    {"Aspect ratio", "Bildformat", "Format d'image", "Formato"},
    {"16:9 expanded", "16:9 erweitert", "16:9 étendu", "16:9 esteso"},
    {"3:2 original", "3:2 original", "3:2 d'origine", "3:2 originale"},
    {"Expanded shows more of the level at the sides, nothing is stretched", "Erweitert zeigt mehr vom Level an den Seiten, nichts wird verzerrt", "Étendu montre plus du niveau sur les côtés, sans rien étirer", "Esteso mostra più livello ai lati, senza deformare nulla"},
    {"Integer scaling", "Ganzzahlige Skalierung", "Échelle entière", "Scala intera"},
    {"Every pixel the same size, with borders around", "Alle Pixel gleich groß, mit Rand", "Tous les pixels de même taille, avec des bords", "Tutti i pixel uguali, con i bordi intorno"},
    {"High resolution rotation", "Drehungen in HD", "Rotations en HD", "Rotazioni in HD"},
    {"Graphics that turn or grow use the display's resolution", "Drehende oder wachsende Grafik nutzt die Auflösung des Bildschirms", "Ce qui tourne ou grandit utilise la résolution de l'écran", "Ciò che ruota o cresce usa la risoluzione dello schermo"},
    {"Game Boy Advance colours", "Game-Boy-Advance-Farben", "Couleurs Game Boy Advance", "Colori Game Boy Advance"},
    {"Muted colours, as on the original screen", "Blasse Farben wie auf dem Originalschirm", "Couleurs ternes, comme sur l'écran d'origine", "Colori spenti, come sullo schermo originale"},
    {"3D voxel mode", "3D-Voxel-Modus", "Mode voxel 3D", "Modalità voxel 3D"},
    {"Levels get depth and volume. The right stick moves the camera", "Level mit Tiefe und Volumen. Der rechte Stick bewegt die Kamera",
     "Des niveaux en relief. Le stick droit déplace la caméra", "Livelli con profondità e volume. La levetta destra muove la visuale"},
    {"Pixel grid", "Pixelraster", "Grille de pixels", "Griglia di pixel"},
    {"The mesh of the original screen", "Das Raster des Originalschirms", "La trame de l'écran d'origine", "La trama dello schermo originale"},
    {"Menu language", "Menüsprache", "Langue du menu", "Lingua del menu"},
    {"Game language", "Spielsprache", "Langue du jeu", "Lingua del gioco"},
    {"Automatic", "Automatisch", "Automatique", "Automatica"},
    {"Automatic uses the console's language", "Automatisch: Sprache der Konsole", "Automatique : la langue de la console", "Automatica: la lingua della console"},
    {"Changes from the next text that appears", "Gilt ab dem nächsten Text", "Change à partir du prochain texte", "Cambia dal prossimo testo"},
    {"Invulnerable", "Unverwundbar", "Invulnérable", "Invulnerabile"},
    {"Hits do nothing to you", "Treffer schaden dir nicht", "Les coups ne te font rien", "I colpi non ti fanno nulla"},
    {"Unlimited energy", "Unendlich Energie", "Énergie infinie", "Energia infinita"},
    {"The bar and the tanks stay full", "Leiste und Tanks bleiben voll", "La barre et les réservoirs restent pleins", "La barra e i serbatoi restano pieni"},
    {"All energy tanks", "Alle Energietanks", "Tous les réservoirs d'énergie", "Tutti i serbatoi di energia"},
    {"Five tanks. Stays in your saved game", "Fünf Tanks. Bleibt im Spielstand", "Cinq réservoirs. Reste dans ta sauvegarde", "Cinque serbatoi. Resta nel salvataggio"},
    {"All gears", "Alle Gänge", "Toutes les vitesses", "Tutte le marce"},
    {"Second and third gear in any level", "Zweiter und dritter Gang in jedem Level", "Deuxième et troisième dans tous les niveaux", "Seconda e terza marcia in ogni livello"},
    {"Always in third gear", "Immer im dritten Gang", "Toujours en troisième", "Sempre in terza"},
    {"The drill starts in the top gear", "Der Bohrer startet im höchsten Gang", "La foreuse démarre à la vitesse maximale", "La trivella parte con la marcia più alta"},
    {"Endless drill", "Endlos bohren", "Foreuse sans fin", "Trivella senza fine"},
    {"Spins as long as you hold it. It never shifts up: use it with third gear", "Dreht, solange du hältst. Schaltet nicht: mit dem dritten Gang nutzen", "Tourne tant que tu appuies. Ne change pas de vitesse : utilise la troisième", "Gira finché tieni premuto. Non cambia marcia: usala con la terza"},
    {"Mega drill bit", "Mega-Bohrkopf", "Méga foret", "Mega punta"},
    {"The best bit. Stays in your saved game", "Der beste Kopf. Bleibt im Spielstand", "Le meilleur foret. Reste dans ta sauvegarde", "La punta migliore. Resta nel salvataggio"},
    {"Jump in mid-air", "In der Luft springen", "Sauter en l'air", "Salta in aria"},
    {"Hold A to keep rising", "Halte A, um weiter zu steigen", "Garde A enfoncé pour monter", "Tieni premuto A per salire"},
    {"10,000 chips", "10.000 Chips", "10 000 puces", "10.000 chip"},
    {"Stays in your saved game", "Bleibt im Spielstand", "Reste dans ta sauvegarde", "Resta nel salvataggio"},
    {"All treasures", "Alle Schätze", "Tous les trésors", "Tutti i tesori"},
    {"All areas open", "Alle Gebiete offen", "Toutes les zones ouvertes", "Tutte le zone aperte"},
    {"That slot is empty: press X to save", "Platz leer: Mit X speichern", "Emplacement vide : X pour sauver", "Posto vuoto: premi X per salvare"},
    {"Press L3 or R3 for the menu", "L3 oder R3 öffnet das Menü", "L3 ou R3 pour ouvrir le menu", "Premi L3 o R3 per il menu"},
    {"State saved", "Stand gespeichert", "État sauvegardé", "Stato salvato"},
    {"Could not write to the SD card", "Schreiben auf die SD-Karte ging nicht", "Écriture impossible sur la carte SD", "Impossibile scrivere sulla scheda SD"},
    {"State loaded", "Stand geladen", "État chargé", "Stato caricato"},
    {"That state is damaged or from another version", "Stand beschädigt oder von anderer Version", "État abîmé ou d'une autre version", "Stato rovinato o di un'altra versione"},
    {"Back to where you were", "Zurück, wo du warst", "Retour là où tu étais", "Sei tornato dov'eri"},
};
}  // namespace

uint32_t untranslated = 0;

const char* translate(Id language, const char* es, const char* en) {
    if (language == Spanish) return es;
    if (language == English) return en;
    for (const auto& row : Texts)
        if (!std::strcmp(row[0], en)) return row[language == German ? 1 : language == French ? 2 : 3];
    ++untranslated;
    return en;
}

void set(Dozer* game, uint32_t language) {
    uint8_t* p = dozer_ewram(game) + Current;
    p[0] = uint8_t(language < Count ? language : 0);
    p[1] = p[2] = p[3] = 0;
    dozer_iwram(game)[Kept] = p[0];
}

uint32_t boot(Dozer* game, uint32_t language) {
    static int16_t sound[4096 * 2];
    language = language < Count ? language : 0;
    const auto run = [&](uint16_t keys) {
        DozerStats stats;
        dozer_run_frame(game, keys, &stats);
        dozer_audio(game, sound, 4096);
    };
    // By then the game has read its cartridge. Changing the language earlier makes
    // it take a good saved game for a damaged one.
    constexpr uint32_t Read = 60, Most = 330;   // the screen goes away at 255
    for (uint32_t frame = 1; frame <= Read; ++frame) run(0);
    std::vector<uint8_t> before(dozer_save_state(game, nullptr, 0));
    dozer_save_state(game, before.data(), before.size());
    for (uint32_t frame = Read + 1; frame <= Most; ++frame) {
        // The game stores the whole word when it leaves the screen, and drops the
        // top bit when it picks a text: a mark there shows that moment.
        set(game, language);
        uint8_t& mark = dozer_ewram(game)[Current + 3];
        mark = 0x80;
        run(frame % 16 < 4 ? 1 : 0);
        if (mark) continue;
        set(game, language);
        return frame;
    }
    // With a saved game there is no such screen: back to before the buttons, which
    // would go on through the title and into the game.
    const bool back = dozer_load_state(game, before.data(), before.size());
    set(game, language);
    return back ? Read : 0;
}
}  // namespace language
