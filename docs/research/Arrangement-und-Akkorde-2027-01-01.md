# Arrangement und Akkorde der heutigen Berliner Schule (01.01.2027)

Anlass: eine eigene Untersuchung, wie Martin Stürtzer, Syndromeda (Danny Budts) und Thorsten Quaeschning (hier vor allem mit
Ulrich Schnauss) ihre Stücke bauen, im Großen wie im Kleinen, und der Vergleich mit dem, was Ephemeris wirklich komponiert.
Güteklassen: **A** gemessen oder wissenschaftlich geprüft, **B** Aussage eines Musikers oder Herstellers, **C** Beschreibung
eines Rezensenten (Minutenangaben auf etwa eine halbe Minute), **D** eigener Schluss.

## 1. Was Ephemeris bis dahin komponierte

30 Stücke, sechs je Stil, gerendert und gemessen:

* jedes Stück rund 16 Minuten lang, unabhängig vom Stil;
* eine einzige Form für alle: kurze Einleitung, Sequenz nach 27 bis 83 Sekunden (3 bis 9 %), Aufbau, Höhepunkt, und dort
  blieb es laut bis etwa 90 %; kein Stück klang ruhig aus;
* der Bass zog in allen Stilen mit den Akkorden, in Drift und Melodic stand er nur 55 % der Zeit auf dem Grundton;
* ein Viertel bis ein Drittel reine Molldreiklänge, offene Akkorde (sus2, sus4) nur 2 bis 7 %;
* alle 256 Werkskonzerte begannen in a-Moll, und ein Konzert blieb stundenlang im selben Modus.

## 2. Was die Platten und die Literatur zeigen

Eigene Messung an Aufnahmen (A):

| | Stürtzer (17) | Syndromeda (23) | Quaeschning/Schnauss (8) |
|---|---|---|---|
| Länge, Median | 10,2 min | 11,1 min | 6,4 min |
| Lauteste halbe Minute | bei 59 % | bei 80 % | bei 72 % |
| Bass auf dem Grundton | 91 % | 81 % | 64 % |
| Akkordfarben | Quinte 32, sus4 27, sus2 12, Moll 3 | Quinte 44, Moll 14, Dur 11, sus2 9 | Quinte 37, sus2 18, Moll 9 |
| Grundtonwechsel je Minute | 0,2 | | 1,2 |

