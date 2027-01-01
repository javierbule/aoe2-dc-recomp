#!/usr/bin/env python3
"""Generates src/dc_instructions_text.h: the Dreamcast controller wording of
the original Control Instructions pages (SMENU 1DA1F30/1DA2FF0/1DA5AD0).

The PS2 strings (55008..55041) describe DualShock buttons; these replace only
the button-specific text, in the five languages of ps2_ui_language() (EN, FR,
GR, IT, SP) and in the same single-byte Latin-1 encoding as the original
string tables.  Run:  python3 tools/gen_dc_instructions_text.py"""
import os
import sys

KEYS = [
    "LABEL_A", "LABEL_B", "LABEL_X", "LABEL_Y", "LABEL_R", "LABEL_L", "LABEL_STICK",
    "DESC_A", "DESC_B", "DESC_X", "DESC_Y", "DESC_TRIGGER", "DESC_PANEL", "DESC_STICK",
    "DESC_DPAD", "DESC_START", "MOUSE_STICK", "MOUSE_A", "MOUSE_B", "OPTIONS_HELP",
]

TEXT = {
    "EN": [
        "A button",
        "B button",
        "X button",
        "Y button",
        "R trigger",
        "L trigger",
        "Analog stick",
        "In a menu, confirms selection. On the game screen, selects a unit, uses the "
        "command button under the cursor or places a building.",
        "In a menu, cancels selection. On the game screen, confirms a unit's destination "
        "or target, or cancels the placement of a building.",
        "On the game screen, carries out the highlighted command. While it is held down, "
        "the stick and the directional buttons scroll the map.",
        "On the game screen, highlights the next command. Hold it down to read more "
        "help, and while selecting with the A button to add units.",
        "On the game screen, the directional buttons go from moving the cursor to "
        "jumping between buttons, and back. With X held down, selects your next unit.",
        "On the game screen, changes the size of the information panel.",
        "Moves the cursor.",
        "Used to select options. On the game screen, moves the cursor.",
        "In a menu, confirms selection. On the game screen, opens and closes the System "
        "Menu.",
        "Analog stick = cursor movement",
        "A button = left click",
        "B button = right click",
        "Check how to operate the Dreamcast controller and mouse.",
    ],
    "FR": [
        "Bouton A",
        "Bouton B",
        "Bouton X",
        "Bouton Y",
        "Gâchette R",
        "Gâchette L",
        "Stick analogique",
        "Dans un menu, valide la sélection. Sur l'écran de jeu, sélectionne une unité, "
        "utilise le bouton de commande sous le curseur ou place un bâtiment.",
        "Dans un menu, annule la sélection. Sur l'écran de jeu, confirme la destination "
        "ou la cible d'une unité, ou annule le placement d'un bâtiment.",
        "Sur l'écran de jeu, exécute la commande en surbrillance. Tant qu'il est "
        "enfoncé, le stick et les touches directionnelles font défiler la carte.",
        "Sur l'écran de jeu, passe à la commande suivante. Maintenez-le enfoncé pour "
        "lire plus d'aide, ou en sélectionnant avec A pour ajouter des unités.",
        "Sur l'écran de jeu, les touches directionnelles déplacent le curseur ou sautent "
        "de bouton en bouton. Avec X enfoncé, sélectionne votre unité suivante.",
        "Sur l'écran de jeu, change la taille du panneau d'informations.",
        "Déplace le curseur.",
        "Permet de choisir les options. Sur l'écran de jeu, déplace le curseur.",
        "Dans un menu, valide la sélection. Sur l'écran de jeu, ouvre et ferme le menu "
        "Système.",
        "Stick analogique = déplacement du curseur",
        "Bouton A = clic gauche",
        "Bouton B = clic droit",
        "Consulter le fonctionnement de la manette et de la souris Dreamcast.",
    ],
    "GR": [
        "A-Taste",
        "B-Taste",
        "X-Taste",
        "Y-Taste",
        "R-Trigger",
        "L-Trigger",
        "Analog-Stick",
        "Bestätigt im Menü die Auswahl. Wählt im Spielbildschirm eine Einheit aus, "
        "verwendet die Befehlsschaltfläche unter dem Cursor oder platziert ein Gebäude.",
        "Bricht im Menü die Auswahl ab. Bestätigt im Spielbildschirm das Ziel einer "
        "Einheit oder bricht das Platzieren eines Gebäudes ab.",
        "Führt im Spielbildschirm den hervorgehobenen Befehl aus. Solange sie gedrückt "
        "ist, verschieben Stick und Steuerkreuz die Karte.",
        "Hebt im Spielbildschirm den nächsten Befehl hervor. Gedrückt halten, um mehr "
        "Hilfe zu lesen oder um mit der A-Taste Einheiten hinzuzufügen.",
        "Schaltet im Spielbildschirm das Steuerkreuz um: Cursor bewegen oder von "
        "Schaltfläche zu Schaltfläche springen. Mit gehaltener X-Taste: nächste Einheit.",
        "Ändert im Spielbildschirm die Größe des Informationsfelds.",
        "Bewegt den Cursor.",
        "Zum Auswählen von Optionen. Bewegt im Spielbildschirm den Cursor.",
        "Bestätigt im Menü die Auswahl. Öffnet und schließt im Spielbildschirm das "
        "Systemmenü.",
        "Analog-Stick = Cursor bewegen",
        "A-Taste = Linksklick",
        "B-Taste = Rechtsklick",
        "Bedienung von Dreamcast-Controller und -Maus anzeigen.",
    ],
    "IT": [
        "Pulsante A",
        "Pulsante B",
        "Pulsante X",
        "Pulsante Y",
        "Grilletto R",
        "Grilletto L",
        "Levetta analogica",
        "Nei menu, conferma la selezione. Nella schermata di gioco, seleziona un'unità, "
        "usa il pulsante di comando sotto il cursore o colloca un edificio.",
        "Nei menu, annulla la selezione. Nella schermata di gioco, conferma la "
        "destinazione o il bersaglio di un'unità, oppure annulla il posizionamento di un "
        "edificio.",
        "Nella schermata di gioco, esegue il comando evidenziato. Finché è premuto, la "
        "levetta e la croce direzionale fanno scorrere la mappa.",
        "Nella schermata di gioco, evidenzia il comando successivo. Tienilo premuto per "
        "leggere altro aiuto, o mentre selezioni con A per aggiungere unità.",
        "Nella schermata di gioco, la croce direzionale passa dal muovere il cursore al "
        "saltare tra i pulsanti. Con X premuto, seleziona l'unità successiva.",
        "Nella schermata di gioco, cambia la dimensione del pannello informazioni.",
        "Sposta il cursore.",
        "Consente di scegliere le opzioni. Nella schermata di gioco, sposta il cursore.",
        "Nei menu, conferma la selezione. Nella schermata di gioco, apre e chiude il "
        "menu di sistema.",
        "Levetta analogica = movimento del cursore",
        "Pulsante A = clic sinistro",
        "Pulsante B = clic destro",
        "Consulta l'uso del controller e del mouse Dreamcast.",
    ],
    "SP": [
        "Botón A",
        "Botón B",
        "Botón X",
        "Botón Y",
        "Gatillo R",
        "Gatillo L",
        "Stick analógico",
        "En un menú, confirma la selección. En la pantalla de juego, selecciona una "
        "unidad, usa el botón de comando bajo el cursor o coloca un edificio.",
        "En un menú, cancela la selección. En la pantalla de juego, confirma el destino "
        "o el objetivo de una unidad, o cancela la colocación de un edificio.",
        "En la pantalla de juego, ejecuta el comando resaltado. Mientras se mantiene "
        "pulsado, el stick y la cruceta desplazan el mapa.",
        "En la pantalla de juego, resalta el comando siguiente. Mantenlo pulsado para "
        "leer más ayuda, o mientras seleccionas con A para añadir unidades.",
        "En la pantalla de juego, la cruceta pasa de mover el cursor a saltar de botón "
        "en botón, y al revés. Con X pulsado, selecciona tu siguiente unidad.",
        "En la pantalla de juego, cambia el tamaño del panel de información.",
        "Mueve el cursor.",
        "Sirve para elegir opciones. En la pantalla de juego, mueve el cursor.",
        "En un menú, confirma la selección. En la pantalla de juego, abre y cierra el "
        "menú del sistema.",
        "Stick analógico = movimiento del cursor",
        "Botón A = clic izquierdo",
        "Botón B = clic derecho",
        "Consulta el manejo del mando y el ratón de Dreamcast.",
    ],
}
LANGUAGES = ["EN", "FR", "GR", "IT", "SP"]


