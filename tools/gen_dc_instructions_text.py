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
    "DESC_A", "DESC_B", "DESC_X", "DESC_Y", "DESC_TRIGGER", "DESC_STICK", "DESC_DPAD",
    "DESC_START", "MOUSE_STICK", "MOUSE_A", "MOUSE_B", "PAGE_COMMAND", "PAGE_SYSTEM",
    "PAGE_DRAG", "OPTIONS_HELP",
]

TEXT = {
    "EN": [
        "A button", "B button", "X button", "Y button", "R trigger", "L trigger",
        "Analog stick",
        "In a menu, confirms selection. On the game screen, selects a unit, uses the "
        "command button under the cursor or places a building.",
        "In a menu, cancels selection. On the game screen, confirms a unit's destination "
        "or target, or cancels the placement of a building.",
        "On the game screen, carries out the highlighted command of the selected unit "
        "or building.",
        "On the game screen, highlights the next command. Hold it down while selecting "
        "with the A button to add units to the current selection.",
        "On the game screen, centers the view on your next unit and selects it.",
        "Moves the cursor.",
        "Used to select options. On the game screen, scrolls the map.",
        "In a menu, confirms selection. On the game screen, opens and closes the "
        "System Menu.",
        "Analog stick = cursor movement", "A button = left click", "B button = right click",
        "The commands of the selected unit or building appear in the Command window. "
        "Press the Y button to highlight the next command and the X button to carry it "
        "out, or point at a command button and press the A button.",
        "Press the START button on the game screen and the System Menu will appear. "
        "Press the START button again to close it.",
        "Drag selection uses the Dreamcast mouse: hold down the left button near the "
        "units and move the mouse, and a square frame appears. All the units inside the "
        "square are selected. With the controller, hold down the Y button and press "
        "the A button to add units to the selection.",
        "Check how to operate the Dreamcast controller and mouse.",
    ],
    "FR": [
        "Bouton A", "Bouton B", "Bouton X", "Bouton Y", "Gâchette R", "Gâchette L",
        "Stick analogique",
        "Dans un menu, valide la sélection. Sur l'écran de jeu, sélectionne une unité, "
        "utilise le bouton de commande sous le curseur ou place un bâtiment.",
        "Dans un menu, annule la sélection. Sur l'écran de jeu, confirme la destination "
        "ou la cible d'une unité, ou annule le placement d'un bâtiment.",
        "Sur l'écran de jeu, exécute la commande en surbrillance de l'unité ou du "
        "bâtiment sélectionné.",
        "Sur l'écran de jeu, met en surbrillance la commande suivante. Maintenez-le "
        "enfoncé en sélectionnant avec le bouton A pour ajouter des unités à la sélection.",
        "Sur l'écran de jeu, centre la vue sur votre unité suivante et la sélectionne.",
        "Déplace le curseur.",
        "Permet de choisir les options. Sur l'écran de jeu, fait défiler la carte.",
        "Dans un menu, valide la sélection. Sur l'écran de jeu, ouvre et ferme le menu "
        "Système.",
        "Stick analogique = déplacement du curseur", "Bouton A = clic gauche",
        "Bouton B = clic droit",
        "Les commandes de l'unité ou du bâtiment sélectionné apparaissent dans la fenêtre "
        "de commandes. Appuyez sur le bouton Y pour mettre en surbrillance la commande "
        "suivante et sur le bouton X pour l'exécuter, ou pointez un bouton de commande "
        "et appuyez sur le bouton A.",
        "Appuyez sur le bouton START sur l'écran de jeu pour afficher le menu Système. "
        "Appuyez de nouveau sur START pour le fermer.",
        "La sélection par cadre utilise la souris Dreamcast : maintenez le bouton gauche "
        "enfoncé près des unités et déplacez la souris pour tracer un cadre. Toutes les "
        "unités à l'intérieur sont sélectionnées. Avec la manette, maintenez le bouton Y "
        "et appuyez sur le bouton A pour ajouter des unités à la sélection.",
        "Consulter le fonctionnement de la manette et de la souris Dreamcast.",
    ],
    "GR": [
        "A-Taste", "B-Taste", "X-Taste", "Y-Taste", "R-Trigger", "L-Trigger",
        "Analog-Stick",
        "Bestätigt im Menü die Auswahl. Wählt im Spielbildschirm eine Einheit aus, "
        "verwendet die Befehlsschaltfläche unter dem Cursor oder platziert ein Gebäude.",
        "Bricht im Menü die Auswahl ab. Bestätigt im Spielbildschirm das Ziel einer "
        "Einheit oder bricht das Platzieren eines Gebäudes ab.",
        "Führt im Spielbildschirm den hervorgehobenen Befehl der ausgewählten Einheit "
        "oder des ausgewählten Gebäudes aus.",
        "Hebt im Spielbildschirm den nächsten Befehl hervor. Halten Sie die Taste "
        "gedrückt, während Sie mit der A-Taste auswählen, um Einheiten zur Auswahl "
        "hinzuzufügen.",
        "Zentriert im Spielbildschirm die Ansicht auf Ihre nächste Einheit und wählt "
        "sie aus.",
        "Bewegt den Cursor.",
        "Zum Auswählen von Optionen. Verschiebt im Spielbildschirm die Karte.",
        "Bestätigt im Menü die Auswahl. Öffnet und schließt im Spielbildschirm das "
        "Systemmenü.",
        "Analog-Stick = Cursor bewegen", "A-Taste = Linksklick", "B-Taste = Rechtsklick",
        "Die Befehle der ausgewählten Einheit oder des ausgewählten Gebäudes erscheinen "
        "im Befehlsfenster. Drücken Sie die Y-Taste, um den nächsten Befehl "
        "hervorzuheben, und die X-Taste, um ihn auszuführen, oder zeigen Sie auf eine "
        "Befehlsschaltfläche und drücken Sie die A-Taste.",
        "Drücken Sie im Spielbildschirm die START-Taste, um das Systemmenü anzuzeigen. "
        "Drücken Sie erneut START, um es zu schließen.",
        "Für die Rahmenauswahl wird die Dreamcast-Maus verwendet: Halten Sie die linke "
        "Maustaste in der Nähe der Einheiten gedrückt und bewegen Sie die Maus, um einen "
        "Rahmen aufzuziehen. Alle Einheiten innerhalb des Rahmens werden ausgewählt. "
        "Halten Sie mit dem Controller die Y-Taste gedrückt und drücken Sie die A-Taste, "
        "um Einheiten zur Auswahl hinzuzufügen.",
        "Bedienung von Dreamcast-Controller und -Maus anzeigen.",
    ],
    "IT": [
        "Pulsante A", "Pulsante B", "Pulsante X", "Pulsante Y", "Grilletto R",
        "Grilletto L", "Levetta analogica",
        "Nei menu, conferma la selezione. Nella schermata di gioco, seleziona un'unità, "
        "usa il pulsante di comando sotto il cursore o colloca un edificio.",
        "Nei menu, annulla la selezione. Nella schermata di gioco, conferma la "
        "destinazione o il bersaglio di un'unità, oppure annulla il posizionamento di "
        "un edificio.",
        "Nella schermata di gioco, esegue il comando evidenziato dell'unità o "
        "dell'edificio selezionato.",
        "Nella schermata di gioco, evidenzia il comando successivo. Tienilo premuto "
        "mentre selezioni con il pulsante A per aggiungere unità alla selezione.",
        "Nella schermata di gioco, centra la visuale sulla tua unità successiva e la "
        "seleziona.",
        "Sposta il cursore.",
        "Consente di scegliere le opzioni. Nella schermata di gioco, fa scorrere la mappa.",
        "Nei menu, conferma la selezione. Nella schermata di gioco, apre e chiude il menu "
        "di sistema.",
        "Levetta analogica = movimento del cursore", "Pulsante A = clic sinistro",
        "Pulsante B = clic destro",
        "I comandi dell'unità o dell'edificio selezionato compaiono nella finestra dei "
        "comandi. Premi il pulsante Y per evidenziare il comando successivo e il pulsante "
        "X per eseguirlo, oppure punta un pulsante di comando e premi il pulsante A.",
        "Premi il pulsante START nella schermata di gioco per visualizzare il menu di "
        "sistema. Premi di nuovo START per chiuderlo.",
        "La selezione a riquadro usa il mouse Dreamcast: tieni premuto il pulsante "
        "sinistro vicino alle unità e sposta il mouse per tracciare un riquadro. Tutte "
        "le unità all'interno vengono selezionate. Con il controller, tieni premuto il "
        "pulsante Y e premi il pulsante A per aggiungere unità alla selezione.",
        "Consulta l'uso del controller e del mouse Dreamcast.",
    ],
    "SP": [
        "Botón A", "Botón B", "Botón X", "Botón Y", "Gatillo R", "Gatillo L",
        "Stick analógico",
        "En un menú, confirma la selección. En la pantalla de juego, selecciona una "
        "unidad, usa el botón de comando bajo el cursor o coloca un edificio.",
        "En un menú, cancela la selección. En la pantalla de juego, confirma el destino "
        "o el objetivo de una unidad, o cancela la colocación de un edificio.",
        "En la pantalla de juego, ejecuta el comando resaltado de la unidad o el "
        "edificio seleccionado.",
        "En la pantalla de juego, resalta el comando siguiente. Mantenlo pulsado "
        "mientras seleccionas con el botón A para añadir unidades a la selección.",
        "En la pantalla de juego, centra la vista en tu siguiente unidad y la selecciona.",
        "Mueve el cursor.",
        "Sirve para elegir opciones. En la pantalla de juego, desplaza el mapa.",
        "En un menú, confirma la selección. En la pantalla de juego, abre y cierra el "
        "menú del sistema.",
        "Stick analógico = movimiento del cursor", "Botón A = clic izquierdo",
        "Botón B = clic derecho",
        "Los comandos de la unidad o el edificio seleccionado aparecen en la ventana de "
        "comandos. Pulsa el botón Y para resaltar el comando siguiente y el botón X para "
        "ejecutarlo, o apunta a un botón de comando y pulsa el botón A.",
        "Pulsa el botón START en la pantalla de juego para que aparezca el menú del "
        "sistema. Vuelve a pulsar START para cerrarlo.",
        "La selección por recuadro usa el ratón de Dreamcast: mantén pulsado el botón "
        "izquierdo cerca de las unidades y mueve el ratón para trazar un recuadro. Se "
        "seleccionan todas las unidades de su interior. Con el mando, mantén pulsado el "
        "botón Y y pulsa el botón A para añadir unidades a la selección.",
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
