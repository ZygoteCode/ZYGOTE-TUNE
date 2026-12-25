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
Eseguito internamente nella 0.6.0 con i correttori installati sulla macchina di sviluppo: stesso host VST3
(`zygote_tune_host`), stesse registrazioni (vocadito), stessa tonalità e stesso misuratore. I risultati non sono
pubblicati e **nessuna superiorità è dichiarata**: un solo dataset, impostazioni scelte da noi, nessun test d'ascolto, un
prodotto non caricabile nell'host. Il confronto ha aperto le voci 10 e 11 della roadmap.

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

### 8.10 v0.5.0 — le note, il vibrato, Rescue, il Live

Tutto è confrontato con la 0.4.1 (`Research/Tools/zygote_tune_render_v0.4.1.exe`) sulle stesse registrazioni. L'**uscita audio** è misurata con un
analizzatore fisso (quello della 0.4.1, centrato) qualunque sia il motore sotto esame, e i frame che contano sono scelti solo
sull'ingresso.

#### Uscita su canto vero (`run_real_output_benchmark.py`)

| registrazioni | qualità | impostazioni *hard*: mediana / p90 dal semitono | *natural*: centri delle note, mediana / p90 | *natural*: frame oltre 25 cent |
|---|---|---|---|---|
| vocadito (40) | Live | 9.28 / 27.6 → **0.82 / 5.4** | 8.54 / 35.4 → **2.53** / 38.3 | 32.8 % → **4.0 %** |
| | Standard | 1.55 / 8.5 → **0.88 / 4.0** | 3.63 / 35.1 → **1.33 / 33.8** | 7.8 % → **3.0 %** |
| (20) | High | 1.61 / 8.9 → **0.92 / 4.6** | 4.49 / 30.6 → **1.08 / 21.2** | 10.3 % → **4.3 %** |
| VocalSet (104) | Live | 10.49 / 33.2 → **0.52 / 2.8** | 9.50 / 39.9 → **2.43 / 34.8** | 36.9 % → **13.5 %** |
| | Standard | 1.28 / 10.0 → **0.68 / 2.4** | 6.94 / 35.9 → **1.61 / 32.8** | 23.5 % → **15.2 %** |
| | High | 1.21 / 7.6 → **0.69 / 2.6** | 4.70 / 30.8 → **1.53 / 22.5** | 25.5 % → **17.7 %** |

- L'unico numero più alto è il p90 dei centri in Live su vocadito (35.4 → 38.3). È un difetto della misura: i 88 tratti oltre 25 cent (97 con la
  0.4.1) sono tutti scivolate lente su due note, e la media di un tratto "metà su una nota, metà sull'altra" cade in mezzo anche se
  ogni istante è intonato. Istante per istante il p90 scende da 41.2 a 14.3 cent.
- Su VocalSet i frame oltre 25 cent restanti sono il vibrato, che a 100 % resta com'è.
- **Attacchi in fase** (Standard e High, PSOLA e Auto): la catena dei grani scivolava fuori dalla voce dove una consonante incontra una nota
  grave e ci restava, quindi ogni nota partiva sfasata dal segnale secco con cui viene sfumata. Ora in assenza di voce i grani tornano sui
  marker: il voicing perso nell'uscita scende (vocadito, *natural*: Standard 0.0035 → 0.0016, High 0.0027 → 0.0019), le variazioni di livello si stringono e a
  Strength 0 l'uscita è identica all'ingresso **anche sulle voci vere** (residuo da +4 dB a −262 dB). Il README lo affermava già, ma era vero
  solo per i segnali sintetici.
- **Correzione letta sul periodo** (Standard, High, Ultra): il PSOLA leggeva la correzione all'istante di uscita del grano, fino a mezzo periodo
  dal periodo che ricostruisce. Sulle stesse registrazioni, impostazioni *hard*: Standard 1.41 / 5.9 → 0.88 / 4.0 cent, High 1.47 / 6.3 → 0.92 / 4.6.
