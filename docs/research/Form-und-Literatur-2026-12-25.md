# Form und Bewegung: Literatur und Messung (25.12.2026)

Auftrag des Nutzers: den Stand der Literatur zur Song-Generierung studieren und Arrangement, Melodik, Harmonik und Rhythmik
daran anpassen. Hier steht, was die Quellen sagen, was die Vorbilder messen und was Ephemeris daraus macht. Von den
Transkriptionen sind nur Zahlen behalten.

## Was die Literatur sagt

| Thema | Befund | Quelle |
|---|---|---|
| Die Sequenz | ein kurzes Muster von acht oder sechzehn Schritten läuft weiter, während Töne transponiert, stumm geschaltet, verdoppelt oder verschoben werden; gehört wird die kleine Änderung | 0zk Music 2026; Praxisliteratur in PLAN 17 |
| Wiederholung | die meisten Phrasen kehren sofort wieder; 15 bis 35 % der Dauer ist neues Material; Neues kommt um ein Fünftel der Länge und noch einmal kurz vor Schluss (Pop) | Dai, Yu, Dannenberg 2022 |
| Schichten | Form in loop-basierter Musik heißt: welche Schicht wann klingt, und Schichten verschiedener Länge | López-Serrano u. a. 2016 |
| Bewegung | stetige Verläufe (Filter, Tonhöhe, Dichte) tragen die Form | Smith 2021 |
| Harmonie | eine Schleife erst lernen lassen, dann einen Akkord anders | Cheung u. a. 2019 |
| Melodie | gewöhnliche Kontur, einzelne ungewöhnliche Intervalle | Jakubowski u. a. 2017 |

Eine musikwissenschaftliche Untersuchung des Arrangements der Berliner Schule war nicht zu finden; die Zahlen dafür sind die
eigenen.

## Was die Vorbilder messen

Aufnahmen aus `Tools/ref_sets.txt` (Harmonie in `ref_harmony.json`, Wechsel der Textur eigens gemessen) und 172 Stücke der
Nachbarn als Transkription (Jarre 74, Vangelis 51, eine Sammlung Synth-Musik 47; Medianwerte).

| Maß | Vorbilder | Ephemeris vorher | jetzt |
|---|---|---|---|
| Akkordwechsel je Minute: Cosmic | 0,9 | 2,1 | 2,3 |
| Doom | 3,5 | 2,3 | 3,2 |
| Melodic | 4,5 | 4,4 | 4,5 |
| Modern | 5,3 | 3,8 | 6,0 |
| Drift | 4,6 | 1,6 | 3,6 |
| längste Strecke ohne Wechsel der Stimmen, Takte | 24 (Jarre) | 52 bis 84 | 36 bis 56 |
| Sprünge der Textur über 3 dB je Minute (Aufnahmen) | 1,0 bis 2,7 | nicht gemessen | nicht gemessen |
| neue viertaktige Phrasen: Melodie | 59 bis 83 % | 49 bis 100 % | 50 bis 100 % |
| neue viertaktige Phrasen: Läufe | 41 bis 73 % | 35 bis 98 % | 24 bis 95 % |

Die Sequenzen selbst wiederholten sich nicht zu wörtlich, wie zuerst vermutet. Es fehlte die Bewegung darüber: Dieselben
Stimmen standen 80 bis 160 Takte lang beisammen, und die Harmonie lag still.

## Was daraus geworden ist

- **Stimmen kommen und gehen nach Plan** (`planLayerMoves`): In den Hauptteilen eines Stücks setzt eine Stimme aus und kehrt
  zurück, der Bass schweigt für ein paar Takte, zwei Gegenreihen wechseln sich ab, eine Reihe steht allein, oder alles hebt sich
  um eine Schicht (`LayerMoveE`). Wie lange höchstens nichts geschieht, sagt der Stil (`m_stillBars`: 28 Takte in Drift, 36 in
  Modern, 40 in Cosmic und Doom, 48 in Melodic). Niemand bleibt länger als acht Takte weg, und der Höhepunkt behält Bass und
  Hauptsequenz.
- **Schnellere Akkorde** in Doom (vier oder acht Takte), Modern (zwei bis acht) und Drift (vier oder acht).
- **Gerade Reihen** neben den ungeraden: Die Aufnahmen schleifen ihre Sequenzen meist in 4, 8, 16 oder 32 Sechzehnteln
  (`m_evenChance`); die Umläufe verschiedener Länge bleiben, wo sie Stil sind.

Fest geprüft: `testLayerMoves` und das ctest `formcheck` (Tools/formcheck.py), mit Grenzen um die gemessenen Werte.

## Quellen

- 0zk Music, Berlin School: https://0zkmusic.com/articles/berlin-electronic-school/
- Dai, Yu, Dannenberg 2022: https://arxiv.org/abs/2209.00182
- López-Serrano u. a. 2016: https://archives.ismir.net/ismir2016/paper/000065.pdf
- Smith 2021: https://mtosmt.org/issues/mto.21.27.2/mto.21.27.2.smith.html
- Cheung u. a. 2019: https://pubmed.ncbi.nlm.nih.gov/31708393/
- Jakubowski u. a. 2017: https://dro.dur.ac.uk/20274
