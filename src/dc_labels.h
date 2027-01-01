/* Names of the PlayStation 2 pad and card, as this port shows them. To see the
 * original ones again, take away the uses of this file.
 *
 * What is not a text: the "L2" of the button beside the minimap is only for the
 * pointer here, so it is drawn without letters, and "HELP" with a triangle is not
 * drawn: here Y, held, opens that help. */
#ifndef AOE2DC_DC_LABELS_H
#define AOE2DC_DC_LABELS_H

#include <stdint.h>
#include <string.h>

enum { DC_LABEL_PS2_HELP = 0, DC_LABEL_PS2_L2 = 0 }; /* draw those two pictures whole */

/* Fonts, between two bytes 0x11: 3 circle, 4 cross, 5 triangle, 6 square. The
 * circle gives orders and the cross selects, as B and A do here. */
static inline int dc_label_symbol(int symbol) {
    return symbol == 3 ? 'B' : symbol == 4 ? 'A' : 0;
}

/* Strings that change, by id, in the order of ps2_ui_language(): EN, FR, GR, IT,
 * SP (Latin-1). The words are of this port, not of the game. */
static const struct {
    uint16_t id;
    const char *text[5];
} dc_labels[] = {
    {4952,
        {"VMU\nKeep, resume or erase your games",
         "VMU\nGarder, reprendre ou effacer vos parties",
         "VMU\nEigene Spiele sichern, fortsetzen, entfernen",
         "VMU\nConserva, riprendi o cancella le tue partite",
         "VMU\nConserva, retoma o elimina tus partidas"}},
    {9293,
        {"VMU",
         "VMU",
         "VMU",
         "VMU",
         "VMU"}},
    /* 61000 and 61001 are not of the original: the last row of the main menu */
    {61000,
        {"Credits",
         "Cr\351dits",
         "Credits",
         "Crediti",
         "Cr\351ditos"}},
    {61001,
        {"Who made this port for Dreamcast, and what is new in each version.",
         "L'auteur de ce portage pour Dreamcast et les nouveaut\351s de chaque version.",
         "Wer diese Portierung f\374r Dreamcast gemacht hat und was in jeder Version neu ist.",
         "Chi ha realizzato questo port per Dreamcast e le novit\340 di ogni versione.",
         "Qui\351n ha hecho este port para Dreamcast y las novedades de cada versi\363n."}},
    /* the pad has no buttons under a stick: the triggers take their place */
    {9530,
        {"Select with the triggers",
         "S\351lection avec les g\342chettes",
         "Auswahl mit den Triggern",
         "Selezione con i grilletti",
         "Seleccionar con los gatillos"}},
    {31162,
        {"If the box is marked, the triggers work as the buttons of a mouse: L is the "
         "left one and R the right one. What they did before is done with X held down.",
         "Si la case est coch\351e, les g\342chettes servent de boutons de souris : L "
         "pour le gauche, R pour le droit. Leur fonction habituelle s'obtient en gardant "
         "X appuy\351.",
         "Ist das K\344stchen markiert, dienen die Trigger als Maustasten: L ist die "
         "linke, R die rechte. Was sie sonst tun, geht dann mit gehaltener X-Taste.",
         "Se la casella \350 selezionata, i grilletti fanno da pulsanti del mouse: L il "
         "sinistro e R il destro. Ci\362 che facevano prima si ottiene tenendo premuto X.",
         "Si la casilla est\341 marcada, los gatillos hacen de botones del rat\363n: L es "
         "el izquierdo y R el derecho. Lo que hac\355an antes se hace con X pulsada."}},
    /* L1 and R1 are X and Y held down */
    {42122,
        {"Select to highlight this %s. Hold down X and press \021\004\021 to unselect. "
         "Hold down Y and press \021\004\021 to select like units.",
         "S\351lectionner pour ne garder que : %s. Avec X appuy\351, \021\004\021 retire "
         "l'unit\351. Avec Y appuy\351, \021\004\021 garde celles du m\352me type.",
         "Nur diese Einheit w\344hlen: %s. Mit gehaltener X-Taste nimmt \021\004\021 sie "
         "heraus. Mit gehaltener Y-Taste w\344hlt \021\004\021 alle dieser Art.",
         "Seleziona solo questa unit\340: %s. Con X premuto, \021\004\021 la toglie. Con "
         "Y premuto, \021\004\021 sceglie quelle dello stesso tipo.",
         "Quedarse solo con: %s. Con X pulsada, \021\004\021 quita la unidad. Con Y "
         "pulsada, \021\004\021 deja las del mismo tipo."}},
    {43122,
        {"Select to highlight this %s. Hold down X and press \021\004\021 to unselect. "
         "Hold down Y and press \021\004\021 to select like units.",
         "S\351lectionner pour ne garder que : %s. Avec X appuy\351, \021\004\021 retire "
         "l'unit\351. Avec Y appuy\351, \021\004\021 garde celles du m\352me type.",
         "Nur diese Einheit w\344hlen: %s. Mit gehaltener X-Taste nimmt \021\004\021 sie "
         "heraus. Mit gehaltener Y-Taste w\344hlt \021\004\021 alle dieser Art.",
         "Seleziona solo questa unit\340: %s. Con X premuto, \021\004\021 la toglie. Con "
         "Y premuto, \021\004\021 sceglie quelle dello stesso tipo.",
         "Quedarse solo con: %s. Con X pulsada, \021\004\021 quita la unidad. Con Y "
         "pulsada, \021\004\021 deja las del mismo tipo."}},
    /* the triangle is the button above, as Y here */
    {49000,
        {"Keep Y down to read more.",
         "Gardez Y appuy\351 pour en lire plus.",
         "Y halten, um mehr zu lesen.",
         "Tieni gi\371 Y per leggere altro.",
         "Deja pulsada Y para leer m\341s."}},
    {50100,
        {"Reading\nthe VMU\n",
         "Lecture\nde la VMU\n",
         "VMU wird\ngelesen\n",
         "Lettura\ndella VMU\n",
         "Leyendo\nla VMU\n"}},
    {50101,
        {"Writing\nthe VMU\n",
         "\311criture\nsur la VMU\n",
         "VMU wird\nbeschrieben\n",
         "Scrittura\nsulla VMU\n",
         "Escribiendo\nen la VMU\n"}},
    {50110,
        {"Looking for a VMU...",
         "Recherche\nd'une VMU...",
         "VMU wird gesucht...",
         "Ricerca di una VMU...",
         "Buscando una VMU..."}},
    {50111,
        {"Leave the VMU\nin its slot\nfor now",
         "Laissez la VMU\nen place\npour le moment",
         "VMU jetzt bitte\nstecken lassen",
         "Lascia la VMU\nal suo posto\nper ora",
         "Deja la VMU puesta\npor ahora"}},
    {50112,
        {"No VMU found",
         "Aucune VMU trouv\351e",
         "Keine VMU gefunden",
         "Nessuna VMU trovata",
         "No se encuentra\nninguna VMU"}},
    {50113,
        {"Put a VMU in\nthe controller.",
         "Ins\351rez une VMU\ndans la manette.",
         "Bitte eine VMU\nin den Controller\nstecken.",
         "Inserisci una VMU\nnel controller.",
         "Pon una VMU\nen el mando."}},
    {50118,
        {"The VMU does\nnot answer.",
         "La VMU ne\nr\351pond pas.",
         "Die VMU\nantwortet nicht.",
         "La VMU\nnon risponde.",
         "La VMU\nno responde."}},
    {50125,
        {"The VMU could\nnot be written",
         "\311criture impossible\nsur la VMU",
         "VMU konnte nicht\nbeschrieben werden",
         "Impossibile scrivere\nsulla VMU",
         "No se ha podido\nescribir en la VMU"}},
    {50126,
        {"The VMU could\nnot be read.",
         "Lecture impossible\nde la VMU.",
         "VMU konnte nicht\ngelesen werden.",
         "Impossibile leggere\nla VMU.",
         "No se ha podido\nleer la VMU."}},
    {50127,
        {"The VMU is full.",
         "La VMU est pleine.",
         "Die VMU ist voll.",
         "La VMU \350 piena.",
         "La VMU est\341 llena."}},
    {50137,
        {"This VMU has\nno games.",
         "Aucune partie\nsur cette VMU.",
         "Keine Spiele\nauf dieser VMU.",
         "Nessuna partita\nin questa VMU.",
         "Esta VMU\nno tiene partidas."}},
};

/* For the tests: a line that names a button or a card of the PlayStation 2. */
static inline int dc_label_foreign(const char *line) {
    static const char *const names[] = {"PS2", "DUALSHOCK", "MEMORY CARD", "L1", "L2", "L3",
                                        "R1", "R2", "R3", "\021\005", "\021\006"};
    for(unsigned i = 0; i < sizeof names / sizeof names[0]; ++i)
        if(strstr(line, names[i]) != 0)
            return 1;
    return 0;
}

static inline const char *dc_label_text(unsigned id, int language) {
    for(unsigned i = 0; i < sizeof dc_labels / sizeof dc_labels[0]; ++i)
        if(dc_labels[i].id == id && language >= 0 && language < 5)
            return dc_labels[i].text[language];
    return 0;
}

#endif
