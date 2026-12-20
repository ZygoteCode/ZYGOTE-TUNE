# ZYGOTE TUNE — Roadmap di sviluppo

Piano per milestone derivato dalla specifica di progetto (sezione 19). Ogni milestone termina con
commit + push su GitHub; ogni aggiornamento importante produce una release completa (non
pre-release) con changelog in inglese, VST3 e Standalone.

| # | Milestone | Deliverable | Stato |
|---|---|---|---|
| M1 | Ricerca | `docs/RESEARCH.md`, analisi concorrenti, lamentele, letteratura, licenze e brevetti; definizione ZVIA e modello matematico | in corso |
| M2 | Pitch detection core | stimatore multi-algoritmo con consenso, confidenza, voicing, gestione errori d'ottava; benchmark sintetici | da fare |
| M3 | Intelligenza musicale | segmentazione note, selezione target, scale, auto key, target MIDI, contesto accordi | da fare |
| M4 | Correzione (ZAPTE) | retune speed (anche negativa/predittiva), strength, flex tune, transizioni, stabilizzatore, lookahead | da fare |
| M5 | Risintesi | PSOLA, phase vocoder (phase-locked), preservazione consonanti, selezione ibrida | da fare |
| M6 | Formanti | analisi, preservazione, shift, scaling del tratto vocale, monitoraggio integrità | da fare |
| M7 | Espressione | vibrato, humanization, dual sustain, durata delle note | da fare |
| M8 | Creativo | robot, electronic, hard tune, vibrato artificiale | da fare |
| M9 | Plugin e GUI | parametri, automazione, MIDI, interfaccia ZYGOTE, browser preset, stato | da fare |
| M10 | Preset | 180+ preset verificati sul motore reale | da fare |
| M11 | Benchmark e release | misure, prestazioni, stabilità, documentazione, release v0.1.0 | da fare |

## Fuori dalla prima release (valutati, non promessi)

- Pitch Editing Studio offline completo (curva F0 modificabile, undo/redo, segmentazione manuale).
- Integrazione ARA2: non dichiarata finché non implementata e testata.
- Build macOS: il codice è portabile, ma la build e i test macOS richiedono una macchina Apple.
