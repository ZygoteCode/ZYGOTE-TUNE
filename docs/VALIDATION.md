# ZYGOTE TUNE — Protocollo di validazione e risultati

Regola: nessuna affermazione di superiorità senza misura. Tutti i numeri qui riportati sono
generati dagli script di `Research/Python` e dai test Catch2; i report completi sono in
`Research/Reports/` (rigenerabili con un comando).

## 1. Test automatici (Catch2, `Tests/`)
31 casi / 164 asserzioni al momento della release 0.1.0, tra cui: stima del pitch su toni puri,
vocali con armoniche formantiche dominanti (98–523 Hz), fondamentale debole o mancante, vibrato,
glissando, rumore, SNR 10 dB, tutte le frequenze di campionamento 44.1–192 kHz; PSOLA (identità,
accuratezza degli shift, livello, formanti); motore Live (latenza, trasparenza, accuratezza);
ZAPTE (tempo di retune, vibrato indipendente dalla velocità, flex, scale, anticipazione, MIDI,
consonanti, Auto Key); catena completa nelle modalità Live/Standard/High; latenza per modalità;
invarianza alla dimensione dei blocchi; **zero allocazioni** nei percorsi audio.

## 2. Materiale di prova
Suite sintetica con verità esatta (`zt/signals.py`): sorgente armonica con inclinazione spettrale,
inviluppo formantico valutato su ogni armonica (vocali a, e, i, o, u), jitter/shimmer, rumore di
respiro, rumore additivo, distorsione, glissando, melisma, vibrato, frasi con pause. **Limite**: non
sostituisce registrazioni reali annotate; i dataset con licenza compatibile individuati dalla
ricerca (VocalSet, vocadito — CC BY 4.0; PTDB-TUG — ODbL) richiedono un download da approvare.

## 3. Metriche
Stile mir_eval: RPA (frazione di frame vocalizzati di riferimento entro 50 cent), RCA (chroma),
GPE (errore > 20 %), tasso di errori d'ottava (|errore| ≈ 1200/2400 ± 150 cent), errore mediano e
RMSE fine (≤ 50 cent), VDE (errore di decisione voiced/unvoiced), ECE (calibrazione della
confidenza, 5 classi). Esclusi i frame entro 30 ms dai bordi di voicing e i primi/ultimi 50 ms.

## 4. Stima del pitch — sintesi (`PITCH_BENCHMARK.md`)
- ZVIA (consenso) ha RPA 1.000 su 21 dei 22 segnali e **nessun errore d'ottava** sull'intera suite;
  melisma con note da 90 ms: 0.871 (YIN di riferimento 0.877: limite comune delle finestre).
- SNR 0 dB: ZVIA 0.979 (causale), 0.988 (ritardo di decodifica 4 frame) contro 0.361 (solo regola
  YIN), 0.771 (solo NCCF), 0.941 (solo evidenza spettrale): il consenso supera ogni stimatore
  singolo sugli stessi frame.
- Voce con respiro e SNR 5 dB: il YIN di riferimento (soglia 0.1) dichiara tutto non vocalizzato;
  ZVIA 1.000.
- Vocal fry 62 Hz con jitter 3 %: ZVIA 1.000, YIN di riferimento 0.895.
- Il ritardo di decodifica (lookahead) migliora soprattutto i casi rumorosi; sugli altri non cambia
  nulla — misurato, non presunto.

## 5. Correzione — sintesi (`CORRECTION_BENCHMARK.md`)
- Nota tenuta stonata di +35 cent: deviazione residua mediana 0.86–0.88 cent (PSOLA), 1.26 cent
  (Live); 95° percentile 2.5–3.4 cent.
- Retune Speed: 10/50/200 ms producono un assestamento al 90 % misurato di 7.5/47.5/197.5 ms
  (risoluzione 2.5 ms); valori negativi: correzione già completa all'attacco della nota.
- Note Stabilizer su una nota cantata a metà tra due semitoni: 1.33 cambi di target al secondo a
  0 %, nessuno a 50 % e 100 %.
- Vibrato a Retune 0 ms (dove i correttori classici lo appiattiscono): con Vibrato 100 % l'ampiezza
  resta 80.8 cent (ingresso 80), centro corretto entro 0.6 cent; con 0 % il residuo è 9.5 cent.