- Trasposizione di ±300 cent: in Standard e High come nella 0.4.1 (errore di shift entro 0.01–0.1 cent, inviluppo entro 0.02 dB) con meno
  voicing perso (Standard 0.0104 / 0.0124 → 0.0086 / 0.0105, High 0.0091 / 0.0105 → 0.0083 / 0.0094). In Live i formanti restano al loro posto (spostati di +18 / −16 cent
  invece di ±300; distanza dell'inviluppo 6.1–6.6 → 2.3–2.4 dB), con un errore di shift di 1.26 / 1.59 cent invece di 0.77 / 0.91 e una
  periodicità di −0.012 invece di −0.003 verso il basso. Strength 0 in Live: residuo −261 dB (era +2.3 dB sopra i 600 Hz).

#### Vibrato (`run_vibrato_benchmark.py --every 4 --mode engine --cases off,minus,keep`, 25 registrazioni VocalSet con vibrato, impostazioni predefinite di ogni versione)

54 note sotto i 440 Hz (estensione cantata ±68 cent) e 4 acute (±100 cent).

| Vibrato 0 % | rimasta 0.4.1 → 0.5.0 (mediana) | note acute | cambi di nota sbagliati al secondo (acute) | scatti al secondo | centro della nota |
|---|---|---|---|---|---|
| Live | 50.8 → **3.5** cent | 82.3 → **7.5** | 3.70 → **0.34** (6.82 → **1.24**) | 0.89 → **0.31** | 10.8 → **0.4** cent |
| Standard | 22.4 → **2.4** | 36.0 → **3.5** | 2.74 → **0.21** (7.44 → **0.62**) | 1.37 → **0.14** | 4.0 → **0.4** |
| High | 28.4 → **2.2** | 38.2 → **2.4** | 1.06 → **0.14** (0.62 → **0**) | 0.62 → **0.10** | 2.0 → **0.3** |

- A −100 % la 0.4.1 lasciava 83, 57 e 22 cent (note acute 144 in Live), capovolti; ora è come 0 %.
- Con Vibrato 100 % il vibrato resta: mediane 60.9, 63.2, 65.5 cent su 68 (0.4.1: 61.3, 63.9, 65.6), centro a 2.4–3.8 cent dal semitono invece
  di 4.8–11.0, scatti 1.13 / 1.54 / 0.58 → 0.41 / 0.17 / 0.21 al secondo. In media Standard e High lo rendono 3 cent più piccolo (62.0 e 64.1
  contro 65.2 e 66.9), anche perché nella 0.4.1 i salti di nota allargavano la misura; sulle note acute Standard 105.8 → 92.4 su 100.5.
- Le medie a 0 % sono più alte delle mediane (13.8, 5.6, 4.5) per pochi abbagli d'ottava dell'analizzatore di misura su singoli frame,
  verificati a mano; restano movimenti veri nelle note cantate quasi a metà fra due semitoni.
- Vibrato 50 % ne lascia la metà (piano: 29–32 cent su 65–68; report di correzione: 39.9 su 80). Il PSOLA ora legge la correzione sul periodo
  che ricostruisce: sul vibrato sintetico di ±80 cent spento restano 1.8 cent (0.4.1: 10.4).
- Vibrato aggiunto: chiesti 60 cent, misurati 60; periodo e profondità variano del 5 e del 13 % da ciclo a ciclo (cantanti veri: 4.6 e 11 %).

#### Nota giusta (pianificatore da solo, 98 registrazioni con vibrato, 46 senza, 40 brani vocadito; note entro 35 cent dal semitono)

| | Live | Standard | High |
|---|---|---|---|
| con vibrato largo | 0.860 → **0.990** | 0.902 → **0.989** | 0.944 → **0.998** |
| VocalSet, senza tecnica di vibrato | 0.949 → **0.990** | 0.964 → **0.990** | 0.983 → **0.994** |
| vocadito | 0.965 → **0.980** | 0.974 → **0.985** | 0.981 → **0.994** |

- Una nota tenuta a metà fra due semitoni con un'oscillazione lenta di 15 cent non cambia (Stabilizer 50 e 100 %, come la 0.4.1).
- **Arrivo sulla nota** dopo l'inizio della sua parte ferma, quota di note oltre 50 ms, 0.4.1 → 0.5.0: vocadito Live 3.6 → 3.8 %, Standard 2.5 → **4.1 %**;
  VocalSet Live 5.1 → 4.8 %, Standard 4.4 → **5.1 %**; in High nessuna nota oltre 0 ms. Sono passaggi legati lenti di un semitono, o note nuove
  cantate a 30 cent e più dal semitono: il tracciatore chiede più prova prima di lasciare la nota. Provato e scartato un cambio più economico
  quando la voce si allontana: gli attacchi arrivavano prima, ma i cambi sbagliati sul vibrato crescevano (Standard 0.23 → 0.31–0.45 al secondo).

#### Rescue (`run_rescue_benchmark.py --modes live,standard,high`, Standard, 91 melodie vere stonate apposta)

20 brani vocadito e 71 esercizi e arie VocalSet, riportati in tono e poi stonati (scarto, intervalli, errore per nota, vagare, deriva). Quota del
tempo cantato sulla nota intesa; fra parentesi il tempo a più di due semitoni. La colonna 0.4.1 è *Out Of Control*, identico bit per bit (il
renderer 0.4.1 non ha il modo `--plan`).

| cantante | 0.4.1 | 0.5.0 senza Rescue | Rescue 60 % | Rescue 100 % | con guida |
|---|---|---|---|---|---|
| intonato | 0.951 | **0.972** | 0.938 | 0.911 | 0.965 |
| sempre calante o crescente (~70 cent) | 0.704 | 0.724 | **0.855** | 0.830 | **0.962** |
| intervalli stretti (75 %) | 0.623 | 0.628 | 0.716 | **0.759** | **0.962** |
| irregolare (75 cent per nota) | 0.571 (0.010) | 0.591 (0.005) | 0.613 (0.027) | 0.615 (0.049) | **0.962** (0) |
| scarso (tutto insieme) | 0.499 (0.024) | 0.514 (0.019) | 0.589 (0.025) | **0.632** (0.037) | **0.961** (0) |
| disperato (105 cent per nota, intervalli al 70 %) | 0.320 (0.181) | 0.325 (0.174) | 0.381 (0.194) | **0.414** (0.210) | **0.961** (0) |

- Cambi di nota dentro una nota, al secondo: 0.4.1 1.2–2.9, 0.5.0 0.2–1.8, Rescue 0.3–1.4, con la guida 0.3.
- Live e High danno gli stessi valori entro 0.02 (con la guida High 0.973–0.975). Chi è intonato perde un po' con Rescue acceso: serve a chi
  stona. Quando sbaglia può sbagliare di molto: con il cantante irregolare il tempo a più di due semitoni sale da 0.5 a 2.7 %. **Errori simulati
  su voci vere**: con cantanti davvero stonati resta da provare.

#### Altezza, ottave, voicing (motore vero, ritardo di Standard)

| | RPA | errori d'ottava | voicing |
|---|---|---|---|
| vocadito (40 file) | 0.9798 → **0.9828** | 1104 → **406** frame (0.51 → 0.19 %) | identico |
| PTDB-TUG (4718 file, parlato) | 0.7977 → **0.7978** (+291 frame entro 50 cent) | quota 0.0174 → **0.0173** | identico (2 916 921 trovati, 424 088 falsi allarmi) |

#### Qualità, CPU, test

- Suoni sintetici: THD+N del Live a riposo −109 → −148 dB, artefatti con DC −113 → −162 dB; THD+N in media 1.1 dB meglio, con due casi peggiori di
  oltre 1 dB (Live +500 cent −71.8 → −70.1 dB, Standard a riposo −114.2 → −112.6 dB). Rumore fra le armoniche +0.7 dB in media (+0.4 dalla lettura
  della correzione sul periodo), ogni scarto sotto −100 dB tranne Live −500 cent (−83 → −78 dB); IMD e stereo invariati; nessun clic che non sia
  già nell'ingresso (0 eventi in più in ogni caso).
- Un ingresso a fondo scala trasposto in Live esce 2–3 dB più basso: rimettendo i formanti i picchi crescono e il limitatore li tiene.
- Stop digitale improvviso in Live trasposto di ±500 cent: il filtro dei formanti si spegne in ~35 ms (−23 dBFS nei primi 2 ms, poi da −41 a
  −66 dBFS, sotto −100 dBFS entro 38 ms); la 0.4.1 si fermava subito, ma spostava i formanti. Campioni NaN/Inf in ingresso in Live +500 cent:
  l'uscita resta finita e uguale a quella senza errori, spostata di 3.4 ms (cambia il punto di giunzione).
- Latenza invariata in ogni modalità. CPU, stereo a 48 kHz, un core, migliore di 3 esecuzioni alternate, WAV inclusi (`cpu_dev.py`). A macchina
  libera, sul motore prima delle correzioni finali (che non aggiungono lavoro misurabile): Live 4.9 → 5.8 %, Live con ±300 cent 5.9 → 7.8 %,
  Standard 9.9 → 9.6 %, High 9.7 → 10.1 %, Ultra 9.9 → 10.3 %. Sulla build finale, con la macchina occupata al 96 % da altri processi (numeri gonfiati
  per entrambe le versioni): Live naturale 5.9 → 6.5 %, **Live hard tune 5.9 → 10.8 %** (il filtro dei formanti lavora quando la correzione è
  grande), Live +300 cent 9.3 → 13.8 %, Standard 16.5 → 16.6 %, High 15.2 → 16.3 %, Ultra 14.6 → 13.6 %. Rescue non si misura; la guida aggiunge
  un secondo analizzatore quando è accesa.
- *Out Of Control*: 1656 render del pianificatore identici bit per bit alla 0.4.1.
- 131 casi DSP e 11 del plug-in, tutti verdi. I nuovi: trasparenza attraverso le consonanti con ogni motore, vibrato largo e acuto che non cambia mai nota,
  nota a metà fra due semitoni che non ondeggia, Vibrato 50 % che ne lascia metà, vibrato spento in tre modi, vibrato aggiunto,
  sbavature, glissati e slur, Rescue, guida (mai udibile: uscita identica bit per bit), Formant in ogni qualità e motore, manopole trascinate col mouse
  nelle due viste, FIND KEY.
- Ancora da fare: prove d'ascolto, prove con cantanti stonati veri, DAW e pluginval.

### 8.11 v0.6.0 — i prezzi della 0.5.0

Ogni prezzo della 0.5.0 rimisurato sulle stesse registrazioni e con gli stessi strumenti della 8.10, contro la 0.5.0
(`Research/Tools/zygote_tune_render_v0.5.0.exe`) e, dove dice qualcosa, contro la 0.4.1. Dove si poteva ripagare senza
peggiorare un altro numero è stato fatto; dove no, la ragione è misurata ("Provato e non tenuto").

#### Uscita identica dove nulla doveva cambiare

- **Standard, High, Ultra**: l'uscita della 0.5.0 campione per campione (3 brani vocadito, impostazioni naturali, hard e
  ±300 cent: differenza massima 0). Su vocadito e VocalSet ogni numero della 8.10 è uguale.
