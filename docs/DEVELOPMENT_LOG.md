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

## 2026-12-20 — M1–M9 in una sessione

- **Ricerca**: sette note di ricerca e report finale (`docs/RESEARCH.md`). Decisioni derivate: retune
  speed definita matematicamente (i concorrenti non la definiscono); correzione del solo centro con
  vibrato e micro-variazioni a guadagno con segno (precedenti: Melodyne, VariAudio, Waves Tune);
  latenza dichiarata per modalità; motore Live a bassa latenza perché i concorrenti dichiarano 1–4 ms.
- **MEPC** (`PitchAnalyzer`): primo bug trovato dai test — su un seno puro i minimi CMNDF ai multipli
  del periodo sono identici e il periodo vero non entrava nei 5 candidati; corretto includendo
  sempre il primo minimo sotto soglia e spareggiando verso i lag corti.
- **PSOLA**: lo shift era corretto ma a correzione nulla l'uscita non coincideva con l'ingresso
  (marker di sintesi che derivano rispetto a quelli di analisi). Corretto con finestre asimmetriche
  tra marker adiacenti (partizione esatta dell'unità) e avanzamento sulla spaziatura reale: null
  test 223 dB (poi 238 dB nella catena completa).
- **ZAPTE**: tre correzioni dai test — (1) una "tolleranza dipendente dalla confidenza" introduceva
  1 cent di residuo e allungava i tempi di retune dell'11 %: rimossa; (2) la retune negativa
  anticipava solo l'offset di correzione, non la nota: ridefinita come media anticausale della
  traiettoria del target; (3) il rilevatore di vibrato usava un centro che, senza vibrato già
  rilevato, seguiva il vibrato stesso (mai rilevato): ora usa un centro lento indipendente.
- **Benchmark**: il test end-to-end del vibrato ha rivelato un errore di datazione dei frame
  (~5 ms): il frame era datato al centro dell'intero buffer invece che dell'intervallo usato dal
  lag stimato. Residuo di rimozione del vibrato 25 → 9.5 cent. La metrica formanti basata sui picchi
  cepstrali era falsata dal campionamento armonico: sostituita da un test esatto sulle ampiezze
  armoniche (PSOLA preserva l'inviluppo entro 0.8–1.5 dB).
- **Plugin/GUI**: 50 parametri, 10 modalità, display del pitch, pannello analisi con Auto Key,
  tastiera, preset, undo/redo; stile grafico condiviso con ZYGOTE COMP.
- **Test**: 31 casi DSP + 7 casi plugin (parametri, latenza all'host, stato, MIDI, modalità, preset
  di fabbrica, editor). Un'istanza statica di `ScopedJuceInitialiser_GUI` faceva uscire i test con
  codice 116 alla chiusura: inizializzatore locale per test, come in ZYGOTE COMP.

## 2026-12-20 — Round 2: lavoro completo su analisi, motori, Studio e validazione

- ZAPTE v2 esposto nel plug-in (72 parametri): strategie per modalità, melisma, scoop, humanize per componenti,
  Dynamic Flex, accordi MIDI/manuali, MIDI velocity e canale, note virtuali, vibrato sincronizzato al tempo.
- Calibrazione della voce e profili salvati; profilo Custom (Calibrated).
- Motori vocoder di fase e HNM (sviluppati in worktree separati, integrati dopo revisione) e modalità Auto ibrida.
- Pitch Editing Studio: cattura sulla timeline dell'host, segmentazione, edit per nota, quantizzazione
  selettiva, curve disegnabili, undo/redo, stato nel progetto, timeline delle tonalità.
- Benchmark di qualità audio: 9 difetti trovati (giunzioni Live, note fuori intervallo, bicordi, DC, livello,
  immagine stereo, immagini del ricampionatore); 7 corretti con test di regressione, 2 documentati.
- Benchmark su dati reali (vocadito, PTDB-TUG, VocalSet scaricati con approvazione dell'utente, non versionati).
- Centro senza vibrato ai minimi quadrati per i modi con poco lookahead; fonazione (modale, breathy, testa, fry).
- 199 preset; documentazione aggiornata.

## 2026-12-20 — 0.2.0: formanti avanzate e immagine stereo

- Formant Contrast e Formant Freeze nel motore spettrale (true envelope), con presa in carico automatica in Auto.
- Correzione dell'immagine stereo nel PSOLA (ritardo tra i canali stimato e compensato per canale).
- 74 parametri, 201 preset; benchmark di qualità stereo rieseguito.

## 2026-12-20 — 0.3.0: limitatore di sicurezza, quarte e quinte

- Limitatore di sicurezza in uscita (campioni, attacco istantaneo, rilascio 50 ms, senza latenza), attivo di
  default con ceiling −0.3 dB; indicatore della riduzione nel pannello analisi. 76 parametri.
- Quinte e quarte riconosciute come bicordi (buchi su h5 e h7 del subarmonico comune).

## 2026-12-20 — 0.4.0: multi-F0, Contrast/Freeze per tutti i motori, true peak

- Limitatore true peak con lookahead (31 campioni di latenza fissa).
- Filtro d'inviluppo (LPC allineato, FIR a fase minima) per Contrast e Freeze con PSOLA e HNM; contrasto detrendato.
- Analisi multi-F0 (Klapuri) per accordi densi, rilevamento dei cori all'unisono.
- Ablazione delle regole di robustezza sui dati reali: individuate e corrette le regole che costavano voicing
  recall (seconda serie armonica sulle code di riverbero, fuori range sulle note acute con H1 debole, componenti
  subarmoniche f/3).
- Confronto con la release precedente: renderer della 0.3.0 ricompilato dal tag in un worktree temporaneo e valutato
  sugli stessi file (vocadito, PTDB-TUG completo) e sul benchmark di qualità. Lo spegnimento improvviso del PC durante i
  benchmark non ha lasciato file danneggiati (verificati byte nulli e righe).
- Due difetti trovati dalla validazione e corretti: il rilevatore di ensemble giudicava parziali inesistenti (ogni tono
  puro risultava un coro e Auto lo passava al vocoder); le quinte di toni puri non erano più riconosciute come
  bicordi dopo la conferma multi-F0 (aggiunto il riconoscimento dei toni puri, che copre anche le terze temperate).
- La regola inter-armonica limitata all'aggancio armonico perdeva il guadagno sui falsi allarmi della 0.3.0: ripristinata
  su ogni decisione con soglie 0.5–0.8 (canto meglio della 0.3.0 su tutte le metriche; parlato: meno falsi allarmi e
  correzioni sbagliate, recall −0.5 punti).

## 2026-12-21 — 0.4.1: recall del parlato recuperata, correzione d'ottava

- Richiesta: recuperare la recall sul parlato persa nella 0.4.0 "senza introdurre la minimissima regressione".
- Dump per frame delle grandezze delle regole e ricerca offline di coppie esenzione + rifiuto su due dataset insieme, con
  vincoli su ogni metrica contro 0.4.0 e 0.3.0; ogni configurazione poi verificata con il motore vero, perché
  l'isteresi della decisione voiced non è simulabile frame per frame.
- Tre idee che hanno pagato: il contesto dei 4 frame di lookahead (frame recuperati giusti nel 58 % dei casi, contro il
  27 %), il registro della voce (36 % dei falsi allarmi fuori registro, 8 % della voce) e la correzione d'ottava dai
  picchi a metà tra le armoniche (98.6 % di precisione sul canto).
- Difetti trovati verificando oltre i dati di taratura, corretti prima della release: registro inizializzato da un falso
  allarme (−9.5 punti di recall su un file mai visto), protezione delle discese di fine frase che salvava anche errori
  d'ottava in giù, frammenti voiced isolati nel rumore, sfarfallio tra due ottave ai margini della soglia, 18 frame in
  meno in Live sul parlato.
- Il PC si è spento durante la ricerca: file e dump integri, la ricerca è ripartita dallo stesso punto.

## 2026-12-21 — 0.5.0: Live preciso, formanti in Live, errori d'ottava verso il basso

- Richiesta: tre lavori per la release, sempre senza peggiorare nulla. Prima di toccare il motore è stato scritto un
  banco di prova che misura l'**uscita audio** su canto reale con un analizzatore fisso (quello della 0.4.1):
  `run_real_output_benchmark.py`. Ha trovato subito un difetto vecchio: il Live non era trasparente sopra ~600 Hz.
- **Live**: la correzione arrivava 15–20 ms in ritardo sull'audio. La decisione resta com'è; una seconda misura su un
  periodo dei campioni più recenti, con previsione, dà l'altezza dell'audio in uscita. Provate finestre da 0.6 a 2
  periodi, pendenze su 3–8 frame, smorzamenti 0–1: finestra corta, 3 frame e previsione intera ma limitata a 12 cent (senza limite, dopo un salto il correttore agganciava a volte il semitono sbagliato). La finestra di 0.9 periodi faceva
  ondeggiare la stima (rumore tra le armoniche −92 dB); con periodi interi e ultimo campione pesato è −135 dB.
- **Formanti in Live**: la prima versione con LPC lasciava i formanti a 190–210 cent dal posto giusto su voci reali,
  perché l'inviluppo LPC segue le armoniche; la vocale sintetica a 130 Hz non lo mostrava. L'inviluppo disegnato sulle armoniche
  ha risolto; l'analisi sincrona al periodo ha tolto il rumore residuo. Provate senza effetto apprezzabile: progetto ogni
  64–256 campioni, lisciamento 8–24 ms, finestra di 3 periodi, limite di banda 3–6 kHz.
- **Ottave verso il basso**: l'indizio spettrale di un singolo frame non basta, ma dopo un salto d'ottava la finestra
  lunga vede ancora l'altezza giusta nel 97 % degli errori. La prima regola toglieva il 75 % degli errori sul canto e
  andava bene sull'ottavo di PTDB-TUG usato per la taratura; su file mai visti il parlato perdeva 23 frame. Il dump completo
  dei 4718 file ha mostrato perché: una voce molto creaky, con raddoppi veri. Con la forza del raddoppio e con la
  condizione "la voce tiene le note" si perde un po' sul canto (63 % invece di 75 %) e il parlato migliora ovunque.
- Difetti trovati dal benchmark di qualità prima della release: coda lenta dopo un silenzio improvviso, consonanti più
  forti di 2 dB trasponendo, clic quando il filtro serviva di nuovo durante la dissolvenza. Tutti corretti, con test.
- Metodo: simulazione esatta sui dump (0 frame di differenza dal motore), griglie sotto il minuto, test in 5 parti in
  parallelo.
