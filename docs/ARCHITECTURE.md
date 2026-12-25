# ZYGOTE TUNE — Architettura

## 1. Moduli

| Livello | Percorso | Contenuto |
|---|---|---|
| DSP (C++20, senza JUCE) | `Source/DSP/` | libreria `zygote_tune_dsp` |
| — Core | `Core/` | convenzioni (`MathUtils.h`), FFT radix-2, filtri TPT e decimatore, FIFO SPSC e triple buffer |
| — Analisi | `PitchDetection/PitchAnalyzer` | MEPC: decimazione, YIN/NCCF via FFT, evidenza armonica, candidati, Viterbi a ritardo fisso, voicing, confidenza |
| — Contesto armonico | `HarmonicContext/` | libreria di scale, Auto Key (profili tonali, posteriore, ambiguità) |
| — Correzione | `PitchCorrection/CorrectionPlanner` | ZAPTE: scomposizione, target, glissati, retune, espressione, durata, humanize, vibrato da aggiungere, formanti, MIDI |
| — Note e vibrato | `PitchCorrection/NoteTracker`, `VibratoObserver` | quale nota si canta (cammino di costo minimo), vibrato e centro senza guardare avanti (0.5.0) |
| — Rescue | `PitchCorrection/MelodyDecoder` | la nota intesa da chi stona: scarto, compressione e precisione imparati nota per nota (0.5.0) |
| — Risintesi | `Resynthesis/` | `PsolaShifter` (formant-preserving), `LiveShifter` (bassa latenza), tracce temporali analisi→risintesi |
| — Orchestrazione | `ZviaProcessor` | catena completa, budget di latenza per modalità, telemetria lock-free |
| Plugin (JUCE) | `Source/PluginProcessor`, `Parameters`, `Presets`, `PluginEditor`, `UI` | parametri, MIDI, stato, preset, interfaccia |
| Strumenti | `Tools/` | `zygote_tune_render` (render/analisi per i benchmark), `zygote_tune_ui_snapshot` |
| Test | `Tests/` | Catch2: unità DSP, integrazione, tempo reale |
| Ricerca | `Research/Python`, `Research/Reports` | suite sintetica, metriche, baseline, report generati |

## 2. Flusso del segnale e tracce temporali