| Punkt | Befund | Güte, Quelle |
|---|---|---|
| Erste Sequenz | Syndromeda im Median bei 28 % des Stücks, meist 17 bis 42 %, spätestens bei 57 %, in 5 von 44 Stücken sofort | C, eigene Auszählung von Rezensionen im [Musikzirkus-Magazin](http://www.musikzirkus-magazin.de/dateien/Pages/CD_Kritiken/elektronik/syndromeda_inside_the_mental_hospital.htm) |
| Dauer eines Sequenzteils | 3 bis 6,5 Minuten; zwischen zwei Ereignissen von Gewicht rund 3 Minuten | C, [ebenda](http://www.musikzirkus-magazin.de/dateien/Pages/CD_Kritiken/elektronik/syndromeda_xxx.htm) |
| Kommen und Gehen | die Sequenz kommt von hinter den Flächen über Minuten nach vorn | C, [Rezension der Munich Session](http://www.musikzirkus-magazin.de/dateien/Pages/CD_Kritiken/elektronik/thorsten_quaeschning_the_munich_session.htm) |
| Schluss | zwei von drei Stücken klingen ruhig aus, 18 bis 36 % des Stücks, oft mit den Klängen des Anfangs | C, 27 Stücke, und [Synth Music Direct](https://synthmusicdirect.com/product/syndromeda-in-touch-with-the-stars/) |
| Zweite Phase | höchstens eine je Stück, dazwischen ruhig | C |
| Lead | bei Stürtzer keiner oder spärlich; bei Syndromeda bei 53 bis 76 %, wenn er allein kommt, sonst zusammen mit der Sequenz | C |
| Akkorde über stehender Sequenz | erst die Akkorde, dann 16 Schritte auf einem Grundton, der ihnen nicht folgt | B, [Sound on Sound](https://www.soundonsound.com/techniques/how-got-sound-thorsten-quaeschning) |
| Ein Akkord für alles | ein Akkord mit Erweiterungen und Verwandten für das ganze Stück | B, [Stürtzer](https://phelios.bandcamp.com/album/ambient-nights-vol-1) |
| Harmonischer Höhepunkt | der Bass beginnt zu wandern, die Sequenzen bleiben | C, ein Stück, [Electricity Club](https://www.electricityclub.co.uk/quaeschning-schnauss-synthwaves/) |
| Wechsel | alle 4 bis 8 Takte oder gar nicht; Versetzung i – iv – iii – i | B, [MIDIbox](https://www.ucapps.de/midibox_seq_manual_tut4.html) |
| Wirksame Folgen | Schleifen aus 2 bis 4 Akkorden; exakte Wiederkehr gefällt, gebrochene Form nicht; am besten eine mittlere Überraschung | A, [Agres u. a. 2017](https://doi.org/10.3389/fpsyg.2016.01999) (Trance, übertragen) |
| Stimmführung | geringste Bewegung zwischen den Akkorden | A, [Conklin u. a. 2018](https://doi.org/10.3390/app8091704) |
| Lage | kein enger Akkord mit Grundtönen unter C3 | A, [Eerola und Lahdelma](https://doi.org/10.3758/s13423-021-02033-5) |

Nicht zum Stil gehören nach diesen Quellen: dauerndes Solieren, die Wiederkehr von Strophe und Refrain, ein Bass, der jedem
Akkord folgt, Stücke, die alle gleich beginnen, und Stücke, die alle mit voller Kraft enden.

## 3. Was daraus geworden ist

* **Sechs Verläufe** statt einer Form (`CourseE`, `Form.cpp`), je Stil anders gewichtet:
  * *Aufstieg*: wie bisher, der Höhepunkt am Ende;
  * *Bogen*: der Höhepunkt um 60 %, danach ein ruhiger Ausklang;
  * *Sofort*: die Sequenz steht von den ersten Takten an;
  * *Spät*: ein Viertel bis ein Drittel Atmosphäre, dann eine Phase;
  * *Episode*: die Sequenz als Zwischenspiel in einem langen Raum (nur Drift und Doom);
  * *Plateau*: früh oben, lange dort, langer Ausklang.
* **Längen je Stil**: Cosmic 8 bis 14 Minuten, Doom 7,5 bis 12, Melodic 6 bis 9,5, Modern 5,5 bis 9, Drift 9 bis 17. Der
  Regler Piece Length steht ab Werk auf „by style“ und nimmt weiter 4 bis 40 Minuten.
* **Erst die Akkorde, dann die Sequenz**: in längeren Einleitungen ziehen die Akkorde des Aufbaus schon einmal langsam
  vorbei, das Mellotron kommt dazu, und die Sequenz setzt auf dem Grundton ein.
* **Ausklang**: die oberen Reihen gehen eine nach der anderen, die letzte verliert ihre Schritte und entfernt sich; die
  Akkorde des Aufbaus kommen noch einmal, schnelle im halben Tempo, und Wind und Körner des Anfangs kehren zurück.
* **Wer beginnt**: in einem Fünftel bis zwei Fünfteln der Phasen die Hauptsequenz allein, der Bass kommt darunter. Beide
  kommen von weit her nach vorn.
* **Früher Lead**: nach dem ersten Aufbau schon, in Melodic und Modern in der Hälfte der Phasen; er schweigt danach und kehrt
  zum Höhepunkt zurück.
* **Orgelpunkt**: in etwa jedem vierten Stück (Modern 30 %) bleibt der Bass auf dem Grundton, und die Akkorde ziehen darüber.
  Reibt ein Akkord mit dem Grundton, geht der Bass doch mit. In der Hälfte der Stücke, deren Bett steht, steht auch der Bass
  bis zum Höhepunkt und beginnt erst dort zu wandern.
* **Akkorde**: mehr offene Quinten, sus2 und sus4, weniger reine Molldreiklänge, je Stil gewichtet; 15 äolische und 6
  dorische Schleifen; der Anteil der Stücke ganz ohne Akkordwechsel reicht von 12 % (Melodic) bis 55 % (Cosmic).
* **Konzerte**: jedes der 256 beginnt in einer eigenen Tonart und einem eigenen Modus seines Stils; in einem Konzert nimmt
  etwa jedes zweite Stück nach dem ersten einen Modus aus dem Vorrat seines Stils; jede dritte Reise führt durch alle fünf
  Stile.
* **Terzen in der Tiefe**: in anderen Tonarten als a-Moll lag bis zu 39 % der Zeit eine Terz unter E3, meist auf der Drone
  (D3 und F3). Die Akkorde meiden sie jetzt in jeder Tonart; in allen sieben Modi sind es höchstens 10 %.
* **Nicht übernommen**: große Septimen und Nonen über dem Mollakkord als feste Farbe. Auf den Platten kommen sie vor, gehalten
  stehen sie aber einen Halbton neben einem anderen Akkordton. Auch die langsamen Tempi einiger Platten (80 bis 88) bleiben
  draußen.
* **Schlagzeugmuster und -klänge** sind unverändert. Die Takte ihrer Einsätze verschieben sich mit den Formen.

Nachher, 30 Stücke, gerendert:

| | Länge | lauteste halbe Minute | Bass auf dem Grundton | Mollakkorde | sus2 und sus4 |
|---|---|---|---|---|---|
| Cosmic | 10,2 min | 59 % | 86 % | 22 % | 14 % |
| Doom | 9,2 | 64 | 81 | 15 | 19 |
| Melodic | 7,4 | 72 | 74 | 23 | 12 |
| Modern | 6,9 | 63 | 84 | 18 | 14 |
| Drift | 11,8 | 59 | 90 | 23 | 19 |

Nach dieser Messung wurden die Einleitungen von Cosmic, Melodic und Modern noch etwas verlängert, und die Akkorde in der
Einleitung kamen dazu. `harmonycheck` über 40
Stücke je Stil und über 20 je Stil in allen sieben Modi: im Median höchstens 0,2 % der Zeit Reibung.

## 4. Was offen bleibt

* Die Minutenangaben zu Syndromeda stammen fast alle von einem Rezensenten, der nennt, was ihm auffällt.
* Eine musikwissenschaftliche Arbeit über den Aufbau der heutigen Berliner Schule wurde nicht gefunden.
* Syndromeda wächst oft bis kurz vor Schluss (80 %). Im Mittel der Stile liegt der Höhepunkt hier früher; der Verlauf
  *Aufstieg* deckt die andere Hälfte ab.