- **Live**: l'uscita della 0.5.0 a meno della precisione dei tappi in float e del silenzio digitale (sotto). Su vocadito
  (hard, naturale, ±300 cent, livelli), VocalSet e vibrato ogni numero della 8.10 è uguale.
- **Pianificatore**: identico alla 0.5.0 in ogni qualità: nota giusta, cambi sbagliati, arrivo sulla nota, Rescue.
- **Sessioni salvate prima della 0.5.0**: motore della 0.4.1, uguale al renderer 0.4.1 campione per campione (5 ingressi
  × Live, Standard, High × predefiniti 0.4.1, hard, ±300 cent, Formant Contrast: differenza massima 0).
- **Out Of Control**: 1656 render del pianificatore identici bit per bit (alla 0.5.0 e quindi alla 0.4.1).

#### Rescue Auto (`run_rescue_benchmark.py`, 91 melodie, Live / Standard / High)

| cantante | Rescue (come nella 0.5.0) | Rescue + **Auto** |
|---|---|---|
| intonato | 0.938 / 0.938 / 0.950 | **0.962 / 0.962 / 0.969** |
| sempre calante o crescente (~70 cent) | 0.859 / 0.855 / 0.866 | 0.829 / 0.839 / 0.841 |
| intervalli stretti (75 %) | 0.713 / 0.716 / 0.732 | 0.705 / 0.710 / 0.714 |
| irregolare (75 cent per nota) | 0.618 / 0.613 / 0.625 | 0.613 / 0.607 / 0.604 |
| scarso (tutto insieme) | 0.602 / 0.589 / 0.595 | 0.599 / 0.593 / 0.594 |
| disperato | 0.392 / 0.381 / 0.380 | 0.387 / 0.388 / 0.384 |