Ogni campione: guadagno d'ingresso → somma mid → `PitchAnalyzer::pushSample`; ogni hop (2.5 ms)
l'analizzatore emette un frame deciso (con il proprio ritardo di decodifica) che va (a) nella
`F0Track` usata dalla PSOLA per piazzare i marker e (b) a ZAPTE, che con il suo lookahead emette un
frame pianificato nella `ShiftTrack` (shift in cent, rapporto formanti, wet). La risintesi legge le
tracce per interpolazione temporale sull'asse dell'ingresso: il marker di sintesi `s` usa
`ShiftTrack.at(s)`. La latenza costante `L` garantisce che i dati necessari esistano quando
servono (nella modalità Live, senza lookahead, si usa il dato più recente; dalla 0.5.0 l'altezza è quella
dell'audio che il motore sta per leggere, misurata su un periodo dei campioni più recenti e prevista).

## 3. Thread e contratto real-time

- **Audio thread**: solo `ZviaProcessor::process` e lettura atomica dei parametri
  (`ParameterReader`). Nessuna allocazione (verificata dai test con contatore di allocazioni),
  nessun lock, nessun I/O. Tutti i buffer sono dimensionati in `prepare()`.
- **Message thread**: GUI a 30 Hz; legge i frame dalla FIFO SPSC (2048 frame) e lo stato
  (tonalità, latenza, livelli) dal triple buffer. Qualità e intervallo vocale cambiano la latenza:
  un timer (10 Hz) rileva il cambio e ripete `prepare()` con l'elaborazione sospesa
  (`suspendProcessing`), poi comunica la nuova latenza all'host (`setLatencySamples`). Questi due
  parametri non sono automatizzabili.
- **Determinismo**: nessuna sorgente casuale non riproducibile (humanize e variazione del vibrato
  usano generatori con seme fisso); l'uscita non dipende dalla suddivisione in blocchi
  (test di invarianza con blocchi da 64 e 1000 campioni: differenza esattamente 0).

### Ingresso Guide (0.5.0)
Secondo bus d'ingresso, spento finché l'host non lo collega. `ZviaProcessor::process` lo riceve come puntatore a parte, lo analizza
con un secondo `PitchAnalyzer` solo quando Rescue e *Follow Guide* sono attivi e non lo scrive mai in uscita. Le abitudini imparate del
cantante vivono nel pianificatore e sopravvivono a `reset()`; *Forget Singer* passa per un flag atomico.

## 4. Stereo
Analisi sul segnale mid; i marker PSOLA (o il ritardo del motore Live) sono condivisi dai due
canali, quindi l'immagine stereo non cambia e i canali non possono decidere note diverse.

## 5. Parametri e stato
97 parametri con ID stabili (`Parameters/ParameterLayout.h`), tra cui 12 interruttori di nota per
le scale personalizzate. Lo stato salva l'albero dei parametri con `stateVersion` e versione del
plugin; i preset sono JSON versionati (`zygote-tune-preset` v1) incorporati nel binario
(`Presets/Factory`) più i preset utente in `Documenti\ZYGOTE TUNE\Presets\User`.

## 6. Licenze e dipendenze

| Dipendenza | Versione | Licenza | Uso | Implicazioni |
|---|---|---|---|---|
| JUCE | 9.0.7 | AGPLv3 o licenza commerciale JUCE 9 | framework plugin e GUI | il progetto è distribuito sotto AGPL-3.0-only; una versione chiusa richiederebbe la licenza commerciale JUCE e nessun codice copyleft |
| Steinberg VST3 SDK (incluso in JUCE) | 3.8.x | MIT | client VST3 | avviso MIT in THIRD_PARTY_NOTICES |
| Catch2 | 3.16.1 | BSL-1.0 | solo test, non distribuito | nessuna |
| NumPy, SciPy, Matplotlib | correnti | BSD | solo ricerca/benchmark | nessuna |

Nessun codice di terzi è incorporato negli algoritmi: YIN, NCCF, PSOLA e i profili tonali sono
implementati dalle pubblicazioni (riferimenti in `docs/RESEARCH.md`). Brevetti: secondo la ricerca
(non è un parere legale) il brevetto Antares US 5,973,252 è scaduto nel 2018 e quelli su PSOLA e sul
phase vocoder di Laroche–Dolson sono scaduti; restano attivi o da verificare brevetti Celemony
(decomposizione polifonica, non usata), Smule (correzione guidata da partitura su dispositivi in
rete, non usata) e una domanda Antares "DVA" sulla preservazione del vibrato non ancora pubblicata,
da monitorare: l'approccio di ZYGOTE TUNE (scomposizione centro/vibrato con guadagni con segno) ha
precedenti documentati in Melodyne, VariAudio e Waves Tune.

## 7. Round 2: nuovi moduli

| Modulo | File | Ruolo |
|---|---|---|
| Motore spettrale | `DSP/Resynthesis/SpectralShifter` | vocoder di fase a picchi bloccati, true envelope |
| Motore HNM | `DSP/Resynthesis/HnmShifter` | armoniche + rumore, solo la differenza armonica è sintetizzata |
| Filtro d'inviluppo | `DSP/Formants/EnvelopeFilter` | Contrast e Freeze per PSOLA e HNM (0.4.0); formanti, Contrast e Freeze in Live senza latenza (0.5.0) |
| Ibrido, condizionamento, integrità | `DSP/ZviaProcessor` | scelta del motore, peso per frame, DC, livello |
| Studio (motore) | `DSP/Studio/StudioPlan.h`, `StudioModel` | timeline, piano lock-free, modello, segmentazione |
| Calibrazione | `DSP/Analysis/VoiceCalibration.h` | statistiche della voce dai frame del motore |
| Studio (GUI) | `UI/StudioView`, `UI/StudioInspector` | editor sulla timeline, inspector per nota |
| Voce (GUI) | `UI/VoicePanel` | calibrazione, profili JSON |
| Viste (GUI) | `PluginEditor`, `UI/Cards` | SIMPLE e ADVANCED sono due disposizioni degli stessi controlli; la scelta è in `Documenti/ZYGOTE TUNE/interface.json` (0.5.0) |

Thread: lo Studio vive sul message thread (timer a 10 Hz del processore: drena la FIFO di cattura, segmenta,
pubblica il piano in un `SnapshotBuffer` senza copia per il lettore); il thread audio legge il piano una volta
per blocco e la `TimelineMap` dalla posizione dell'host. Lo stato dello Studio (gzip + base64) è un figlio
`STUDIO` dello stato del plug-in; una copia compressa è tenuta per le richieste dell'host da altri thread, e un
ripristino fuori dal message thread viene applicato dal timer.

## 8. Leggere la canzone (0.8.0)

| Modulo | File | Ruolo |
|---|---|---|
| Filtro esatto | `DSP/PitchCorrection/SongFilter`, `SongKernels` | cantante, tonalità e melodia insieme, in forma chiusa ([MATHEMATICAL_MODEL](MATHEMATICAL_MODEL.md) 4.2, [NEURAL_DESIGN](NEURAL_DESIGN.md) 3.1) |
| Rete dal vivo | `DSP/Neural/IntentNet` | un passo di rete per tratto cantato, sopra il filtro; pesi incorporati nel plug-in, condivisi da tutte le istanze |
| Decisione | `DSP/PitchCorrection/IntentDecoder` | filtro + rete + accordi → nota da suonare, in modalità normale e in Rescue |
| Base nel side-chain | `DSP/HarmonicContext/BackingListener`, `BackingHarmony` | note, accordi, tonalità e accordatura della base; cambi di tonalità |
| FIND KEY | `DSP/PitchCorrection/KeyFinder` | la tonalità dai tratti cantati, sul message thread |
| Riprese intere | `DSP/Studio/StudioReader`, `DSP/Neural/TakeReader` | READ TAKE: la ripresa riletta dai due lati, in un thread a parte |
| Pagina SONG | `PluginEditor` | interruttori e che cosa si è capito |

**A rate.** Senza tonalità impostata, quello che una nota insegna costa circa 0.25 ms di conti, più 0.15 della rete: in un solo blocco audio da 32 campioni (0.67 ms) sarebbe un picco
pericoloso. Il lavoro è diviso in pezzi da 20–110 µs (`SongFilter::work`, un giro di rete per volta); il motore ne fa uno in quattro punti fissi fra un frame di analisi e il successivo
(`CorrectionPlanner::think`), mai nel campione in cui lavora l'analisi. Chi non chiama `think()` li trova fatti all'inizio del `push()` seguente: il risultato non dipende dalla dimensione dei
blocchi. Finché non è finito (uno o due frame, 2.5–5 ms; con la base fino a tre) valgono le risposte di prima, e in Rescue una nota legata a un'altra tiene quella di prima. Quando la voce si ferma si
impara subito, così alla nota dopo è già tutto pronto.

Blocco più lungo su un minuto di canto vero, Live, 32 campioni a 48 kHz (0.67 ms), tempo minimo di cinque prove per ogni blocco: 0.7.0 0.30 ms; prima delle rate 0.80 ms, con la rete 1.04, con la base
1.06; ora 0.26, 0.27 e 0.37. Sulla build definitiva, con il computer meno fermo (0.7.0 fra 0.24 e 0.42): 0.27, 0.32 e 0.42.

**Stato**: 97 parametri. Il cantante, la tonalità e la base conosciuti sono la proprietà `songMemory` dello stato (base64, con versione); `olderSound` dice quale suono tiene una sessione salvata prima.