- Formanti (test armonico esatto): con PSOLA e preserve 100 % l'errore rispetto all'inviluppo
  preservato è 0.8–1.5 dB per ±200/±500 cent; con preserve 0 % e nel motore Live i formanti seguono
  il pitch (errore 0.4 dB rispetto a quel modello), come documentato.
- Trasparenza: con Strength 0 l'uscita è identica all'ingresso allineato (null 238 dB) in tutte le
  modalità.
- CPU (`zygote_tune_perf`, solo `process()`, stereo, un core): 3.8–4.8 % a 44.1/48 kHz e
  4.1–5.6 % a 96 kHz secondo la modalità (fattore 18–27× tempo reale). Il benchmark Python, che
  include avvio del processo e I/O su file, riporta valori più alti (7–12×) e serve solo come limite
  superiore.

## 6. Confronto con prodotti commerciali
Non eseguito: richiede le licenze dei prodotti e lo stesso materiale reale a pari tonalità, target,
loudness e latenza. Il protocollo resta quello della specifica (sez. 16.5); nessuna superiorità è
dichiarata finché non viene eseguito.

## 7. Test d'ascolto
Previsti (ABX/MUSHRA su naturalezza, timbro, vibrato, transizioni, artefatti, intonazione
percepita) e non ancora eseguiti.

## 8. Round 2 — qualità audio, dati reali, robustezza

### 8.1 Test automatici
99 casi DSP (Catch2, `zygote_tune_tests`) e 8 casi del plug-in (`zygote_tune_integration_tests`, 867 asserzioni,
tutti i 199 preset renderizzati senza valori non finiti). Nuove suite: motore spettrale, HNM, ibrido, difetti di
qualità, Studio (modello, piano, timeline, override, round-trip dello stato), calibrazione, fonazione.

### 8.2 Qualità audio (`Research/Reports/QUALITY_BENCHMARK.md`, materiale sintetico)
| Difetto | Prima | Dopo |
|---|---|---|
| Giunzioni Live sotto 180 Hz | inter-armonico −42…−53 dB | −88…−115 dB a 110 Hz |
| Note sopra l'intervallo (1300 Hz, Wide) | subarmonica, −13.4 dB di livello | frame *out of range*, nota intatta |
| Note sotto l'intervallo (55 Hz, Wide) | 25 % voiced a 627–651 Hz | 0 % voiced |
| Offset DC + pitch giù | ronzio −39.6 dBFS, DC 0.0433 | DC 0.0500, artefatto ≤ −67 dB sotto il DC |
| Livello dipendente dallo shift | −2.5…+1.25 dB | entro ±0.04 dB |
| Bicordi (terze) | corretti verso un F0 inesistente | riconosciuti e lasciati intatti |
| DC puro | 97–99 % dei frame voiced | 0 % |

Tutti i motori (Voice, Spectral, HNM) portano una vocale a +35 cent a 220.006–220.009 Hz; livello a ±500 cent
entro 0.02 dB con formanti preservati o al seguito.

### 8.3 Dati reali (`Research/Reports/REAL_PITCH_BENCHMARK.md`)
| Dataset | ZVIA RPA | ZVIA ottave | YIN di riferimento RPA |
|---|---|---|---|
| vocadito (canto, 40 file) | 0.979 (0.989 esclusi i bordi di voicing) | 0.7 % | 0.899 (0.944) |
| PTDB-TUG (parlato, sottoinsieme) | 0.798 (0.813 con intervallo Wide) | 1.8 % | 0.600 |

Errore mediano su vocadito 2.24 cent. Il parlato (riferimento da laringografo, F0 molto mobile) è più difficile
per tutti i metodi. VocalSet non ha riferimento: solo statistiche di coerenza. Le misure sono state eseguite
prima dei controlli di robustezza del round 2; il loro confronto "dopo" è nel report quando disponibile.

### 8.4 CPU (`zygote_tune_perf`, solo `process()`, stereo, un core)
| Qualità | 44.1 kHz | 48 kHz | 96 kHz |
|---|---|---|---|
| Live | 4.5 % | 4.8 % | 5.3 % |
| Standard / High / Ultra, motore Auto (PSOLA + PV in parallelo) | 7.3–7.8 % | 9.4–10.2 % | 11.4–11.5 % |

### 8.5 Non ancora fatto
Test d'ascolto, test in DAW e pluginval, confronto con prodotti commerciali.