- Auto aspetta finché il cantante non si mostra stonato: chi è intonato perde con Rescue acceso 1 punto invece di 3–4; chi
  stona sempre ne perde 2–3, perché Auto deve prima impararlo. Per questo è un interruttore, spento di default.
- La lettura del cantante (scarto, intervalli, errori) si impara anche con Rescue spento (test: −68 cent letti entro 25).

#### Silenzio improvviso, continua, campioni non numerici (`run_quality_benchmark.py`, robustezza)

- Stop digitale in Live trasposto di ±500 cent: coda 33–48 ms → **5 ms**, poi zero esatto (prima: energia a −76…−84 dB
  ancora dopo 20 ms, ultimo campione non nullo dopo un secondo). Continua di 0.05 in ingresso: 0.04998 / 0.05009 in uscita.
- NaN e ±∞ in ingresso: scarto massimo dall'uscita senza errori −22…−30 dB → **−63…−65 dB**, nessuno spostamento (era
  3.4 ms a +500 cent).
- THD+N, rumore fra le armoniche, IMD, clic, transitori e stereo: identici alla 0.5.0. Unico numero più alto: gli
  artefatti con un ingresso in continua nel Live a ±500 cent, −162 → −156 dB (tappi in float, sotto il rumore di un file a
  24 bit; 0.4.1: −113 dB).

#### Precisione della trasposizione (`run_transposition_meter.py`, vocadito, mediana in cent, +300 / −300)

| | 0.4.1 | 0.5.0 | 0.6.0 |
|---|---|---|---|
| Live | 0.40 / 0.41 | 0.60 / 0.65 | **0.60 / 0.65** |
| Standard | 0.74 / 0.83 | 0.73 / 0.84 | **0.73 / 0.84** |
| EQ fisso sull'uscita di un ricampionatore (controllo) | | | 0.41 / 0.41 |

- Il misuratore trova ogni armonica chiara dell'ingresso nell'uscita e prende la mediana dei rapporti di frequenza: un EQ
  fisso non lo sposta (il vecchio "scarto di shift" passava da 0.76 a 1.23 cent con ±12 dB di EQ). Tenere fermi i formanti
  mentre l'altezza si sposta costa al Live 0.2 cent rispetto alla 0.4.1, che li spostava con l'altezza: invariato dalla
  0.5.0 e molto sotto la soglia d'udibilità. Lo Standard (PSOLA, che li ha sempre tenuti fermi) è uguale nelle tre versioni.