def c_literal(text):
    out, hex_pending = [], False
    for byte in text.encode("latin-1"):
        ch = chr(byte)
        if byte >= 0x80:
            out.append("\\x%02x" % byte)
            hex_pending = True
            continue
        if hex_pending and ch in "0123456789abcdefABCDEF":
            out.append('" "')
        hex_pending = False
        out.append("\\" + ch if ch in '"\\' else ch)
    return '"' + "".join(out) + '"'


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        root, "src", "dc_instructions_text.h")
    for lang in LANGUAGES:
        assert len(TEXT[lang]) == len(KEYS), lang
    with open(path, "w") as f:
        f.write("/* Generated by tools/gen_dc_instructions_text.py; do not edit. */\n")
        f.write("#ifndef AOE2DC_DC_INSTRUCTIONS_TEXT_H\n")
        f.write("#define AOE2DC_DC_INSTRUCTIONS_TEXT_H\n\n")
        f.write("enum {\n")
        for key in KEYS:
            f.write("    DC_INSTR_%s,\n" % key)
        f.write("    DC_INSTR_TEXT_COUNT\n};\n\n")
        f.write("/* Rows follow ps2_ui_language(): EN, FR, GR, IT, SP (Latin-1).\n"
                " * Define DC_INSTRUCTIONS_TEXT_KEYS_ONLY to include only the keys. */\n")
        f.write("#ifndef DC_INSTRUCTIONS_TEXT_KEYS_ONLY\n")
        f.write("static const char *const dc_instructions_text[%d][DC_INSTR_TEXT_COUNT] = {\n"
                % len(LANGUAGES))
        for lang in LANGUAGES:
            f.write("    { /* %s */\n" % lang)
            for text in TEXT[lang]:
                f.write("        %s,\n" % c_literal(text))
            f.write("    },\n")
        f.write("};\n#endif\n\n#endif\n")


if __name__ == "__main__":
    main()