### 8.6 v0.2.0
- Stereo (0.5 ms, −3 dB tra i canali, ±500 cent, motore Standard): ILD −2.97…−3.02 dB (max 0.15 dB per nota),
  ITD 0.496–0.505 ms, coerenza ≥ 0.999 (prima: ILD alterato fino a 1.36 dB). Test di regressione in
  `QualityDefectTests` (senza la correzione: 2.58 dB invece di 3.00).
- Formant Contrast: dispersione dell'inviluppo 7.4 → 14.7 dB a +100 %, ≈ 0 a −100 %; Formant Freeze: 0.6 dB
  dall'inviluppo congelato. 103 casi DSP, 8 casi del plug-in, 201 preset renderizzati.

### 8.7 v0.3.0
- Bicordi C4+G4 (quinta) e C4+F4 (quarta): 0 % dei frame voiced (lasciati intatti), come la terza C4+E4.
- Limitatore: con ceiling −6 dB il picco d'uscita è esattamente −6.0 dBFS su una vocale già clippata (−0.25 dBFS
  senza limitatore); sotto il ceiling l'uscita è identica bit per bit. 105 casi DSP, 8 casi del plug-in.

### 8.8 v0.4.0

**Dati reali, confronto con la release precedente.** ZVIA lag 4 (Standard), intervallo del profilo vocale; la 0.3.0 è
il renderer ricompilato dal tag `v0.3.0`; stessi file, stesso riferimento, stessa valutazione
(`Research/Python/ablate_checks.py`, `ZT_RENDER_EXE` per scegliere l'eseguibile). "Correzioni sbagliate" = frame che
l'analisi dichiara voiced con un'altezza sbagliata di oltre 50 cent più i falsi allarmi.

| dataset | analizzatore | RPA | VR | VFA | OCT | VDE | OA | voiced trovati | entro 50 ct | falsi allarmi | correzioni sbagliate |
|---|---|---|---|---|---|---|---|---|---|---|---|
| vocadito (40 file, canto) | senza regole | 0.9788 | 0.9960 | 0.2524 | 0.0073 | 0.0876 | 0.9010 | 215 377 | 211 658 | 27 700 | 31 419 |
| | 0.3.0 | 0.9747 | 0.9912 | 0.2115 | 0.0073 | 0.0770 | 0.9121 | 214 347 | 210 782 | 23 208 | 26 773 |
| | **0.4.0** | **0.9777** | **0.9942** | **0.2096** | 0.0073 | **0.0744** | **0.9147** | 214 995 | 211 424 | 23 002 | 26 573 |
| PTDB-TUG (4718 file, parlato) | senza regole | 0.7984 | 0.9075 | 0.0570 | 0.0180 | 0.0654 | 0.9087 | 2 928 921 | 2 576 635 | 593 980 | 946 266 |
| | 0.3.0 | 0.7976 | 0.9037 | 0.0468 | 0.0176 | 0.0585 | 0.9164 | 2 916 718 | 2 574 037 | 487 403 | 830 084 |
| | **0.4.0** | 0.7961 | 0.8985 | **0.0432** | **0.0175** | **0.0570** | **0.9188** | 2 899 931 | 2 569 501 | 449 355 | 779 785 |

- **Canto**: la 0.4.0 supera la 0.3.0 in RPA (+0.30 punti), VR (+0.30) e falsi allarmi (−0.19); errori d'ottava pari
  (0.73 %: 12 frame in più su 215 000, con 648 frame voiced in più).
- **Parlato**: falsi allarmi −0.36 punti, errori d'ottava, VDE e OA migliori, 6 % di correzioni sbagliate in meno
  (−50 299 frame); VR −0.52 e RPA −0.15 punti: dei 16 787 frame voiced in meno circa il 73 % aveva un'altezza
  sbagliata di oltre 50 cent (frame entro 50 cent: −4 536), con confidenza mediana 0.40 (campione di 472 file). È una
  scelta deliberata a favore della qualità della correzione.
- **Ablazione** (vocadito, frame): la regola inter-armonica limitata all'aggancio armonico (bit 32, variante provata in
  questo round) teneva VR 0.9960 ma lasciava 27 183 falsi allarmi; soglie 0.65–0.9 / 0.6–0.85 lasciano 26 132 / 25 158
  falsi allarmi; soglie severe solo all'inizio dei segmenti voiced, solo sotto il livello della voce −14 dB, o solo per
  frame senza continuità di altezza: VR più alta ma falsi allarmi peggiori della 0.3.0 su almeno un dataset. Nessuna
  variante batte la 0.3.0 su tutte le metriche di entrambi i dataset; la scelta privilegia il canto e le correzioni
  sbagliate.