#### CPU (`zygote_tune_perf`, 48 kHz, stereo, un core)

| | 0.4.1 | 0.5.0 | 0.6.0 |
|---|---|---|---|
| Live, naturale | 7.4–8.8 % | 9.6–9.9 % | **8.7–9.3 %** |
| Live, +300 cent | 7.8–8.4 % | 12.9–13.5 % | **11.9–12.4 %** |
| Standard | 13.9–15.3 % | 15.5–16.3 % | 14.7–15.0 % |
| High | 13.8–14.5 % | 15.4–15.9 % | 14.8–15.1 % |
| Ultra | 14.0–14.4 % | 14.1–15.5 % | 13.7–15.8 % |

- Due esecuzioni alternate con la macchina occupata da altre sessioni: numeri gonfiati per tutte le versioni e rumorosi.
  Una misura precedente con meno carico, sul filtro quasi uguale: Live 9.5 contro 9.7–10.0 %, +300 cent 10.8–11.4 contro
  13.2–14.0 %. Standard, High e Ultra hanno l'uscita della 0.5.0: le loro differenze sono rumore.
- Il filtro dei formanti del Live costa circa il 60 % di cicli in meno (conto dei cicli del thread: progetto ~128 → ~80 mila
  cicli, FIR −70 %). Il Live resta sopra la 0.4.1, che non teneva fermi i formanti.

#### Host VST3, pluginval, confronto

- pluginval 1.0.4 (Windows), strictness 10, `--skip-gui-tests`: **SUCCESS**, 21 gruppi di test compreso il validatore VST3
  di Steinberg, ripristino dello stato, automazione, thread safety dei parametri e fuzzing.
- `zygote_tune_host` (nuovo, JUCE): l'uscita del VST3 è identica bit per bit con blocchi di 32, 333, 512 e 4096 campioni
  (Live, Standard, High, anche trasposti di due ottave). Ripetuto sul binario finale, come pluginval.
- Confronto interno con altri correttori: sezione 6.

#### Provato e non tenuto

- **Legati lenti** (5.10): un cambio di nota a metà prova quando la voce ha lasciato la nota e riposa altrove anticipava i
  legati (VocalSet in Live: note oltre 50 ms 4.8 → 3.7 %; vocadito in Standard 4.1 → 2.7 %) ma seguiva chi scivola dentro
  una nota (centri: VocalSet Live p90 34.8 → 36.2, vocadito Standard mediana 1.35 → 1.58, High p90 21.3 → 24.5).
- **Correzione media sul periodo nel PSOLA**: −0.4 dB di rumore fra le armoniche, ma hard tune meno esatto (vocadito, p90
  3.9 → 4.0 cent, frame oltre 25 cent 1.8 → 1.9 %).
- **Filtro Live senza separazione a 20 Hz** (continua esatta per progetto, pareggio solo in banda, niente pareggio lento):
  coda chiusa, ma più scatti sul vibrato tenuto (0.41 → 0.48 al secondo) e scarto di livello più largo nelle trasposizioni
  (fino a +1.14 dB invece di +0.89). Varianti (pareggio lisciato, uniforme, fasi confrontate alla stessa frequenza) in 8.4.
- **Scivolate nette** per il cantante calante (roadmap 10): attesa più breve ma più cambi sbagliati sul vibrato (Live
  +0.03, Standard +0.04 al secondo).
- **Vibrato 100 % più largo**: filtro a tacca (+1.7 cent di vibrato, p90 dei centri fino a +0.7), centro lento (vibrato
  intero, centri 8 volte meno precisi).

#### Test

- 134 casi DSP e 12 del plug-in, tutti verdi. Nuovi: coda dopo uno stop digitale, campioni non numerici, legato lento seguito una volta sola, Rescue Auto e
  lettura del cantante, sessioni vecchie col motore 0.4.1.
- Ancora da fare: prove d'ascolto, cantanti stonati veri, prove a mano nelle DAW, voci 10–12 della roadmap.

### 8.12 v0.7.0 — latenza minima, MIDI in uscita, accordature, armonie, CPU

Ogni funzione nuova è spenta di default; con le impostazioni di sempre la 0.7.0 dà l'uscita della 0.6.0 entro
l'arrotondamento delle FFT nuove dell'analizzatore. Confronto con il renderer della 0.6.0 (dal tag v0.6.0).

#### Identità con la 0.6.0 e la 0.4.1

