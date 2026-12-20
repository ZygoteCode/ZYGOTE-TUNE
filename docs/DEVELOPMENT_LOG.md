# ZYGOTE TUNE — Log di sviluppo

Registro cronologico delle decisioni tecniche, dei risultati misurati e dei problemi incontrati.

## 2026-12-20 — Avvio del progetto

- Progetto separato da ZYGOTE COMP (repository e cartella distinti). Dello stesso autore riusa
  toolchain e identità visiva: `Theme.h`, `ZygoteLookAndFeel`, `Controls` copiati da ZYGOTE COMP.
- Toolchain: JUCE 9.0.7 (licenza AGPLv3), Catch2 v3.16.1, Visual Studio 2026 con CMake e Ninja
  inclusi; dipendenze copiate localmente da ZYGOTE COMP alle stesse versioni fissate in
  `scripts/fetch_dependencies.ps1`.
- Licenza del repository: AGPL-3.0-only, repository pubblico, per coerenza con ZYGOTE COMP.
- M1 avviata: sette ricerche parallele (correttori real-time, editor offline e hardware, lamentele
  degli utenti, stima del pitch, risintesi e formanti, percezione del canto e auto key, licenze e
  brevetti). Note in `docs/research/research_notes/Ricerca correzione intonazione vocale/`.
