// Translations of our own menu text (GitHub: "F10 menu stays English" after the language option,
// 2026-11-29). See nsmbw_menu_text.h.
//
// Drafted by Claude on 2026-11-29 for the developer to review: German, French, Spanish and Italian,
// the languages the PAL disc has (the USA disc has English, French and Spanish). Not checked by a
// native speaker. Nintendo's own words are used where the game has them (German "Knopf" for a Wii
// Remote button). Kept short: a row label has about 300 units before its value, a toggle button 80.
//
// Glyphs: each language's fonts on the disc carry only that language's accents, and the Mario font
// (titles, the rebind prompt's action name) fewer than the message font. nsmbw_menu_art.cpp loads the
// running language's fonts and draws a missing accented letter as its plain letter (French ê -> e).
// projects/nsmbw/tools/check_menu_text_glyphs.py lists every string here that needs that fallback.
//
// Adding a string: add the English literal wrapped in T() at the call site, and a row here.
#include "nsmbw_menu_text.h"

#include "runtime_config.h"

#include <cstdarg>
#include <cstdio>
#include <string_view>
#include <unordered_map>

namespace nsmbw_menu_text {
namespace {

struct Entry {
    const char* en;
    const char* de;
    const char* fr;
    const char* es;
    const char* it;
};

// clang-format off
constexpr Entry kEntries[] = {
    // Options window: title, tabs, prompts
    {"Options", "Optionen", "Options", "Opciones", "Opzioni"},
    {"Graphics", "Grafik", "Graphismes", "Gráficos", "Grafica"},
    {"Audio", "Audio", "Son", "Sonido", "Audio"},
    {"Controls", "Steuerung", "Commandes", "Controles", "Comandi"},
    {"System", "System", "Système", "Sistema", "Sistema"},
    {"Select", "Auswählen", "Choisir", "Elegir", "Scegli"},
    {"Back", "Zurück", "Retour", "Atrás", "Indietro"},
    {"On", "An", "Oui", "Sí", "Sì"},
    {"Off", "Aus", "Non", "No", "No"},
    {"Custom", "Benutzerdefiniert", "Personnalisé", "Personalizado", "Personalizzato"},
    {"Applies after a restart", "Gilt nach einem Neustart", "Effectif après redémarrage", "Se aplica al reiniciar", "Valido dopo il riavvio"},

    // Graphics
    {"Display mode", "Anzeigemodus", "Affichage", "Modo de pantalla", "Schermo"},
    {"Windowed", "Fenster", "Fenêtré", "Ventana", "Finestra"},
    {"Borderless", "Randlos", "Sans bordure", "Sin bordes", "Senza bordi"},
    {"Fullscreen", "Vollbild", "Plein écran", "Pantalla completa", "Schermo intero"},
    {"Resolution", "Auflösung", "Résolution", "Resolución", "Risoluzione"},
    {"Auto (match window)", "Auto (wie Fenster)", "Auto (fenêtre)", "Auto (ventana)", "Auto (finestra)"},
    {"528p (native)", "528p (nativ)", "528p (natif)", "528p (nativa)", "528p (nativa)"},
    {"5K and 6K need frame interpolation off", "5K und 6K brauchen Bildinterpolation aus", "5K et 6K exigent l'interpolation sur Non", "5K y 6K requieren la interpolación en No", "5K e 6K richiedono l'interpolazione su No"},
    {"Aspect ratio", "Seitenverhältnis", "Format d'image", "Relación de aspecto", "Formato"},
    {"21:9 (experimental)", "21:9 (experimentell)", "21:9 (expérimental)", "21:9 (experimental)", "21:9 (sperimentale)"},
    {"4:3 (letterboxed)", "4:3 (mit Balken)", "4:3 (bandes noires)", "4:3 (con bandas)", "4:3 (con bande)"},
    {"Frame interpolation", "Bildinterpolation", "Interpolation", "Interpolación", "Interpolazione"},
    {"Match display", "Wie Bildschirm", "Selon l'écran", "Según pantalla", "Come lo schermo"},
    {"HD texture pack", "HD-Texturpaket", "Pack de textures HD", "Pack de texturas HD", "Pacchetto texture HD"},

    // Audio
    {"Master", "Gesamt", "Général", "General", "Generale"},
    {"Music", "Musik", "Musique", "Música", "Musica"},
    {"Sound effects", "Soundeffekte", "Effets sonores", "Efectos de sonido", "Effetti sonori"},
    {"Menu sounds", "Menüklänge", "Sons des menus", "Sonidos de menú", "Suoni dei menu"},

    // Controls
    {"Player %d", "Spieler %d", "Joueur %d", "Jugador %d", "Giocatore %d"},
    {"Rebind", "Belegen", "Configurer", "Asignar", "Assegna"},
    {"No controller for this player", "Kein Controller für diesen Spieler", "Aucune manette pour ce joueur", "Ningún mando para este jugador", "Nessun controller per questo giocatore"},
    {"Using: %s", "Verwendet: %s", "Utilise : %s", "Usando: %s", "In uso: %s"},
    {"Automatic", "Automatisch", "Automatique", "Automático", "Automatico"},
    {"Keyboard", "Tastatur", "Clavier", "Teclado", "Tastiera"},
    {"None", "Keiner", "Aucune", "Ninguno", "Nessuno"},
    {" (not connected)", " (nicht verbunden)", " (non connectée)", " (no conectado)", " (non collegato)"},
    {"Button prompts", "Tastensymbole", "Icônes des boutons", "Iconos de botones", "Icone dei tasti"},
    {"Motion tilt", "Bewegungsneigung", "Inclinaison", "Inclinación", "Inclinazione"},
    {"Low", "Niedrig", "Faible", "Baja", "Bassa"},
    {"Medium", "Mittel", "Moyenne", "Media", "Media"},
    {"High", "Hoch", "Haute", "Alta", "Alta"},
    {"Roll the controller to tilt platforms", "Controller drehen, um Plattformen zu neigen", "Pivotez la manette pour incliner les plates-formes", "Gira el mando para inclinar plataformas", "Ruota il controller per inclinare le piattaforme"},
    {"Player 1's controller has no motion sensor", "Der Controller von Spieler 1 hat keinen Bewegungssensor", "La manette du joueur 1 n'a pas de capteur de mouvement", "El mando del jugador 1 no tiene sensor de movimiento", "Il controller del giocatore 1 non ha un sensore di movimento"},
    {"Auto (last used device)", "Auto (zuletzt benutzt)", "Auto (dernier utilisé)", "Auto (último usado)", "Auto (ultimo usato)"},
    {"Wii Remote (original)", "Wii-Fernbedienung (Original)", "Wiimote (original)", "Mando de Wii (original)", "Telecomando Wii (originale)"},
    {" (connected)", " (verbunden)", " (connectée)", " (conectado)", " (collegato)"},

    // System
    {"Language", "Sprache", "Langue", "Idioma", "Lingua"},
    {"English", "Englisch", "Anglais", "Inglés", "Inglese"},
    {"German", "Deutsch", "Allemand", "Alemán", "Tedesco"},
    {"French", "Französisch", "Français", "Francés", "Francese"},
    {"Spanish", "Spanisch", "Espagnol", "Español", "Spagnolo"},
    {"Italian", "Italienisch", "Italien", "Italiano", "Italiano"},
    {"Auto (system)", "Auto (System)", "Auto (système)", "Auto (sistema)", "Auto (sistema)"},
    {"Power-up freeze", "Power-up-Pause", "Pause des bonus", "Pausa de potenciadores", "Pausa potenziamenti"},
    {"Off: the level keeps moving while Mario changes size", "Aus: Das Level läuft beim Verwandeln weiter", "Non : pas de pause quand Mario change", "No: el nivel no se detiene al transformarse", "No: niente pausa quando Mario cambia"},
    {"Gameplay", "Spiel", "Jeu", "Juego", "Gioco"},
    // Options menu polish (2026-11-30): Controls renamed Input, the Graphics rows renamed, the Tabs
    // prompt, the empty Mods screen's two steps.
    {"Input", "Eingabe", "Commandes", "Controles", "Comandi"},
    {"Frame rate", "Bildrate", "Images/s", "Fotogramas", "Frame rate"},
    {"Above 60 fps, frames in between are interpolated", "Über 60 fps werden Zwischenbilder berechnet", "Au-dessus de 60 fps, des images sont interpolées", "Por encima de 60 fps se interpolan fotogramas", "Oltre 60 fps i frame intermedi sono interpolati"},
    {"HD textures", "HD-Texturen", "Textures HD", "Texturas HD", "Texture HD"},
    {"Game textures", "Spieltexturen", "Textures du jeu", "Texturas del juego", "Texture del gioco"},
    {"Original", "Original", "D'origine", "Originales", "Originali"},
    {"Smooth", "Weich", "Lissées", "Suavizadas", "Morbide"},
    {"Upscaled", "Hochskaliert", "Agrandies", "Ampliadas", "Ingrandite"},
    {"HD textures are used first when they are on", "HD-Texturen haben Vorrang, wenn sie an sind",
     "Les textures HD passent avant si elles sont activées", "Las texturas HD tienen prioridad si están activadas",
     "Le texture HD hanno la precedenza se attive"},
    {"Anti-aliasing", "Kantenglättung", "Anticrénelage", "Antialiasing", "Antialiasing"},
    {"Tabs", "Reiter", "Onglets", "Pestañas", "Schede"},
    // Input tab by player (2026-11-30).
    {"Buttons", "Tasten", "Boutons", "Botones", "Tasti"},
    {"Same for every player", "Gleich für alle Spieler", "Identique pour tous les joueurs", "Igual para todos los jugadores", "Uguale per tutti i giocatori"},
    {"This controller has no motion sensor", "Dieser Controller hat keinen Bewegungssensor", "Cette manette n'a pas de capteur de mouvement", "Este mando no tiene sensor de movimiento", "Questo controller non ha un sensore di movimento"},
    {"Change this player's buttons", "Tasten dieses Spielers ändern", "Modifier les boutons de ce joueur", "Cambiar los botones de este jugador", "Cambia i tasti di questo giocatore"},
    {"Quit, then hold Shift while the game starts.", "Beenden, dann beim Start Umschalt halten.", "Quittez, puis maintenez Maj au démarrage.", "Sal y mantén Mayús al iniciar el juego.", "Esci e tieni premuto Maiusc all'avvio."},
    {"In setup, choose Mods... and then Add mod...", "Im Setup Mods... und dann Mod hinzufügen... wählen", "Dans la configuration : Mods... puis Ajouter un mod...", "En la configuración: Mods... y luego Añadir mod...", "Nella configurazione: Mod... e poi Aggiungi mod..."},
    {"Infinite lives", "Unendlich Leben", "Vies infinies", "Vidas infinitas", "Vite infinite"},
    {"On: losing a life doesn't lower your lives", "An: Leben werden nicht weniger", "Oui : les vies ne baissent plus", "Sí: no pierdes vidas", "Sì: le vite non calano"},
    {"Death counter", "Tode zählen", "Compteur de morts", "Contador de muertes", "Contatore morti"},
    {"This level", "Dieses Level", "Ce niveau", "Este nivel", "Questo livello"},
    {"Map: level deaths", "Karte: Tode im Level", "Carte : morts du niveau", "Mapa: muertes del nivel", "Mappa: morti del livello"},
    {"Map: best time", "Karte: Bestzeit", "Carte : meilleur temps", "Mapa: mejor tiempo", "Mappa: tempo migliore"},
    {"Deaths in the level you stand on, on this file", "Tode im Level unter dir, in dieser Datei", "Morts dans le niveau choisi, pour ce fichier", "Muertes en el nivel elegido, en este archivo", "Morti nel livello scelto, in questo file"},
    {"Fastest run from the start to the goal pole", "Schnellster Lauf vom Start bis zum Zielpfahl", "Course la plus rapide du départ au drapeau", "Recorrido más rápido de la salida a la meta", "Percorso più veloce dalla partenza al traguardo"},
    {"All levels", "Alle Level", "Tous les niveaux", "Todos los niveles", "Tutti i livelli"},
    {"This level: resets on entering another course", "Dieses Level: neu ab dem nächsten Level", "Ce niveau : remis à zéro au niveau suivant", "Este nivel: vuelve a 0 en otro nivel", "Questo livello: si azzera in un altro livello"},
    {"Deaths", "Tode", "Morts", "Muertes", "Morti"},
    {"Unlimited time", "Unbegrenzte Zeit", "Temps illimité", "Tiempo ilimitado", "Tempo illimitato"},
    {"On: the course clock doesn't count down", "An: Die Zeit läuft nicht ab", "Oui : le chrono ne descend pas", "Sí: el tiempo no baja", "Sì: il tempo non scende"},
    {"Show coins", "Münzen zeigen", "Afficher les pièces", "Mostrar monedas", "Mostra monete"},
    {"Show Star Coins", "Sternmünzen zeigen", "Afficher les pièces étoile", "Mostrar monedas estrella", "Mostra monete stella"},
    {"Show score", "Punkte zeigen", "Afficher le score", "Mostrar puntos", "Mostra punteggio"},
    {"Player collision", "Spieler-Kollision", "Collision joueurs", "Choque entre jugadores", "Collisione giocatori"},
    {"Off: players pass through each other", "Aus: Spieler gehen durcheinander durch", "Non : les joueurs se traversent", "No: los jugadores se atraviesan", "No: i giocatori si attraversano"},
    {"Level timer", "Level-Timer", "Chrono du niveau", "Cronómetro del nivel", "Cronometro livello"},
    {"Stops at the goal pole", "Stoppt am Zielmast", "S'arrête au drapeau", "Se detiene en la meta", "Si ferma al traguardo"},
    {"Restart course", "Level neu starten", "Recommencer le niveau", "Reiniciar nivel", "Ricomincia livello"},
    {"Restart", "Neustart", "Recommencer", "Reiniciar", "Ricomincia"},
    {"Starts the course again from the beginning", "Startet das Level von vorn", "Recommence le niveau depuis le début", "Empieza el nivel desde el principio", "Ricomincia il livello dall'inizio"},
    {"Only in a course", "Nur in einem Level", "Seulement dans un niveau", "Solo dentro de un nivel", "Solo dentro un livello"},
    {"Show FPS", "FPS anzeigen", "Afficher les FPS", "Mostrar FPS", "Mostra FPS"},
    {"Copy filter", "Kopierfilter", "Filtre de copie", "Filtro de copia", "Filtro di copia"},
    {"Title screen", "Titelbild", "Écran titre", "Pantalla de título", "Schermata del titolo"},
    {"Grass", "Wiese", "Prairie", "Pradera", "Prateria"},
    {"Desert", "Wüste", "Désert", "Desierto", "Deserto"},
    {"Snow", "Schnee", "Neige", "Nieve", "Neve"},
    {"Beach", "Strand", "Plage", "Playa", "Spiaggia"},
    {"Forest", "Wald", "Forêt", "Bosque", "Foresta"},
    {"Mountain", "Berge", "Montagne", "Montaña", "Montagna"},
    {"Sky", "Himmel", "Ciel", "Cielo", "Cielo"},
    {"Lava", "Lava", "Lave", "Lava", "Lava"},
    {"Underground", "Untergrund", "Souterrain", "Subterráneo", "Sotterraneo"},
    {"Underwater", "Unterwasser", "Sous l'eau", "Submarino", "Sott'acqua"},
    {"Random", "Zufällig", "Aléatoire", "Aleatorio", "Casuale"},
    {"Shown the next time the title screen loads", "Beim nächsten Titelbild sichtbar", "Visible au prochain écran titre", "Se verá en la próxima pantalla de título", "Visibile alla prossima schermata del titolo"},
    {"Quit game", "Spiel beenden", "Quitter le jeu", "Salir del juego", "Esci dal gioco"},
    {"Quit", "Beenden", "Quitter", "Salir", "Esci"},
    {"Mods", "Mods", "Mods", "Mods", "Mod"},
    {"Add mods in setup: hold Shift when starting", "Mods im Setup hinzufügen: beim Start Umschalt halten", "Ajoutez des mods dans la configuration : maintenez Maj au démarrage", "Añade mods en la configuración: mantén Mayús al iniciar", "Aggiungi mod nella configurazione: tieni premuto Maiusc all'avvio"},
    {"Open", "Aufrufen", "Ouvrir", "Abrir", "Apri"},  // the German font has no Ö
    {"Enabled", "Aktiv", "Activé", "Activado", "Attivo"},
    {"Load order", "Reihenfolge", "Ordre", "Orden", "Ordine"},
    {"%d of %d", "%d von %d", "%d sur %d", "%d de %d", "%d di %d"},
    {"Higher wins where two mods change the same file", "Weiter oben gewinnt, wenn zwei Mods dieselbe Datei ändern", "Le plus haut l'emporte si deux mods changent le même fichier", "Gana el de más arriba si dos mods cambian el mismo archivo", "Vince il più in alto se due mod cambiano lo stesso file"},
    {"Not for this disc", "Nicht für diese Disc", "Pas pour ce disque", "No es para este disco", "Non per questo disco"},
    {"No mods installed", "Keine Mods installiert", "Aucun mod installé", "No hay mods instalados", "Nessuna mod installata"},
    {"No mods running", "Keine Mods aktiv", "Aucun mod actif", "Ningún mod activo", "Nessuna mod attiva"},
    {"Running: %s", "Aktiv: %s", "Actifs : %s", "Activos: %s", "Attive: %s"},
    {"Select a mod to change its settings", "Mod auswählen, um sie einzustellen", "Choisissez un mod pour le régler", "Elige un mod para cambiar sus ajustes", "Scegli una mod per cambiarne le impostazioni"},
    {"Open / close mods", "Mods öffnen / schließen", "Ouvrir / fermer mods", "Abrir / cerrar mods", "Apri / chiudi mod"},
    {"Parts that change game code are left out", "Teile, die den Spielcode ändern, werden weggelassen", "Les parties qui modifient le code du jeu sont ignorées", "Se omiten las partes que cambian el código del juego", "Le parti che cambiano il codice del gioco sono escluse"},
    {"Progress since your last save is lost", "Nicht Gespeichertes geht verloren", "Toute progression non sauvegardée est perdue", "Se pierde lo que no se haya guardado", "I progressi non salvati vanno persi"},
    {"Select again to quit", "Zum Beenden erneut wählen", "Choisir à nouveau pour quitter", "Elige de nuevo para salir", "Scegli di nuovo per uscire"},

    // Bindings screen ("Player N buttons", drawn in the Mario font)
    {"Player %d buttons", "Spieler %d: Tasten", "Touches joueur %d", "Botones jugador %d", "Tasti giocatore %d"},
    {"Course", "Level", "Niveau", "Nivel", "Livello"},
    {"World map", "Weltkarte", "Carte", "Mapa", "Mappa"},
    {"Menus", "Menüs", "Menus", "Menús", "Menu"},
    {"Controller", "Controller", "Manette", "Mando", "Controller"},
    {"%d-%d of %d", "%d-%d von %d", "%d-%d sur %d", "%d-%d de %d", "%d-%d di %d"},
    {"Change", "Belegen", "Modifier", "Cambiar", "Cambia"},
    {"Clear", "Löschen", "Effacer", "Borrar", "Cancella"},
    {"Reset", "Zurücksetzen", "Réinitialiser", "Restablecer", "Ripristina"},
    {"Cancel", "Abbrechen", "Annuler", "Cancelar", "Annulla"},
    {"Press a key for", "Taste drücken für", "Appuyez sur une touche :", "Pulsa una tecla para", "Premi un tasto per"},
    {"Press a button for", "Knopf drücken für", "Appuyez sur un bouton :", "Pulsa un botón para", "Premi un pulsante per"},

    // Action names (nsmbw_controls.cpp, without the Wii button in brackets; the rebind prompt draws
    // them in the Mario font)
    {"Jump", "Springen", "Sauter", "Saltar", "Salto"},
    {"Run / fireball", "Rennen / Feuerball", "Courir / boule de feu", "Correr / bola de fuego", "Corri / palla di fuoco"},
    {"Spin jump", "Drehsprung", "Saut tourbillon", "Salto giratorio", "Salto rotante"},
    {"Bubble", "Blase", "Bulle", "Burbuja", "Bolla"},
    {"Pause", "Pause", "Pause", "Pausa", "Pausa"},
    {"- button", "Minus-Knopf", "Bouton -", "Botón -", "Pulsante -"},
    {"Up / enter door", "Hoch / Tür betreten", "Haut / entrer porte", "Arriba / entrar en puerta", "Su / entra porta"},
    {"Crouch / pipe", "Ducken / Rohr", "S'accroupir / tuyau", "Agacharse / tubería", "Abbassati / tubo"},
    {"Left", "Links", "Gauche", "Izquierda", "Sinistra"},
    {"Right", "Rechts", "Droite", "Derecha", "Destra"},
    {"Tilt remote left", "Nach links neigen", "Incliner vers la gauche", "Inclinar a la izquierda", "Inclina a sinistra"},
    {"Tilt remote right", "Nach rechts neigen", "Incliner vers la droite", "Inclinar a la derecha", "Inclina a destra"},
    {"Enter course", "Level betreten", "Entrer dans le niveau", "Entrar en el nivel", "Entra nel livello"},
    {"Items", "Items", "Objets", "Objetos", "Oggetti"},
    {"Look around", "Umsehen", "Regarder", "Mirar alrededor", "Guarda intorno"},
    {"Menu", "Menü", "Menu", "Menú", "Menu"},
    {"Shake", "Schütteln", "Secouer", "Agitar", "Scuoti"},
    {"Up", "Hoch", "Haut", "Arriba", "Su"},
    {"Down", "Runter", "Bas", "Abajo", "In basso"},
    {"Confirm", "Bestätigen", "Confirmer", "Confirmar", "Conferma"},
    {"A button", "A-Knopf", "Bouton A", "Botón A", "Pulsante A"},
    {"+ button", "Plus-Knopf", "Bouton +", "Botón +", "Pulsante +"},
    {"Open / close options", "Optionsmenü", "Ouvrir / fermer options", "Abrir / cerrar opciones", "Apri / chiudi opzioni"},
    {"Previous tab", "Vorheriger Reiter", "Onglet précédent", "Pestaña anterior", "Scheda precedente"},
    {"Next tab", "Nächster Reiter", "Onglet suivant", "Pestaña siguiente", "Scheda successiva"},

    // Cutscene skip and title quit prompts: "Press (button) to skip"
    {"Press", "Drücke", "Appuyez sur", "Pulsa", "Premi"},
    {"to skip", "zum Überspringen", "pour passer", "para saltar", "per saltare"},
    {"to quit", "zum Beenden", "pour quitter", "para salir", "per uscire"},
};
// clang-format on

const char* Pick(const Entry& e, uint8_t language) noexcept {
    switch (language) {
    case RuntimeConfigFile::kLanguageGerman: return e.de;
    case RuntimeConfigFile::kLanguageFrench: return e.fr;
    case RuntimeConfigFile::kLanguageSpanish: return e.es;
    case RuntimeConfigFile::kLanguageItalian: return e.it;
    default: return e.en;
    }
}

} // namespace

const char* T(const char* english) noexcept {
    if (english == nullptr) return "";
    // Fixed for the run, like the game's own language (it is read at boot; a change in F10 applies
    // after a restart, and the menu says so).
    static const uint8_t language = RuntimeConfigFile::RunningLanguage();
    if (language == RuntimeConfigFile::kLanguageEnglish) return english;
    static const std::unordered_map<std::string_view, const Entry*> table = [] {
        std::unordered_map<std::string_view, const Entry*> m;
        for (const Entry& e : kEntries) m.emplace(e.en, &e);
        return m;
    }();
    const auto it = table.find(english);
    return it != table.end() ? Pick(*it->second, language) : english;
}

std::string Fmt(const char* format, ...) {
    char buf[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    return buf;
}

const char* LanguageFolderPrefix(uint8_t language) noexcept {
    switch (language) {
    case RuntimeConfigFile::kLanguageGerman: return "Ger";
    case RuntimeConfigFile::kLanguageFrench: return "Fra";
    case RuntimeConfigFile::kLanguageSpanish: return "Spa";
    case RuntimeConfigFile::kLanguageItalian: return "Ita";
    case RuntimeConfigFile::kLanguageTraditionalChinese: return "TW";
    case RuntimeConfigFile::kLanguageKorean: return "Kor";
    default: return "Eng";
    }
}

} // namespace nsmbw_menu_text
