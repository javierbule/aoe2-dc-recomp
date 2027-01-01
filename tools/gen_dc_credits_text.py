#!/usr/bin/env python3
"""Generates src/dc_credits_text.h: the credits of this port, in the five
languages of ps2_ui_language() (EN, FR, GR, IT, SP) and in the same Latin-1 of
the original string tables.  The history follows CHANGELOG.md: the first entry
is the version of builder/aoe2dc_builder/__init__.py, without a date until it is
published.  Run:  python3 tools/gen_dc_credits_text.py"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LANGUAGES = ["EN", "FR", "GR", "IT", "SP"]

# The same in every language.
AUTHOR = "Javier Bule"
MAIL = "javierbule@gmail.com"
COUNTRY = "Spain"
ADDRESS = "https://github.com/javierbule/aoe2-dc-recomp"

TEXTS = {
    "TITLE": ["Credits", "Crédits", "Credits", "Crediti", "Créditos"],
    "GAME": ["Age of Empires II for Dreamcast", "Age of Empires II sur Dreamcast",
             "Age of Empires II für Dreamcast", "Age of Empires II per Dreamcast",
             "Age of Empires II para Dreamcast"],
    "VERSION": ["Version", "Version", "Version", "Versione", "Versión"],
    "BY": ["Port made by", "Portage réalisé par", "Portierung von", "Port realizzato da",
           "Port realizado por"],
    "NOTICE": ["Do not share the CDI", "Ne partagez pas le CDI", "Das CDI nicht weitergeben",
               "Non condividere il CDI", "No compartas el CDI"],
    "NOTICE_WHY": [
        "It holds the data of the original game. Do not give it to anybody or upload it "
        "anywhere.",
        "Il contient les données du jeu original. Ne le donnez à personne et ne le mettez "
        "pas en ligne.",
        "Es enthält die Daten des Originalspiels. Gib es niemandem und lade es nirgends hoch.",
        "Contiene i dati del gioco originale. Non darlo a nessuno e non caricarlo in rete.",
        "Contiene los datos del juego original. No se lo pases a nadie ni lo subas a "
        "Internet."],
    "NOTICE_HOW": [
        "Each person must make their own, from their own original PlayStation 2 disc, with the "
        "free program published on GitHub:",
        "Chacun doit créer le sien, à partir de son propre disque original PlayStation 2, avec "
        "le programme gratuit publié sur GitHub :",
        "Jeder muss sein eigenes erstellen, mit der eigenen Original-Disc für PlayStation 2 "
        "und dem kostenlosen Programm auf GitHub:",
        "Ognuno deve creare il proprio, dal suo disco originale per PlayStation 2, con il "
        "programma gratuito pubblicato su GitHub:",
        "Cada persona debe generar el suyo, con su propio disco original de PlayStation 2 y "
        "el programa gratuito publicado en GitHub:"],
    # The notice of each start.
    "PORTED": ["Ported by Javier Bule", "Porté par Javier Bule", "Portiert von Javier Bule",
               "Portato da Javier Bule", "Portado por Javier Bule"],
    "DISC": ["Do not share this CDI", "Ne partagez pas ce CDI", "Dieses CDI nicht weitergeben",
             "Non condividere questo CDI", "No compartas este CDI"],
    "DISC_WHY": [
        "To play you must have the original PlayStation 2 disc.",
        "Pour jouer, vous devez avoir le disque original PlayStation 2.",
        "Zum Spielen brauchst du die Original-Disc für PlayStation 2.",
        "Per giocare devi avere il disco originale per PlayStation 2.",
        "Para jugar debes tener el disco original de PlayStation 2."],
    "DISC_HOW": [
        "Create your own CDI with the free tool published on GitHub:",
        "Créez votre propre CDI avec l'outil gratuit publié sur GitHub :",
        "Erstelle dein eigenes CDI mit dem kostenlosen Programm auf GitHub:",
        "Crea il tuo CDI con lo strumento gratuito pubblicato su GitHub:",
        "Crea tu propio CDI con la herramienta gratuita publicada en GitHub:"],
    "GO_ON": ["Press A to go on", "Appuyez sur A pour continuer", "Weiter mit A",
              "Premi A per continuare", "Pulsa A para continuar"],
    "HISTORY": ["Version history", "Historique des versions", "Versionsverlauf",
                "Cronologia delle versioni", "Historial de versiones"],
    "CURRENT": ["This version", "Cette version", "Diese Version", "Questa versione",
                "Esta versión"],
}

MONTH = ["%d December %d", "%d décembre %d", "%d. Dezember %d", "%d dicembre %d",
         "%d de diciembre de %d"]

# (version, day of December 2026 or None, what changed: one line in each language)
HISTORY = [
    ("1.0", None, [
        ["Games between two consoles, with a network adapter, a modem or a serial cable. Not tried "
         "yet on real consoles.",
         "Parties entre deux consoles, avec un adaptateur réseau, un modem ou un câble "
         "série. Pas encore essayées sur de vraies consoles.",
         "Spiele zwischen zwei Konsolen, mit Netzwerkadapter, Modem oder seriellem Kabel. Noch "
         "nicht auf echten Konsolen erprobt.",
         "Partite tra due console, con un adattatore di rete, un modem o un cavo seriale. Non ancora "
         "provate su vere console.",
         "Partidas entre dos consolas, con adaptador de red, módem o cable serie. Aún sin probar en "
         "consolas reales."],
        ["The game goes at the speed of the PlayStation 2.",
         "Le jeu va à la vitesse de la PlayStation 2.",
         "Das Spiel läuft so schnell wie auf der PlayStation 2.",
         "Il gioco va alla velocità della PlayStation 2.",
         "El juego va a la velocidad de PlayStation 2."],
        ["Keyboard, with the hotkeys of the original and the screen to change them.",
         "Clavier, avec les raccourcis de l'original et l'écran pour les changer.",
         "Tastatur, mit den Tastenkürzeln des Originals und dem Menü, um sie zu ändern.",
         "Tastiera, con i tasti di scelta rapida dell'originale e la schermata per cambiarli.",
         "Teclado, con los atajos del original y la pantalla para cambiarlos."],
        ["Walls in a line, gates that turn, and villagers who go on by themselves with the next "
         "task.",
         "Murailles en ligne, portes qui tournent et villageois qui passent seuls à la tâche "
         "suivante.",
         "Mauern in einer Linie, drehbare Tore und Dorfbewohner, die von selbst weiterarbeiten.",
         "Mura in linea, porte che girano e abitanti che passano da soli al lavoro seguente.",
         "Murallas en línea, puertas que giran y aldeanos que siguen solos con la tarea "
         "siguiente."],
        ["Farms, mines and trees being worked can be chosen, and villagers sent back to a farm.",
         "On peut choisir les fermes, les mines et les arbres entamés, et renvoyer les villageois "
         "à une ferme.",
         "Bauernhöfe, Minen und angeschlagene Bäume sind wählbar, und Dorfbewohner kehren auf "
         "Befehl zum Hof zurück.",
         "Si possono scegliere fattorie, miniere e alberi già intaccati, e rimandare gli abitanti "
         "a una fattoria.",
         "Se pueden elegir granjas, minas y árboles a medio talar, y volver a mandar aldeanos a "
         "una granja."],
        ["Villagers no longer stay stuck against a sheep by the town center.",
         "Les villageois ne restent plus bloqués contre un mouton près du forum.",
         "Dorfbewohner bleiben nicht mehr an einem Schaf beim Dorfzentrum hängen.",
         "Gli abitanti non restano più bloccati contro una pecora vicino al centro città.",
         "Los aldeanos ya no se quedan atascados contra una oveja junto al centro urbano."],
        ["The button of the next age says which buildings are missing.",
         "Le bouton de l'âge suivant dit quels bâtiments manquent.",
         "Die Taste für die nächste Zeit nennt die fehlenden Gebäude.",
         "Il pulsante dell'età successiva dice quali edifici mancano.",
         "El botón de la edad siguiente dice qué edificios faltan."],
        ["Clearer menus, and the misprints of the original texts corrected.",
         "Menus plus lisibles et fautes des textes de l'original corrigées.",
         "Übersichtlichere Menüs und berichtigte Druckfehler der Originaltexte.",
         "Menu più chiari e refusi dei testi originali corretti.",
         "Menús más claros y erratas de los textos originales corregidas."],
        ["Cliffs on random maps, and light and shade on the slopes.",
         "Falaises sur les cartes aléatoires, ombre et lumière sur les pentes.",
         "Klippen auf Zufallskarten, Licht und Schatten an den Hängen.",
         "Scogliere nelle mappe casuali, luci e ombre sui pendii.",
         "Acantilados en los mapas aleatorios, y luces y sombras en las cuestas."],
        ["Screen resolutions, in Options.",
         "Résolutions d'écran, dans les Options.",
         "Bildschirmauflösungen in den Optionen.",
         "Risoluzioni dello schermo, nelle Opzioni.",
         "Resoluciones de pantalla, en Opciones."],
        ["The command panel and the pad work as in the original, and units go through several "
         "points.",
         "Le panneau de commandes et la manette fonctionnent comme dans l'original, et les "
         "unités passent par plusieurs points.",
         "Befehlsleiste und Gamepad wie im Original; Einheiten gehen über mehrere Punkte.",
         "Il pannello dei comandi e il controller funzionano come nell'originale, e le unità "
         "passano per più punti.",
         "El panel de órdenes y el mando funcionan como en el original, y las unidades pasan "
         "por varios puntos."],
        ["Each campaign mission asks for its difficulty.",
         "Chaque mission de campagne demande sa difficulté.",
         "Jede Kampagnenmission fragt nach dem Schwierigkeitsgrad.",
         "Ogni missione delle campagne chiede la difficoltà.",
         "Cada misión de campaña pregunta la dificultad."],
        ["Soldiers help each other and choose their targets as in the original.",
         "Les soldats s'entraident et choisissent leurs cibles comme dans l'original.",
         "Soldaten helfen einander und wählen ihre Ziele wie im Original.",
         "I soldati si aiutano e scelgono i bersagli come nell'originale.",
         "Los soldados se ayudan y eligen sus blancos como en el original."],
        ["More speed in the matches with many units.",
         "Plus de vitesse dans les parties avec beaucoup d'unités.",
         "Mehr Tempo in Partien mit vielen Einheiten.",
         "Più velocità nelle partite con molte unità.",
         "Más velocidad en las partidas con muchas unidades."],
        ["Accents of the original letters corrected.",
         "Accents des lettres de l'original corrigés.",
         "Akzente der Originalschrift berichtigt.",
         "Corretti gli accenti dei caratteri originali.",
         "Corregidos los acentos de las letras del original."],
        ["Computer players look after their town.",
         "Les joueurs de l'ordinateur prennent soin de leur ville.",
         "Computerspieler kümmern sich um ihre Stadt.",
         "I giocatori del computer si prendono cura della loro città.",
         "Los jugadores del ordenador cuidan de su ciudad."],
    ]),
    ("0.1.3", 30, [
        ["Soft edges between water, beaches and land, and in the fog.",
         "Bords adoucis entre l'eau, les plages et la terre, et dans le brouillard.",
         "Weiche Übergänge zwischen Wasser, Strand und Land und im Nebel.",
         "Bordi sfumati tra acqua, spiagge e terra, e nella nebbia.",
         "Bordes suaves entre el agua, las playas y la tierra, y en la niebla."],
        ["All the missions of William Wallace can be chosen.",
         "Toutes les missions de William Wallace peuvent être choisies.",
         "Alle Missionen von William Wallace sind wählbar.",
         "Si possono scegliere tutte le missioni di William Wallace.",
         "Se pueden elegir todas las misiones de William Wallace."],
        ["The pad reaches every button of the game set-up.",
         "La manette atteint tous les boutons de la préparation de partie.",
         "Das Gamepad erreicht jede Taste der Spieleinstellungen.",
         "Il controller raggiunge tutti i pulsanti delle impostazioni di gioco.",
         "El mando llega a todos los botones de la preparación de la partida."],
    ]),
    ("0.1.2", 29, [
        ["Games are saved on a VMU.",
         "Les parties sont sauvegardées sur une VMU.",
         "Spiele werden auf einer VMU gesichert.",
         "Le partite si salvano su una VMU.",
         "Las partidas se guardan en una VMU."],
        ["Siege, monks, trade, market, diplomacy and the four victories.",
         "Siège, moines, commerce, marché, diplomatie et les quatre victoires.",
         "Belagerung, Mönche, Handel, Markt, Diplomatie und die vier Siegarten.",
         "Assedio, monaci, commercio, mercato, diplomazia e le quattro vittorie.",
         "Asedio, monjes, comercio, mercado, diplomacia y las cuatro victorias."],
        ["History and the technology tree.",
         "L'Histoire et l'arbre des technologies.",
         "Die Geschichte und der Technologiebaum.",
         "La Storia e l'albero delle tecnologie.",
         "La Historia y el árbol de tecnologías."],
        ["Computer players explore, trade and cross the water.",
         "Les joueurs de l'ordinateur explorent, commercent et traversent l'eau.",
         "Computerspieler erkunden, handeln und überqueren das Wasser.",
         "I giocatori del computer esplorano, commerciano e attraversano l'acqua.",
         "Los jugadores del ordenador exploran, comercian y cruzan el agua."],
    ]),
    ("0.1.1", 6, [
        ["It starts and plays on a real Dreamcast.",
         "Le jeu démarre et se joue sur une vraie Dreamcast.",
         "Startet und läuft auf einer echten Dreamcast.",
         "Si avvia e si gioca su una vera Dreamcast.",
         "Arranca y se juega en una Dreamcast real."],
        ["Five languages, and players kept on the VMU.",
         "Cinq langues, et joueurs conservés sur la VMU.",
         "Fünf Sprachen und Spieler auf der VMU.",
         "Cinque lingue e giocatori conservati nella VMU.",
         "Cinco idiomas, y jugadores guardados en la VMU."],
        ["Games with up to four players.",
         "Parties jusqu'à quatre joueurs.",
         "Spiele mit bis zu vier Spielern.",
         "Partite fino a quattro giocatori.",
         "Partidas de hasta cuatro jugadores."],
        ["The program that makes the disc, also for Linux.",
         "Le programme qui crée le disque, aussi pour Linux.",
         "Das Programm, das die Disc erstellt, auch für Linux.",
         "Il programma che crea il disco, anche per Linux.",
         "El programa que genera el disco, también para Linux."],
    ]),
    ("0.1.0", 3, [
        ["First public version: menus, campaigns and the tutorial of William Wallace, in "
         "Flycast.",
         "Première version publique : menus, campagnes et tutoriel de William Wallace, dans "
         "Flycast.",
         "Erste öffentliche Version: Menüs, Kampagnen und das Tutorial von William Wallace, "
         "in Flycast.",
         "Prima versione pubblica: menu, campagne e tutorial di William Wallace, in Flycast.",
         "Primera versión pública: menús, campañas y el tutorial de William Wallace, en "
         "Flycast."],
        ["The program that makes the disc, for Windows and macOS.",
         "Le programme qui crée le disque, pour Windows et macOS.",
         "Das Programm, das die Disc erstellt, für Windows und macOS.",
         "Il programma che crea il disco, per Windows e macOS.",
         "El programa que genera el disco, para Windows y macOS."],
    ]),
]


def c_string(text):
    out, hexed = '"', False
    for b in text.encode("latin-1"):
        if b >= 128:
            out += "\\x%02x" % b
        else:
            if hexed and chr(b) in "0123456789abcdefABCDEF":
                out += '" "'
            out += "\\" + chr(b) if chr(b) in '"\\' else chr(b)
        hexed = b >= 128
    return out + '"'


def row(values):
    if len(values) != len(LANGUAGES):
        raise SystemExit("gen_dc_credits_text: a text without its languages: " + values[0])
    return ",\n         ".join(c_string(v) for v in values)


def main():
    out = ["/* Generated by tools/gen_dc_credits_text.py; do not edit. */",
           "#ifndef AOE2DC_DC_CREDITS_TEXT_H", "#define AOE2DC_DC_CREDITS_TEXT_H", "",
           "#define DC_CREDITS_AUTHOR " + c_string(AUTHOR),
           "#define DC_CREDITS_MAIL " + c_string(MAIL),
           "#define DC_CREDITS_COUNTRY " + c_string(COUNTRY),
           "#define DC_CREDITS_ADDRESS " + c_string(ADDRESS), "", "enum {"]
    out += ["    DC_CREDITS_%s," % k for k in TEXTS] + ["    DC_CREDITS_TEXTS", "};", ""]
    out += ["/* In the order of ps2_ui_language(): EN, FR, GR, IT, SP (Latin-1). */",
            "static const char *const dc_credits_text[DC_CREDITS_TEXTS][5] = {"]
    out += ["    {%s}," % row(v).replace("\n         ", "\n     ") for v in TEXTS.values()]
    out += ["};", "", "/* The newest first; a line with a version opens its entry and says when. */",
            "static const struct {", "    const char *version, *text[5];",
            "} dc_credits_history[] = {"]
    for version, day, lines in HISTORY:
        dates = TEXTS["CURRENT"] if day is None else [m % (day, 2026) for m in MONTH]
        out.append("    {%s,\n        {%s}}," % (c_string(version), row(dates)))
        out += ["    {0,\n        {%s}}," % row(line) for line in lines]
    out += ["};", "", "#endif", ""]
    with open(os.path.join(ROOT, "src", "dc_credits_text.h"), "w", encoding="ascii") as f:
        f.write("\n".join(out))


if __name__ == "__main__":
    main()