- **Seni puri** (benchmark di qualità, IMD): 200 + 300 Hz e 196 + 294 Hz (quinte) restano intatti come nella 0.3.0; la
  terza temperata C4 + E4, che la 0.3.0 correggeva verso un F0 inesistente (IMD+N −12.3 dB), ora è riconosciuta come
  accordo e lasciata intatta.
- **Bug trovato e corretto durante la validazione**: il rilevatore di ensemble giudicava le parziali alte anche quando
  non esistevano, così ogni tono puro risultava "coro" e Auto lo passava al vocoder (THD+N dei seni trasposti identico
  tra preserve 0 % e 100 %, −48 dB). Test di regressione "A pure tone is a voice, two pure tones are a chord".
- Multi-F0: triadi, settime, terze, quarte, quinte non corrette; coro all'unisono riconosciuto come ensemble e ancora
  corretto; voce ferma, vibrato ±50 cent, grave, acuta, breathy e glissato senza falsi allarmi; coro stonato su accordo
  polifonico su oltre il 35 % dei frame e corretto su meno del 40 %.
- Contrast con tutti i motori (dispersione dei formanti attorno al trend 3.5 → 6.9–8.0 dB a +100 %, piatta a −100 %),
  Freeze con Voice e HNM (≤ 3 dB dall'inviluppo congelato), spento bit-esatto ovunque.
- True peak: seno a fs/4 con campioni a −3 dBFS e picco vero 0 dBFS → −1.002 dBFS con ceiling −1 dB; ingresso clippato
  a fondo scala: picco vero d'uscita −0.29 dBFS con ceiling −0.3 dB (0.3.0, limitatore sui campioni: −0.25…−0.28 dBFS).
- **CPU** (`zygote_tune_perf`, tempo CPU del thread, migliore di 3 ripetizioni, stereo, 48 kHz). La macchina era al
  ~88 % per altri lavori, con rumore di ±2 punti; minimo su tre giri alternati 0.3.0 → 0.4.0: Live 7.0 → 7.5 %,
  Standard 10.8 → 10.6 %, High 10.5 → 9.1 %, Ultra 11.9 → 10.2 % di un core. Profilo dei componenti: analisi multi-F0
  1.25 % di un core. La ricerca della salienza usa tabelle precalcolate e una tabella sparsa per i massimi: circa 4
  volte meno della prima versione, con risultati identici bit per bit. Lo stadio true peak salta l'interpolazione
  quando nessun campione della finestra può raggiungere il ceiling (decisione identica). La seconda serie armonica,
  spenta, non viene più calcolata (−0.3 %).
- 104 casi DSP e 8 del plug-in; benchmark sintetico del pitch invariato.

### 8.9 v0.4.1 — recall del parlato recuperata senza perdite

Obiettivo: recuperare la recall sul parlato persa nella 0.4.0 senza peggiorare **nessuna** metrica rispetto alla 0.4.0 né
alla 0.3.0, sul canto e sul parlato. Metodo: dump per frame delle grandezze usate dalle regole (`Tools/RenderTool`,
`--analyze`), ricerca offline delle soglie su vocadito (40 file) e su un file ogni 8 di PTDB-TUG (590), verifica sui
**4128 file di PTDB-TUG mai usati per la taratura**, su VocalSet e con i ritardi di Live e High. Riferimenti: renderer
0.3.0 e 0.4.0 ricompilati dai tag (`Research/Tools/zygote_tune_render_v*.exe`).

| dataset | analizzatore | RPA | VR | VFA | OCT | VDE | OA | voiced trovati | entro 50 ct | falsi allarmi | correzioni sbagliate |
|---|---|---|---|---|---|---|---|---|---|---|---|
| vocadito (40 file) | 0.3.0 | 0.9747 | 0.9912 | 0.2115 | 0.0073 | 0.0770 | 0.9121 | 214 347 | 210 782 | 23 208 | 26 773 |
| | 0.4.0 | 0.9777 | 0.9942 | 0.2096 | 0.0073 | 0.0744 | 0.9147 | 214 995 | 211 424 | 23 002 | 26 573 |
| | **0.4.1** | **0.9798** | **0.9946** | **0.2033** | **0.0051** | **0.0720** | **0.9181** | 215 083 | 211 874 | 22 314 | 25 523 |
| PTDB-TUG (4718 file) | 0.3.0 | 0.7976 | 0.9037 | 0.0468 | 0.0176 | 0.0585 | 0.9164 | 2 916 718 | 2 574 037 | 487 403 | 830 084 |
| | 0.4.0 | 0.7961 | 0.8985 | 0.0432 | 0.0175 | 0.0570 | 0.9188 | 2 899 931 | 2 569 501 | 449 355 | 779 785 |
| | **0.4.1** | **0.7977** | **0.9038** | **0.0407** | **0.0174** | **0.0539** | **0.9210** | 2 916 921 | 2 574 553 | 424 088 | 766 456 |
| PTDB-TUG, file mai visti (4128) | 0.3.0 | 0.7980 | 0.9041 | 0.0466 | 0.0175 | 0.0582 | 0.9167 | 2 545 832 | 2 247 065 | 424 243 | 723 010 |
| | 0.4.0 | 0.7966 | 0.8989 | 0.0429 | 0.0174 | 0.0567 | 0.9192 | 2 531 265 | 2 243 130 | 390 904 | 679 039 |
| | **0.4.1** | **0.7982** | **0.9041** | **0.0405** | **0.0173** | **0.0536** | **0.9214** | 2 545 879 | 2 247 501 | 368 923 | 667 301 |

- Ogni conteggio è migliore o uguale a entrambe le versioni, su tutti i file e sui soli file mai visti. Il margine sulla
  recall del parlato rispetto alla 0.3.0 è piccolo (+203 frame su 3.2 milioni, +47 sui mai visti): recuperata, non
  superata. Calo massimo su un singolo file mai visto rispetto alla 0.4.0: 3.6 punti.
- **Live (ritardo 0) e High (ritardo 8)**: vocadito completo e PTDB-TUG uno ogni 8, tutte le metriche migliori di 0.3.0 e
  0.4.0. In Live, senza contesto futuro, la condizione di inizio isolato è leggermente più larga (`IHR₃ < 0.75`,
  `L̂ > −20 dB`); parlato +63 frame voiced sulla 0.3.0.
- **VocalSet** (166 brani di canto, mai usati, senza riferimento): salti d'ottava tra frame consecutivi 5.56 al minuto
  (0.4.0: 8.03, 0.3.0: 6.32); segmenti voiced sotto i 50 ms 26.3 al minuto (28.0; 52.1). Salti oltre 400 cent 25.9 (30.9;
  22.2 nella 0.3.0, che però spezza la voce in quasi il doppio dei segmenti brevi).
- **Segmenti voiced sotto i 50 ms fuori dalla voce** (vocadito): il 6 % in meno della 0.4.0 in Standard (949 contro 1010) e il 7 % in
  Live. Una prima versione ne aggiungeva; la condizione severa per gli inizi isolati li ha tolti.
- **Benchmark di qualità**: THD+N, rumore, IMD, transitori, stereo, DC e clip identici alla 0.4.0. L'unica differenza è
  la frase con pause: la fine dell'ultima nota (3.60 s) resta nell'uscita invece di essere sbavata. È un evento
  dell'ingresso (6.9 dB sopra la soglia del rivelatore), in uscita più debole (1.6–4.2 dB); gli eventi senza
  corrispondente nell'ingresso restano 0 in tutte le versioni. Benchmark sintetico del pitch e di correzione identici.
- **Varianti scartate** (tutte peggiori di 0.3.0 o 0.4.0 su almeno una metrica): soglie della 0.3.0 sui frame forti, sui
  frame in continuità di altezza o sulla media di livello della voce; protezione delle discese di fine frase senza il
  controllo d'ottava (proteggeva anche gli errori d'ottava in giù); registro inizializzato dal primo frame sicuro (un falso
  allarme prima della voce lo teneva un'ottava lontano: 9.5 punti di recall in meno su un file).
- CPU (`zygote_tune_perf`, minimo su tre giri alternati, macchina al ~66 % di carico): Live 7.8 → 7.5 %, Standard
  13.1 → 11.9 %, High 13.1 → 12.5 %, Ultra 12.5 → 12.2 % di un core.
- 107 casi DSP e 8 del plug-in. I nuovi test confrontano le regole nuove con quelle della 0.4.0 (`checks 0xF`) sulla
  stessa consonante sonora (100 % contro 67 % di frame voiced) e sullo stesso respiro (4.8 % contro 5.1 %).

