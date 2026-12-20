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

## Prossimi passi (ordine proposto)

1. Analisi dei formanti (inviluppo spettrale, F1–F3 con confidenza), pannello formanti e monitor
   d'integrità ingresso/uscita in GUI.
2. Motore armonico-più-rumore per lo Studio (spostamenti ampi, modalità creative) con stadio di
   inviluppo comune; phase vocoder a picchi agganciati come rete di sicurezza.
3. Calibrazione della confidenza e dei default su registrazioni reali annotate (VocalSet, vocadito,
   PTDB-TUG: download da approvare), test d'ascolto ABX/MUSHRA.
4. Ottimizzazione CPU (FFT reali, hop adattivo) con profilazione dedicata.
5. Accordi da traccia MIDI con priorità sulle note di scala; curve di pitch disegnabili.
6. Pitch Editing Studio offline ed eventuale ARA2 (da dichiarare solo dopo test reali).
7. Build macOS (richiede macchina Apple).