| caso (5 brani vocadito, 20 s) | differenza massima | RMS relativo |
|---|---|---|
| Standard, High, Ultra (predefiniti) | 1.5·10⁻⁸ | ~10⁻¹⁰ |
| Live (predefiniti) | 1.2·10⁻⁷ | 2·10⁻⁹ |
| Live trasposto +300, Strength 0 | 1.5·10⁻⁷ | 5·10⁻⁹ |
| Standard trasposto −300, Strength 0 | 0 | 0 |
| Standard hard (Retune 0) | 7.5·10⁻⁹ | 10⁻¹⁰ |

- Le decisioni dell'analisi sono le stesse frame per frame (VocalSet, 305 mila frame; PTDB-TUG, 159 mila: nessun voicing,
  polifonia, nota d'accordo, ensemble o frequenza oltre 0.01 cent cambiati); le differenze sono l'arrotondamento delle FFT.
- **Sessioni salvate prima della 0.5.0**: identiche al renderer 0.4.1 campione per campione (15 casi su 15): tengono le
  trasformate della 0.4.1. **Out Of Control**: 1656 render del pianificatore identici.
- Rescue (91 melodie, Live e Standard, con e senza Rescue), vibrato (VocalSet, spento e tenuto, Live e Standard) e
  vocadito (metà dei brani, Live e Standard: hard, naturale, ±300 cent, livelli): ogni numero uguale alla 0.6.0.

#### Funzioni nuove (misurate)

- **LOW LATENCY**: Live da 173 a 118 campioni a 48 kHz (3.6 → 2.4 ms; 44.1 kHz: 158 → 105). Su vocadito (hard, naturale,
  ±300 cent, livelli) e sul vibrato di VocalSet ogni numero è quello del Live normale; ritardo puro esatto a Strength 0;
  la correzione di una nota calante 0.25 cent come nel Live normale; uscita mai sopra il ceiling, nessun campione toccato
  sotto il ginocchio.
- **MIDI OUT**: melodia di tre note cantata 20 cent calante con un respiro: note 60, 64, 67 in Live e Standard, attacchi
  entro 60–80 ms dal cambio di nota, ogni nota chiusa.
- **Accordature**: Mi cantato temperato in Do → 5/4 (−13.7 cent) entro 1 cent, Rast −50 entro 1.5, la tonica ferma, in Live
  e Standard; con il temperamento equabile uscita identica bit per bit. File Scala con rapporti e cent; rifiuti motivati.
- **Armonie**: terza sopra un Mi cantato 10 cent calante in Do maggiore: voce principale a 6399.5–6399.8 cent, armonia a
  6699.5, in Live e Standard; potenza dell'armonia oltre 100 volte quella che la voce principale ha a quell'altezza; voci
  spente → uscita identica.

#### CPU (`zygote_tune_perf`, 48 kHz, stereo, un core, due giri alternati, macchina occupata)

| qualità | 0.6.0 | 0.7.0 |
|---|---|---|
| Live | 9.4–9.6 % | **6.35 %** (−33 %) |
| Live, +300 cent | 10.9–11.5 % | **7.8–7.9 %** |
| Standard | 14.6–15.2 % | **11.2–11.4 %** |
| High | 13.7–14.6 % | **11.2–11.3 %** |
| Ultra | 13.9–14.2 % | **10.9–11.2 %** |
| analizzatore d'altezza da solo | 6.98 % | **3.85 %** |

- Due esecuzioni alternate con la macchina occupata da altre sessioni: i numeri assoluti sono gonfiati per entrambe le
  versioni, i rapporti no. Le armonie accese aggiungono un motore per voce (PSOLA, o Live con il suo filtro).

#### Qualità, host, pluginval, test

- Benchmark di qualità (sintetico): uguale alla 0.6.0 in ogni sezione tranne gli artefatti con un ingresso in continua nel
  Live a +500 cent (−156.2256 → −156.2259 dB).
