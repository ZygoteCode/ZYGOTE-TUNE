# ZYGOTE TUNE — Roadmap di sviluppo

Piano per milestone derivato dalla specifica di progetto (sezione 19). Ogni milestone termina con
commit + push su GitHub; ogni aggiornamento importante produce una release completa (non
pre-release) con changelog in inglese, VST3 e Standalone.

| # | Milestone | Deliverable | Stato |
|---|---|---|---|
| M1 | Ricerca | `docs/RESEARCH.md` (7 ricerche parallele + report), modello matematico, architettura | fatto |
| M2 | Pitch detection core | MEPC: YIN + NCCF + evidenza armonica, consenso con Viterbi a ritardo fisso, voicing, confidenza; benchmark sintetico | fatto (v0.1.0) |
| M3 | Intelligenza musicale | scale (26 + Custom), Auto Key con ambiguità, target MIDI | fatto (v0.1.0); contesto accordi: solo via MIDI Scale |
| M4 | Correzione (ZAPTE) | retune con semantica rigorosa (anche negativa), strength, flex, transizioni, stabilizzatore, lookahead | fatto (v0.1.0) |
| M5 | Risintesi | PSOLA formant-preserving, motore Live a bassa latenza, percorso consonanti | fatto (v0.1.0); HNM e phase vocoder: da fare |
| M6 | Formanti | shift e preservazione per grano, test armonico esatto | parziale: analisi formanti, pannello e monitor d'integrità da fare |
| M7 | Espressione | vibrato, humanize deterministica, dual sustain, durata delle note | fatto (v0.1.0) |
| M8 | Creativo | robot, electronic (steps), hard tune, vibrato artificiale | fatto (v0.1.0); curve di pitch disegnabili: da fare |
| M9 | Plugin e GUI | 50 parametri, MIDI, display pitch, analisi, tastiera, preset, undo/redo, scalabile | fatto (v0.1.0) |
| M10 | Preset | 180+ preset verificati sul motore reale | fatto (v0.1.0) |
| M11 | Benchmark e release | benchmark pitch/correzione/formanti/CPU, release v0.1.0 | fatto (v0.1.0); test d'ascolto, materiale reale e confronto commerciale da fare |

## Fatto nel round 2 (2026-12-20)

Monitor dei formanti; ZAPTE v2 (strategie, melisma, scoop, humanize per componenti, Dynamic Flex, accordi,
MIDI velocity/canale, vibrato sincronizzato); motori vocoder di fase e HNM con modalità Auto ibrida;
condizionamento dell'ingresso e integrità dell'uscita; robustezza dell'analisi (fuori intervallo, inter-armonico,
bicordi, fonazione); calibrazione della voce e profili; Pitch Editing Studio con curve disegnabili e timeline
delle tonalità; benchmark su dati reali (vocadito, PTDB-TUG, VocalSet) e benchmark di qualità audio con i
difetti trovati corretti; 199 preset.

## Prossimi passi (ordine proposto)

1. Test d'ascolto ABX/MUSHRA. ~~pluginval~~ (0.6.0, livello 10, senza i test d'interfaccia) e ~~test in un host VST3~~ (0.6.0,
   uscita identica con ogni dimensione di blocco); restano le prove a mano nelle DAW (Reaper, Cubase, Ableton, FL Studio).
2. ~~Immagine stereo con ritardo tra i canali~~ (fatto in 0.2.0, PSOLA; il Live scala ancora l'ITD).
3. ~~Quarte e quinte come bicordi~~ (0.3.0); ~~multi-F0 per accordi densi e cori~~ (0.4.0); migliorare i cori
   stonati su accordi.
4. ~~Contrast e Freeze per PSOLA e HNM~~ (0.4.0, filtro d'inviluppo).
5. ~~Limitatore di sicurezza~~ (0.3.0); ~~true peak~~ (0.4.0).
6. Ottimizzazione CPU. Il confronto interno (0.6.0) dice che è il fronte dove siamo più lontani dagli altri correttori. Fatto:
   ~~filtro dei formanti del Live~~ (0.6.0, −60 % di cicli), ~~FFT reali nell'analizzatore~~ (dopo la 0.6.0, −40 %, stesse
   decisioni). Da fare: FFT più veloce (radice 4 / SIMD), costo del PSOLA e del vocoder in parallelo nel modo Auto, multi-F0.
7. ~~Recall del parlato e correzione degli errori d'ottava~~ (0.4.1); ~~errori d'ottava in giù~~ (0.5.0, −63 % sul
   canto); restano gli attacchi un'ottava sotto e i raddoppi puliti delle voci acute.
8. ~~Live: correzione dell'audio in uscita e formanti al loro posto~~ (0.5.0). Idea aperta: la stessa finestra corta,
   centrata, anche in Standard/High/Ultra, dove oggi il Live segue meglio i movimenti veloci.
9. ~~Note seguite come note, vibrato davvero spento, Rescue per chi è molto stonato, vista semplice~~ (0.5.0, segnalazioni di un
   produttore). ~~Confronto con i correttori commerciali~~ (0.6.0, interno, non pubblicato). Da fare con persone vere: prove
   d'ascolto di Rescue con cantanti stonati.
10. Aperto dal confronto (0.6.0): un cantante calante che sale di un tono con una scivolata resta sulla nota vecchia finché la
    voce non passa la metà strada (8 % dei frame a due semitoni dalla nota intesa, 5 % con Rescue; gli altri correttori
    provati ne fanno meno). Una regola sulle scivolate nette accorciava l'attesa ma faceva tornare i cambi sbagliati sul
    vibrato: da studiare.
11. Aperto dal confronto (0.6.0): con le impostazioni naturali un altro correttore conserva meglio la periodicità della voce e
    perde meno voicing nell'uscita. Da studiare dove si perde (giunzioni del Live, grani del PSOLA, attacchi).
12. Legati lenti in Standard: il 4.1 % delle note arriva oltre 50 ms dopo (0.4.1: 2.5 %). Ogni regola provata nella 0.6.0
    seguiva anche chi scivola dentro una nota: serve una prova che distingua un legato da una deriva.
13. ~~Latenza minima nel Live~~ (0.7.0, 2.4 ms a 48 kHz), ~~MIDI in uscita~~, ~~accordature e Scala~~, ~~armonie~~ (0.7.0).
    Idee aperte: armonie guidate da MIDI (accordi suonati), terza voce, armonie nel percorso Out Of Control; Rescue che
    impara più in fretta all'inizio senza costare ai cantanti intonati.
14. **Nota intesa letta da tutta la canzone** ([NEURAL_DESIGN.md](NEURAL_DESIGN.md)): memoria delle frasi, tonalità e cantante stimati insieme, due reti
    allenate il 24 dicembre 2026 e promosse (dal vivo senza tonalità, ripresa intera). Resta: metterla nel plug-in (parametri, interfaccia, «rileggi la
    ripresa» nello Studio, sessioni vecchie identiche) e le prove d'ascolto.
15. **Timbro dopo la trasposizione**: il motore Standard lo cambia di 1.2–1.8 dB più di uno spostamento perfetto, il Live di 3–7 dB oltre mezza
    ottava (NEURAL_DESIGN, sezione 1). Filtro ad anello chiuso che confronta gli inviluppi delle armoniche di ingresso e uscita.
16. Valutazione di ARA2 (da dichiarare solo dopo test reali); build macOS (richiede una macchina Apple).
