# Klänge und Pads: Literatur und Messung (27.12.2026)

Auftrag des Nutzers: Presets reparieren statt überspringen; mehr Vielfalt, vor allem bei den Pads (breit, tief, kosmisch, mit
Bewegung), ohne sie gegen den Grundton zu verstimmen; mindestens 512 deutlich verschiedene Pads; alle Synth-Module aller
Generatoren prüfen und ausbauen; unbrauchbare Presets verwerfen und passende neue erzeugen. Dieses Dokument gilt für alle acht
Generatoren (Ephemeris, Phosphene, Parhelion, Totality, Sunfade, Skybreak, Nacreous, Analemma).

## Was die Quellen sagen

| Thema | Befund | Quelle |
|---|---|---|
| Breite ohne Verstimmung | PADsynth: jeder Oberton wird ein schmales Band um seine genaue Frequenz, eine inverse Fouriertransformation mit zufälligen Phasen macht daraus eine lange Schleife; das klingt wie ein Ensemble | Nasca, [Beschreibung](https://zynaddsubfx.sourceforge.io/doc/PADsynth/PADsynth.htm), [Studia Univ. Babeș-Bolyai 2011](https://www.cs.ubbcluj.ro/~studia-i/contents/2011-1/04-Nasca.pdf) |
| Kosmische Flächen der Siebziger | Eminent 310 durch einen langsamen Phaser (Small Stone); die Bewegung macht den Klang, nicht die Orgel | [Sound on Sound über Oxygène](https://www.soundonsound.com/people/jean-michel-jarre-30-years-oxygene), [Synthtopia 2026](https://www.synthtopia.com/content/2026/12/10/how-jean-michel-jarre-made-oxygene-vintage-synths-and-modern-alternatives/) |
| String-Machines | geteilte Rechteck- und Sägezahnlagen, dreifaches Ensemble mit zwei Geschwindigkeiten | [Sound on Sound, Solina V](https://www.soundonsound.com/reviews/arturia-solina-v) |
| Psybient | Schichten aus organischem und synthetischem Material, lange Entwicklungen im Filter | [Messed!Up über Carbon Based Lifeforms](https://www.messedmag.com/?p=25356), [Bandcamp Daily](https://daily.bandcamp.com/carbon-based-lifeforms-balance-organic-and-synthetic-ambience?all-nav) |
| Ambient-Pads | lange Hüllkurven, mehrere langsame LFOs verschiedener Geschwindigkeit, Rauschen und Textur als eigene Schicht | [MusicRadar](https://musicradar.com/news/ambient-sound-design) |
| Film | Schichten mit eigener Aufgabe (Tiefe, Körper, Luft), echte und synthetische Anteile gemischt | [SonicScoop](https://sonicscoop.com/?p=82360), [Arturia Augmented Strings](https://www.arturia.com/products/software-instruments/augmented-strings/sounddesign) |
| Vangelis | CS-80: Blechbläserpads mit langsam öffnendem Filter, zwei unabhängige Schichten | [Reverb Machine](https://reverbmachine.com/blog/vangelis-blade-runner-synth-sounds/) |
| Drum and Bass | digitale Flächen aus D-50 und JD-800: gesampelter Einschwinger, weiche Fläche dahinter | [Roland](https://articles.roland.com/listening-guide-sounds-of-the-jd-800/), [KVR](https://www.kvraudio.com/forum/viewtopic.php?p=8958527) |
| Woran das Ohr Klangfarben trennt | spektraler Schwerpunkt, Einschwingzeit, Schwankung des Spektrums über die Zeit | [McAdams 2015](https://www.mcgill.ca/mpcl/files/mpcl/mcadams_2015_oxfordhdbkmuspsychol.pdf), [arXiv 2009.11706](https://arxiv.org/pdf/2009.11706.pdf) |

Nichts Belastbares fand sich zu den Klängen von Shpongle und Ott, zu Zimmer und Jóhannsson und zu Bukems Patches.

## Warum die Presets gleich klangen

- Die Pads hatten zwei verstimmte Oszillatoren auf einer Welle, einen Tiefpass und einen Chorus. Alles andere (zweite Welle,
  Sub, Pulsbreite, Filtertypen, eigene Filterhüllkurve) fehlte oder blieb in jedem Preset auf seiner Voreinstellung.
- Jede Gruppe stand auf einem Raster aus acht mal acht Plätzen: zwei bis sechs Regler in gleichen Schritten. Nachbarn waren
  kaum zu unterscheiden.
- Mehrere Module konnten weniger, als ihre Oberfläche versprach. Gefunden am 27.12.2026: Parhelions 464 Wavetables klangen wie
  sechs eingebaute, weil die Datei nie ausgeliefert und nie geladen wurde; Phosphenes Tabelle für den zweiten Oszillator wurde
  nie geladen; Analemmas Bass hatte vier Regler, und „Decay“ tat bei den Sub-Bässen nichts; Skybreaks Bass und Stab kannten vier
  bis sechs Wellen; Sunfades Akkord-Sampler nahm immer das gerade eingestellte Pad auf.

## Was dazugekommen ist

**Eine zweite Schicht hinter jedem Pad** (`PadLayer.h`): fünfzehn Spektren nach PADsynth, dazu Staub (Körner aus der Schleife),
Luft (wanderndes Rauschen) und ein Sinus unter dem tiefsten Ton. Die Bänder liegen genau auf den Obertönen, nichts ist
verstimmt. Darüber neun Bewegungen, von der Solina über den Phaser bis zu Bändern, die gegeneinander atmen. In Ephemeris
haben auch Bordun und Lead diese Schicht: Von 308 Bordunen der Stichprobe waren ohne sie 131 klar verschieden, mit ihr 288.

**Zwei Oszillatoren und Sub in jedem subtraktiven Synth** (nicht in FM, Orgeln, Bandtasten und den physikalischen Modellen),
stufenlos zwischen Sinus, Dreieck, Sägezahn und Rechteck, mit
Pulsweitenmodulation, Wavetables, allen Filtertypen und eigener Filterhüllkurve. Der zweite Oszillator steht im Einklang, in
der Oktave, selten auf der Duodezime, nie dazwischen.

Analemma hat die zweite Schicht nicht: Seine Flächen spielt Noctuarys Engine.

**Instrumente, deren Entwürfe zu eng lagen, wurden ausgebaut**, bevor sie ganz gemessen wurden. Drei Entwürfe je Gruppe als
Stichprobe, Abstand zweier Entwürfe derselben Gruppe in der Mitte (Maßstab unten):

| Instrument | vorher | nachher | was fehlte |
|---|---|---|---|
| Totality, Rumble | 0,47 | 1,32 | Echo, Zerre, Bewegung, Oberton |
| Parhelion, Blech | 0,40 | 1,00 | Dämpfer, Entfernung, Flatterzunge, Oktave darunter |
| Parhelion, Pauken | 0,55 | 1,88 | offene Trommel, nachgebendes Fell, Schnarrsaiten, Höhenschnitt |
| Skybreak, Sitar | 0,97 | 2,01 | Kürbis, Bordunsaite, Anschlagsort, Ton; 59 von 60 Entwürfen waren zu hell |
| Skybreak, Theremin | 0,48 | 3,50 | Wellenform, Horn, zweite Stimme, Tremolo |

Parhelions Streicher waren zu hell gebaut (die Hälfte der Energie über 2,3 kHz), Skybreaks Vocoder ebenso. Klaviere,
E-Pianos und Kontrabass bleiben einander ähnlicher (0,8 bis 1,0): Sie sind ein bestimmtes Instrument, kein Synth.

## Wie die neuen Presets entstehen

1. Eine Gruppe sagt, was ihren Klängen gemeinsam ist. Darüber hinaus ist jedes Preset ein freier Entwurf über den ganzen Synth.
2. Achtzig bis hundert Entwürfe je Gruppe werden gespielt (ein Ton, dann eine Phrase, zehn Sekunden) und gemessen: Spektrum früh
   und spät in 36 Hörbändern, Einschwingen, Bewegung in vier Geschwindigkeiten, Breite (`Tests/PresetPool.h`).
3. `Tools/preset_select.py` verwirft, was weit über seinen Tasten klingt, fast stumm ist oder unter der gehaltenen Taste
   abstirbt, und behält je Gruppe die 64, die einander am wenigsten gleichen.
4. Der Maßstab: Abstand 1 ist der Unterschied zwischen Sägezahn und Rechteck durch dasselbe Filter.

**Welche Regler nichts tun**, prüft seit heute derselbe Test (`POOL_KNOBS=1`): Jeder Regler geht an beide Enden, auf bis zu 36
Klängen. Wer dabei 50 dB unter dem Klang bleibt, wird gemeldet.

## Was das Maß nicht sagt

Es misst Verschiedenheit, nicht Schönheit. Ob ein Klang gefällt und zum Stil passt, hat noch niemand gehört. Die Gruppen und
ihre Bereiche sind nach den Quellen oben gesetzt, nicht aus Aufnahmen gemessen.