- pluginval 1.0.4, strictness 10 (senza i test d'interfaccia): SUCCESS, 21 gruppi. Host VST3: uscita identica con blocchi
  da 32, 333, 512 e 4096 campioni in Live, Standard e High, e con armonie, accordatura e latenza minima accese. Questo test
  ha trovato un difetto prima della release: `reset()` non azzerava le voci d'armonia, quindi dopo un salto del trasporto
  la loro uscita dipendeva da quanto audio era passato prima; corretto (anche il seme della deriva riparte uguale) e coperto
  da un test con riscaldamento e reset.
- 146 casi DSP e 12 del plug-in, tutti verdi. Nuovi: latenza minima (latenza, ritardo puro, precisione, soft clip),
  MIDI OUT, accordature (mappa e inversa, naturale e Rast in Live e Standard, file Scala), armonie (intervalli di scala,
  voce reale in Live e Standard, voci spente).
- Ancora da fare: prove d'ascolto, cantanti stonati veri, armonie e accordature in sessioni vere.

### 8.13 v0.8.0 — la canzone letta, la base ascoltata, il timbro

Tutto con il motore esatto, senza reti, tranne dove è scritto. Esami e metodo: [NEURAL_DESIGN](NEURAL_DESIGN.md) 7; che cosa aggiungono le reti: 7.3.

#### Sessioni vecchie

| | |
|---|---|
| rese audio con il suono della 0.7.0 (sessioni 0.5.0–0.7.0), 12 brani, Live, Standard e High | 36 su 36 identiche byte per byte |
| piani del correttore, 91 melodie × 6 cantanti | 546 su 546 identici |
| sessioni prima della 0.5.0, Out Of Control | come nella 0.7.0 (prove automatiche) |

#### Nota giusta nel pianificatore vero

18 canzoni intere, quota del tempo cantato sulla nota intesa; da preciso, calante, intervalli stretti, dilettante, scarso, perso (`run_song_benchmark.py`):

| | 0.7.0 | ora |
|---|---|---|
| Live, tonalità, modalità normale | .944 .744 .739 .805 .593 .439 | **.953 .831 .793 .812 .596 .439** |
| Live, tonalità, Rescue | .957 .926 .878 .863 .673 .488 | **.965 .945 .917 .892 .724 .509** |
| Live, nessuna tonalità, normale | .919 .595 .498 .589 .428 .306 | **.957 .676 .612 .639 .440 .306** |
| Live, nessuna tonalità, Rescue | .941 .689 .583 .567 .443 .316 | **.973 .911 .804 .813 .507 .362** |
| Standard, tonalità, normale | .955 .752 .746 .814 .600 .441 | **.962 .843 .799 .822 .603 .441** |
| Standard, tonalità, Rescue | .967 .937 .895 .868 .677 .491 | **.973 .954 .925 .899 .732 .508** |
| Standard, nessuna tonalità, normale | .937 .595 .503 .598 .433 .309 | **.971 .685 .623 .646 .444 .309** |
| Standard, nessuna tonalità, Rescue | .956 .696 .589 .577 .444 .316 | **.984 .911 .807 .822 .507 .366** |

Cambi di nota dentro una nota, intonato, Live senza tonalità, Rescue: 1.66 → 0.77 al secondo.

91 registrazioni brevi, tonalità impostata (`run_rescue_benchmark.py`; intonato, sempre fuori, stretto, instabile, scarso, senza speranza):

| | 0.7.0 | ora |
|---|---|---|
| Live, normale | .972 .730 .627 .593 .514 .325 | .972 .737 .628 .593 .514 .325 |
| Live, Rescue | .938 .859 .713 .618 .602 .392 | .940 .865 **.742** .613 .614 .408 |
| Standard, normale | .972 .724 .628 .591 .514 .325 | .972 .731 .628 .591 .515 .326 |
| Standard, Rescue | .938 .855 .716 .613 .589 .381 | .948 .862 **.737** .625 .603 .397 |

**Unica casella sotto**: Live, Rescue, cantante instabile, −0.5 punti (e 1.1 punti di tempo in più oltre due semitoni dalla nota). Note oltre due semitoni, media dei sei: Live 4.40 → 4.43 %, Standard 4.35 →
4.62 %. Sulle canzoni intere, dove c'è più da imparare, nessuna.

#### FIND KEY

78 registrazioni vere (39 persone, due canzoni intere, nessun accompagnamento), chiedendo dall'inizio della canzone. Giusta = la tonalità in cui cantano, a meno di un semitono, o la relativa.

| | 0.7.0 | ora |
|---|---|---|
| canzone in maggiore: giusta / sbagliata | 74 / 26 % | **87 / 8 %** |
| canzone in minore | 54 / 46 % | **74 / 13 %** |
| quando risponde, mediana | 12 s | circa 30 s |
| cantanti simulati allenati: giusta | 78 % dopo 12 s | **100 % dopo 11 s** |

Il resto delle volte non risponde. Soglia 0.95 con almeno 16 tratti cantati (0.85 dopo 10 secondi con la base).

#### Tempo reale

- Uscita identica campione per campione con blocchi da 1, 32, 333, 512 e 4096: Live, Standard e High, con e senza tonalità, con la rete, con la base, con Rescue Learn al 50 %.
- Blocco più lungo e costo medio: [ARCHITECTURE](ARCHITECTURE.md) 8. Un minuto di canto stereo a 48 kHz, cicli del processo (Ryzen 5 3600), build definitiva: Standard 17.8 → 12.8 miliardi (8.0 → 5.7 % di un core,
  −29 %), Live 9.7 → 7.7 (4.4 → 3.5 %, −21 %; i formanti rimessi già da 20 cent ne costano 0.14).
- pluginval 1.0.4, strictness 10, senza finestre: SUCCESS, 21 gruppi. Prove: 201 di unità, 15 del plug-in.

#### Qualità e vibrato

Uscita su canto vero (`run_real_output_benchmark.py`, 20 brani vocadito, misuratore fisso della 0.4.1). Standard, 0.7.0 → ora:

| | distanza fra gli inviluppi | centri delle note | voicing perso | periodicità | errore di trasposizione, mediana |
|---|---|---|---|---|---|
| naturale | 0.89 → **0.80 dB** | 1.35 → 1.38 cent | 0.11 → 0.12 % | −0.0010 → −0.0012 | |
| hard | 0.92 → **0.83 dB** | 0.89 → 0.90 cent | 0.10 → 0.12 % | −0.0009 → −0.0011 | |
| +300 cent | 2.47 → **1.93 dB** | | 0.71 → 0.84 % | −0.0018 → −0.0026 | 0.98 → 1.06 cent |
| −300 cent | 2.04 → **1.45 dB** | | 0.88 → 0.94 % | −0.0056 → −0.0055 | 0.95 → 1.04 cent |

**Live**, dove i formanti ora tornano al loro posto già con le correzioni da 20 a 50 cent (prima da 40 a 100), con il guadagno calcolato sulle armoniche: distanza fra gli inviluppi 0.98 → **0.85 dB** (naturale e hard), a
−50 cent 1.86 → **1.11**, a +50 1.83 → **1.18**, a ±100 1.59 e 1.65 → 1.59 e 1.62; centri delle note 2.66 → 2.69 cent, hard tune 0.80 → 0.81 cent mediani, frame oltre 25 cent 2.43 → 2.43 %, livello uguale. Errore di altezza
vero (misuratore a rapporti) a ±50 cent 0.17 → 0.19 cent, a ±100 0.37 → 0.28. Trasposizioni di 150 cent e oltre: ogni numero uguale alla 0.7.0.

High uguale entro 0.02 dB. **Il prezzo del timbro**: trasponendo di 300 cent, 0.06–0.13 % di fotogrammi in più al bordo delle note letti come non intonati, e meno di un millesimo di periodicità. L'errore di trasposizione in più è del
misuratore, che legge un'altezza diversa quando cambia il timbro (8.11): con quello che un timbro non inganna (`run_transposition_meter.py`) l'altezza è la stessa di prima.

**Quanto è pulita la voce corretta**, con un misuratore che né un salto d'ottava né un timbro ingannano (`run_period_meter.py`: l'uscita contro se stessa un periodo prima, cercato solo attorno a quello atteso).
Fotogrammi che somigliano per meno del 97 % al periodo prima, e quante volte al secondo comincia un tratto così, 0.7.0 → ora; salti d'altezza e cambi di nota sono gli stessi:

| impostazioni naturali | Standard | Live |
|---|---|---|
| VocalSet, con vibrato (25 e 50 registrazioni) | 1.33 → 1.32 %, 2.10 → 2.08 /s | 2.15 → 2.12 %, 3.09 → 3.00 /s |
| VocalSet, senza (61 e 73) | 1.03 → 1.05 %, 1.66 → 1.68 /s | 1.96 → 1.94 %, 2.73 → 2.68 /s |
| vocadito (40) | 1.22 → 1.26 %, 2.13 → 2.20 /s | 1.71 → 1.70 %, 2.73 → 2.69 /s |

Trasponendo in Standard: di −1200 cent 16.8 → 15.3 %, −700 6.6 → 6.0, −300 1.64 → 1.66, +300 0.44 → 0.58, +700 2.8 → 2.2. In Live le trasposizioni sono quelle della 0.7.0.

- `run_quality_benchmark.py --quick`: rumore, intermodulazione, clic, transitori, stereo come nella 0.7.0; con la voce il timbro è più vicino all'originale ([MATHEMATICAL_MODEL](MATHEMATICAL_MODEL.md) 7.3). **Sinusoidi
  pure** trasposte di 500 cent in Standard: 2–5 dB in meno in su, 0.1–0.2 in giù (prima 1.3): fra le armoniche di una sinusoide non c'è un inviluppo da conservare, e il filtro rimette quello che misura.
- **Livello delle voci vere trasposte**, 26 registrazioni femminili da 150 a 750 Hz, Standard, scarto dall'ingresso in pezzi di 50 ms (dal 10 al 90 %): a +500 cent da −3.5…+0.3 dB (0.7.0) a **−0.3…+0.3** (−0.5 sopra i 450 Hz); a +300 da
  −1.3…+0.3 a −0.3…+0.3; a ±100 e a −500 uguale (±0.2).
- `run_vibrato_benchmark.py`, 50 registrazioni: ampiezza conservata, centro e scatti come nella 0.7.0 (Live, vibrato tenuto: 0.36 → 0.42 scatti al secondo, due in più su 104 note). Con le note intelligenti, su dodici note liriche larghissime (±96 cent), 0.4 scatti al secondo invece di 0 in Standard.
