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
    /* the pad has no buttons under a stick */
    {9530,
        {"Stick buttons (not on this pad)",
         "Touches des sticks (absentes ici)",
         "Stick-Tasten (hier nicht vorhanden)",
         "Tasti degli stick (qui assenti)",
         "Botones de los sticks (aqu\355 no hay)"}},
    /* one of several units selected: the button picks it, and there is none to leave it out */
    {42122,
        {"Keep just this one: %s.",
         "Garder uniquement : %s.",
         "Nur diese Einheit behalten: %s.",
         "Tieni soltanto: %s.",
         "Quedarse solo con: %s."}},
    {43122,
        {"Keep just this one: %s.",
         "Garder uniquement : %s.",
         "Nur diese Einheit behalten: %s.",
         "Tieni soltanto: %s.",
         "Quedarse solo con: %s."}},
    /* with the pad there is no frame to drag */
    {44015,
        {"This pad adds units one by one: keep Y down and press \021\004\021 over every "
         "soldier. \021\003\021 then sends the whole group. March them to the flag ahead.",
         "Cette manette ajoute les unit\351s une \340 une : gardez Y appuy\351 et pressez "
         "\021\004\021 sur chaque soldat. \021\003\021 envoie ensuite tout le groupe. "
         "Menez-le au drapeau devant vous.",
         "Mit diesem Controller kommt eine Einheit nach der anderen dazu: Y halten und "
         "\021\004\021 \374ber jedem Soldaten dr\374cken. \021\003\021 schickt dann die ganze "
         "Gruppe los. F\374hren Sie sie zur Flagge vor Ihnen.",
         "Con questo controller le unit\340 si aggiungono una alla volta: tieni gi\371 Y e "
         "premi \021\004\021 sopra ogni soldato. \021\003\021 poi invia tutto il gruppo. "
         "Portalo alla bandiera pi\371 avanti.",
         "Con este mando las unidades se a\361aden de una en una: deja pulsada Y y pulsa "
         "\021\004\021 encima de cada soldado. \021\003\021 env\355a despu\351s a todo el "
         "grupo. Ll\351valo a la bandera que tienes delante."}},
    {44020,
        {"Well done. Your men are further south: push the pointer against the lower edge "
         "until they come into view. Then keep Y down and press \021\004\021 over each one to "
         "form the group again.",
         "Bravo. Vos hommes sont plus au sud : poussez le pointeur contre le bord "
         "inf\351rieur pour les retrouver. Gardez ensuite Y appuy\351 et pressez \021\004\021 "
         "sur chacun pour reformer le groupe.",
         "Sehr gut. Ihre M\344nner stehen weiter s\374dlich: Schieben Sie den Zeiger an den "
         "unteren Rand, bis sie erscheinen. Dann Y halten und \021\004\021 \374ber jedem "
         "dr\374cken, um die Gruppe neu zu bilden.",
         "Ottimo. I tuoi uomini sono pi\371 a sud: spingi il puntatore contro il bordo "
         "inferiore finch\351 appaiono. Poi tieni gi\371 Y e premi \021\004\021 sopra "
         "ciascuno per riformare il gruppo.",
         "Muy bien. Tus hombres est\341n m\341s al sur: lleva el puntero contra el borde de "
         "abajo hasta que aparezcan. Despu\351s deja pulsada Y y pulsa \021\004\021 encima de "
         "cada uno para volver a formar el grupo."}},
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
