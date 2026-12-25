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

### Le segnalazioni di un produttore, nella stessa release

Un produttore professionista ha provato la 0.4.1: il vibrato torna anche a 0 % o −100 % e sulle note alte le note si spezzano; Formant
non fa nulla se non con un preset; la correzione è precisa ma non decisa, le sbavature restano; troppi comandi; niente per chi è
davvero stonato. Ogni punto è stato prima riprodotto con una misura.
- **Vibrato**: vero. A 0 % un vibrato di ±93 cent usciva a ±61–91, a −100 % capovolto fino a ±137, e la nota bersaglio cambiava 4–11 volte al
  secondo. Cause: Natural Sustain lo riportava sulle note tenute, i valori negativi lo invertono, il target era la nota più vicina a
  una media mobile. Rifatto il nucleo: un tracciatore di note (cammino di costo minimo) e un osservatore del vibrato a poli imposti. Provati e
  scartati: costo di cambio uguale per tutti gli intervalli, finestra di fit per il vibrato (centri sbagliati), compensazione della
  deriva (peggiorava la nota giusta).
- **Due difetti trovati dai test vecchi** sul nucleo nuovo: le note veloci di un melisma facevano "suonare" l'osservatore come un vibrato, e dopo una
  scivolata rapida la nota arrivava 25 ms tardi. Corretti: nota giusta 0.986 → 0.991, arrivo sulla nota nuova p90 25 → 8–10 ms.
- **Formant**: vero solo in Live, dove fino alla 0.4.1 la manopola non aveva alcun effetto (0 cent misurati); i preset cambiano la
  qualità, e per questo "funzionava coi preset". Il filtro della 0.5.0 lo aveva già risolto; ora c'è un test per ogni qualità e motore, e le
  modalità non azzerano più la manopola.
- **Decisione**: la modalità Studio lasciava apposta tolleranza, sustain naturale e code. Nuova tabella; i glissati partono e atterrano netti, quelli
  lenti vanno da nota a nota. Il comportamento di prima è *Out Of Control*, identico bit per bit su 1656 render.
- **Rescue**: studio, simulatore (91 melodie vere stonate; 109 prima di togliere i doppioni), decodificatore bayesiano. Il primo modello imparava troppo piano: mancava la
  precisione del cantante fra le cose da imparare. La decisione presa nei primi 60 ms restava incollata: ora è provvisoria.
  Senza guida il limite è l'informazione; con la guida la quota sale al 96–97 % per tutti.
- **Interfaccia**: SIMPLE e ADVANCED. FIND KEY al posto di APPLY KEY e RESET.
- I quattro processi dei test usavano un ordine casuale diverso, quindi non si dividevano davvero i casi: ora l'ordine è fisso.
- **Il report di correzione rifatto alla fine** ha mostrato tre difetti del nucleo nuovo, tutti corretti con test:
  - Vibrato 50 % ne lasciava un quarto: il guadagno era applicato due volte (dalla miscela dei due percorsi e dall'espressione). A 100 % ne
    restava il 95 %: un vibrato fra due osservatori era ruotato alla velocità della griglia, non alla sua, e visto dall'osservatore un po'
    in ritardo e attenuato. Ora la velocità si misura dai fasori e ogni osservazione è divisa per la risposta del suo osservatore (forma
    chiusa); senza lookahead questa divisione peggiorava il Live ed è tolta.
  - Una nota tenuta a metà fra due semitoni con un'oscillazione lenta di 15 cent cambiava una volta al secondo (la 0.4.1 no, con Stabilizer
    50–100 %). Provati: fattore di permanenza sul prezzo del cambio (o fermava l'ondeggiamento o costava note giuste), più prova solo dove
    l'altezza è ambigua (non bastava). Tenuto: isteresi solo sulla nota tenuta e solo finché la voce resta dove la cantava (14–31 cent).
  - Il PSOLA leggeva la correzione all'istante di uscita del grano, fino a mezzo periodo e più lontano dal periodo che ricostruisce: dentro
    un vibrato erano 5–10 cent. Letta a metà del periodo, il residuo di un vibrato spento scende da 9.6 a 1.8 cent (0.4.1: 10.4).
- **Provato e scartato**: rendere più economico il cambio di nota quando la voce si è allontanata di 45–80 cent dalla nota tenuta. Gli
  attacchi legati lenti arrivavano prima (Standard, p90 8 → 2–5 ms), ma i cambi di nota sbagliati sul vibrato crescevano da 0.23 a 0.31–0.45
  al secondo: proprio il difetto segnalato. Resta il prezzo: su vocadito in Standard il 4.1 % delle note arriva alla sua altezza più di 50 ms
  dopo l'inizio della parte ferma, contro il 2.5 % della 0.4.1, mentre il tempo sulla nota giusta sale da 0.974 a 0.985.

## 2026-12-22 — 0.6.0: ogni prezzo della 0.5.0 ripagato o spiegato

- **Misurare prima di correggere.** Lo "scarto di trasposizione" del Live con i formanti (0.8–0.9 → 1.3–1.6 cent nella 0.5.0)
  era in buona parte del misuratore: un tracker d'altezza legge altezze diverse quando cambia l'inviluppo. Prova: un EQ fisso
  di ±12 dB sull'uscita di un ricampionatore puro, che non può spostare l'altezza, porta lo scarto da 0.76 a 1.23 cent. Nuovo
  misuratore a rapporti di armoniche (`run_transposition_meter.py`), che lo stesso EQ non sposta: il Live con i formanti paga
  0.2 cent contro i formanti che seguono l'altezza, lo Standard (PSOLA) 0.35–0.4. Su note ferme sintetiche l'errore è zero.
  Provati senza frutto: hop di 128 campioni, lisciatura di 30–120 ms (formanti meno precisi), filtro tenuto fermo finché
  l'inviluppo non cambia, compensazione della fase più forte o tolta (senza, l'hard tune Live passa da 0.80 a 0.91 cent).
- **Coda dopo un silenzio** (35 ms a −41…−66 dBFS): la separazione a 20 Hz lasciava passare la fondamentale a −40 dB e
  risuonava. Provati: separazione a 5 Hz (−70 dBFS per 30 ms a −500 cent), pareggio lento con separazione a 2 Hz sull'uscita
  (coda a −83 dBFS per centinaia di ms), tutto nel filtro con la continua esatta per progetto (pareggio solo in banda, somma
  dei tappi corretta con una Hann larga) e nessun pareggio lento in Live. Quest'ultimo chiudeva la coda, ma le misure finali
  hanno mostrato prezzi: il pareggio che cambia a ogni progetto solo in una banda ruota la fase delle armoniche e sul
  vibrato tenuto gli scatti crescevano (0.41 → 0.48 al secondo), i cambi di nota pure (0.38 → 0.45); senza pareggio lento lo
  scarto di livello nelle trasposizioni si allargava (+0.84 → +0.91 dB in su, +0.89 → +1.14 in giù). Isolati uno per uno con
  interruttori di prova (pareggio in banda o uniforme, correzione della continua, separazione, regola dei legati): con tutto
  come nella 0.5.0 le misure tornano identiche. Varianti provate per tenere la continua esatta senza separazione: pareggio
  lisciato a 40 ms (scatti a posto, livello peggio), pareggio uniforme (continua a ±15–20 %), fasi confrontate alla stessa
  frequenza (misto). **Tenuto**: il percorso audio della 0.5.0 (separazione, pareggio uniforme, pareggio lento) e in più,
  dopo 32 campioni di silenzio digitale, la parte sotto 20 Hz si spegne in 1 ms e riparte da ferma. Coda: zero 20 ms dopo
  il taglio; continua: 0.04998 / 0.05009 su 0.05.
- **CPU del filtro Live**: il conto dei cicli (QueryThreadCycleTime) diceva ~128 mila cicli per progetto e ~940 per campione.
  FFT reali, tappi in float con AVX2, exp vettoriali: circa −60 %. Progettare ogni 512 campioni costava formanti (scartato).
  La ricerca ristretta nell'analisi breve del Live costava precisione nell'hard tune (0.80 → 0.83 cent): tenuta solo
  l'accelerazione AVX2, che non cambia i risultati. La 0.5.0 dichiarava "quasi il doppio" con l'hard tune: era misurato con
  la macchina carica; a macchina libera era +1.3 %.
- **Legati lenti**: cambio di nota a metà prezzo quando la voce ha lasciato la nota tenuta e riposa altrove senza vibrato.
  La prima versione ("più di 45 cent dalla nota") faceva ondeggiare una nota tenuta a metà fra due semitoni: il test vecchio
  l'ha trovato. Una versione più stretta (entro 35 cent da un'altra nota) toglieva tutto il guadagno: su vocadito la nota
  nuova arriva spesso a 35–50 cent. "Ha lasciato la nota" = era entro 25 cent da essa nei 300 ms prima. Le misure finali
  sull'audio hanno poi mostrato che la regola segue anche chi scivola di 50 cent dentro una nota: in Standard e High i
  centri delle note peggiorano (vocadito 1.35 → 1.58 cent; con "lasciata in meno di 150 ms" ancora 1.40), nel Live il p90
  dei centri su VocalSet (34.8 → 36.2) e i cantanti stonati simulati (+0.01…0.03 cambi al secondo; pesarla con quanto il
  cantante appreso è stonato toglie metà del costo e metà del guadagno). **Tolta del tutto**: il tracciatore è quello
  della 0.5.0. Anche la media della correzione sul periodo nel PSOLA è stata tolta (hard tune meno esatto). Standard,
  High e Ultra danno così l'uscita della 0.5.0 bit per bit.
- **Vibrato 100 %** in media 3 cent più piccolo: ogni modo di tenerne di più costa precisione sulle note (filtro a tacca alla
  velocità del vibrato: +1.7 cent di vibrato, p90 dei centri +0.1–0.7 cent; centro lento: vibrato intero ma centri 8 volte
  meno precisi). Non cambiato.
- **Rescue Auto**: ogni parte di Rescue scalata da quanto il cantante si è dimostrato stonato. Chi è intonato torna sopra il
  96 %, ma all'inizio Rescue deve capire chi ha davanti e chi è sempre calante perde un punto: per questo è un interruttore,
  spento di default.
- **Sessioni vecchie**: il motore 0.4.1 è identico bit per bit al renderer della 0.4.1 su ogni caso provato, Contrast
  compreso (il filtro della 0.4.1 è conservato come `LegacyEnvelopeFilter`: quello nuovo differiva di −38 dB).
- **Host e pluginval.** pluginval 1.0.4 al livello 10 (senza i test d'interfaccia, per non aprire finestre): SUCCESS, 21 gruppi
  di test compreso il validatore VST3. Un host VST3 di ricerca (`zygote_tune_host`) fa passare file WAV nei plug-in come una
  DAW: il nostro VST3 dà uscite identiche bit per bit con blocchi da 32, 333, 512 e 4096 campioni. Lo stesso host ha permesso
  un confronto interno con tre correttori commerciali installati su questa macchina (i numeri non sono pubblicati); un plug-in
  si bloccava nella chiusura (anche `_Exit` esegue la chiusura delle DLL su Windows): l'host ora termina con `TerminateProcess`.

## 2026-12-22 — dopo la 0.6.0: dove gli altri correttori fanno meglio

Il confronto interno (stesso host, stesse registrazioni, stesso misuratore; risultati non pubblicati) dice tre cose.
- **Intonazione, velocità, hard tune**: ZYGOTE TUNE è davanti.
- **Cantante calante** (registrazione spostata di 70 cent, tonalità impostata): più tempo sulla nota intesa, ma più frame a
  due semitoni. Analisi: gli errori grossi sono quasi tutti −200 cent e cadono dove la voce è fra −80 e −120 cent dalla
  nota intesa (molti cantanti di vocadito sono già calanti di sé): a metà strada fra due note della scala a un tono di
  distanza, dove la nota intesa non si può sapere senza imparare il cantante. Con Rescue calano con il tempo (8.4 % nei
  primi 3 s, 3.4 % dopo 10 s). Misurare la distanza della voce fino alla nota permessa più vicina (non in semitoni) nel
  prezzo del cambio di nota toglie poco (Rescue: 5.2 → 4.4 %, nota intesa 0.620 → 0.629): da riprendere con il resto di
  Rescue (imparare più in fretta all'inizio).
- **CPU**: il fronte più lontano. Profilo dell'analizzatore d'altezza (il 70 % del Live, metà dello Standard): FFT dello
  spettro 49 %, FFT della correlazione 30 %, candidati, traliccio e multi-F0 21 %. Tutte FFT complesse su dati reali: ora
  FFT reali e moduli senza `hypot`, −40 % (6.6–6.8 → 4.1 % di un core a 48 kHz) con le stesse decisioni frame per frame.

## 2026-12-22 — 0.7.0: latenza minima, MIDI in uscita, accordature, armonie, CPU

- **Latenza minima** (Live): la latenza dichiarata è `d_min + T_tip/2` (media del ritardo, che va da `d_min` a
  `d_min + T` con le giunzioni al periodo) più i 31 campioni del limitatore true peak. Con LOW LATENCY la dissolvenza
  delle giunzioni scende a 0.5 ms (`d_min` 52 → 28 campioni a 48 kHz) e lo stadio d'uscita perde il lookahead (soft clip
  istantaneo sotto il ceiling): 3.5 → 2.4 ms. Su vocadito e sul vibrato di VocalSet ogni numero è quello del Live normale.
  Dichiarare il ritardo minimo invece della media avrebbe dato ancora meno, ma il secco e il corretto non sarebbero più
  allineati: scartato.
- **MIDI in uscita**: note-on e note-off della nota su cui la voce è intonata, al campione in cui si sente (latenza
  compresa), con la velocity del livello all'attacco. Il plug-in ora produce MIDI; il MIDI in ingresso non passa più.
- **Accordature**: invece di insegnare a tutta la logica delle note (tracciatore, Rescue, accordi, Studio) una griglia
  non temperata, l'asse dell'altezza viene deformato prima del pianificatore e raddrizzato dopo (4.1b). Con il
  temperamento equabile la deformazione non c'è: uscita identica bit per bit. File Scala a dodici note.
- **Armonie**: due voci con il loro motore (PSOLA, o Live con il suo filtro dei formanti), intervalli contati nei gradi
  della tonalità, nell'accordatura scelta. I motori sono grandi: sullo heap, allocati in `prepare()` (sullo stack lo
  strumento di snapshot dell'interfaccia andava in stack overflow).
- **CPU**: analizzatore d'altezza con FFT reali (−40 %, stesse decisioni frame per frame su 464 mila frame), FFT veloce
  per vocoder, HNM e multi-F0; le sessioni sul motore 0.4.1 tengono le trasformate di prima (identiche alla 0.4.1).
  Studiato e non fatto: spegnere il vocoder del modo Auto quando non serve (lavora nel 53 % dei frame: al più un punto di
  CPU, cambiando l'audio).

## 2026-12-23 — Reti neurali: prima la domanda, poi la rete

- **Dove serve una rete** si è misurato prima di farne una: non per l'altezza (98.3 % già giusto), non per il timbro (0–4 % su cantanti mai
  sentiti), non per l'audio trasposto (lì il margine c'è, 1.2–1.8 dB di timbro, ma il bersaglio è noto e basta un filtro). Serve a capire
  quale nota si voleva. La prima misura sull'audio diceva 0.5 dB: era fatta a ±0.5…12 *cent*, non semitoni, e avrebbe chiuso la
  questione con un numero falso.
- **La memoria delle frasi**: con le melodie generate il tetto teorico sui cantanti a 40–70 cent sale da 0.84 a 0.92 (0.7.0: 0.77); con quelle
  vere, misurate dopo (sotto), da 0.88 a 0.90. Prima versione sbagliata (ogni
  ripetizione come prova indipendente: intonati da 0.96 a 0.75); quella giusta è un filtro di Markov in cui le copie sono una sola ipotesi.
- **Provato e scartato**: far imparare le abitudini del cantante dalle note che la memoria suggerisce (si conferma da sola: intervalli
  stretti 0.89 → 0.80).
- **Rete come correzione** del filtro esatto, non da zero: a parità di minuti parte dal plug-in invece che dal nulla.
- **Tre errori trovati prima di spendere tempo di GPU**: piloti allenati su poche canzoni le imparavano a memoria; sequenze pulite
  mentre il plug-in vede note spezzate e scivolate; melodie generate che non cominciavano sulla tonica né ripetevano le note come quelle
  vere (con le melodie del banco la rete perdeva, con le nostre vinceva, a parità di cantanti).
- **C++**: `PhraseMemory`, `IntentNet`, `IntentDecoder` dietro `rescueMemory`, senza parametro. 36 render e 546 piani identici alla 0.7.0
  byte per byte. PyTorch e C++ concordano; la scorciatoia del filtro della 0.5.0 (stati sotto 10⁻⁴ saltati) li faceva divergere: resta
  com'era nel percorso di sempre, spenta in quello nuovo.
- **Melodie vere** (PDMX, 440 MB, scaricate con il permesso del proprietario): banca di 33 577 linee cantate, 22 805 melodie. Due sbagli presi
  subito: unire le edizioni per una sola formula in comune incatenava 3512 canzoni su 5333; togliere le canzoni degli esami solo per le note
  lasciava dentro «Amazing Grace» ornata e un «Inno alla gioia» semplificato.
- **Che cosa hanno corretto**: le canzoni vere si ripetono la metà di quelle generate, quindi la memoria delle frasi vale 1–4 punti e non 7–9.
  Il pilota, allenato solo su melodie generate, batte comunque Rescue con ogni cantante su 160 melodie vere mai viste.
- **Training non avviato**: aspetta l'ordine del proprietario.

## 2026-12-24 — Le due reti allenate, e che cosa si è visto dopo

- **Training** su ordine del proprietario, 20:11–20:42: 10 minuti la rete live, 15 la studio, 30.9 in tutto con calibrazione, controllo in C++ ed esami (previsti 31).
  Nessuna interruzione. Risultati e verdetto: [NEURAL_DESIGN.md](NEURAL_DESIGN.md), 7.3 e 8. Entrano tutte e due, la live solo in Rescue senza tonalità.
- **Le note sbagliate di oltre due semitoni** in più rispetto alla 0.7.0, l'ultimo peggioramento aperto, non le sceglieva il motore: domanda per domanda erano 2.3 % come
  nella 0.7.0, nel pianificatore 4.0 %. Una nota lontana presa nei primi istanti restava perché per lasciarla serviva una nota 8 volte più *probabile*; ora serve
  che costi abbastanza meno. Soglie scelte su 150 melodie di training, confermate sugli esami: pari alla 0.7.0 sulle registrazioni, meno sulle canzoni.
- **La rete studio peggiorava chi canta giusto** sulle canzoni disegnate (−1.2 punti): tutto nei frammenti sotto 0.1 s, che ora legge il filtro.
- **In modalità normale la rete live non serve** (canzoni −0.4 e −0.8 punti): decide il filtro da solo.
- **Con le reti vere il confronto fra laboratorio e C++ è tornato a mostrare differenze** (21 tratti su 56 849). Otto erano il suono impossibile messo apposta nella prova,
  per cui la lettura della ripresa inventava una nota; le altre sono pareggi, una dentro la rete: due «ultime note» a 0.2253 e 0.2250.

## 2026-12-25 — La base ascoltata, persone vere, CPU

Fatto, con i numeri in [NEURAL_DESIGN](NEURAL_DESIGN.md) 3.1 e 7.2 e in [MATHEMATICAL_MODEL](MATHEMATICAL_MODEL.md) 4.3 e 4.4:

- **La base nel side-chain**: note, accordi, tonalità, accordatura. Senza tonalità impostata la nota giusta passa dal 55 all'80 % del tempo (cantanti simulati, basi sintetiche).
- **Persone vere come esame** (39, due canzoni intere). Ha trovato una regressione che nessun esame simulato mostrava: con la tonalità impostata il filtro esatto era sotto la 0.7.0,
  perché il riferimento di chi canta scivola. Ora cammina, e la tonalità trovata si tiene: +3 punti con la tonalità, +4 senza.
- **Cantante, tonalità e base ricordati** fra una riproduzione e l'altra e, quando il plug-in lo scriverà, nella sessione.
- **CPU.** Un minuto di canto stereo a 48 kHz, cicli del processo, 0.7.0 → ora: Standard 22.8 → 16.1 miliardi (−29 %, con il suono nuovo, che lavora di più; −35 % quando rifà
  quello della 0.7.0), Live 11.1 → 9.7. Vengono da: passaggi delle FFT, separazione degli spettri reali e cicli dell'analisi in istruzioni vettoriali, **con le stesse operazioni nello stesso
  ordine**, quindi gli stessi bit; ricerca nel tempo che riparte da dov'era (era una ricerca binaria sette volte a campione); ricerca delle note multiple che lascia un candidato quando non
  può più vincere. Solo nel suono nuovo, uguale a meno di arrotondamenti: finestra dei grani per ricorrenza, ritardo fra i canali con la somma veloce. Le sessioni 0.5.0–0.7.0 restano
  identiche byte per byte (36 rese, 546 piani).

Provato e **non tenuto**:

- **Separare il gesto dall'errore con un filtro di Kalman** (centro che cambia piano + gesto che si spegne in 50–200 ms, tre costanti pesate dalla verosimiglianza, 20 ms di anticipo). Misura:
  distanza media della correzione, nei primi 0.4 s di ogni nota, da quella che farebbe a mano chi conosce tutta la nota (spostarla in blocco). 700 note di cantanti intonati: 15.0 cent
  contro 15.2 di Retune 200 ms; 700 di persone comuni: 13.5–15.7 contro 13.8 di Retune 100 ms. Sulle curve sintetiche teneva il 98 % del gesto; sulle voci vere fa quello che fa già Retune
  Speed. Con più anticipo (High, Ultra) 0.5–1 cent in meno. Un gesto e una nota stonata, nei primi 100 ms, sono la stessa curva.
- **Il tracciatore che chiede meno prove per le note che la canzone si aspetta** (legati lenti). Note in ritardo di oltre 50 ms: persone vere 3.70 → 3.53 %, voci intonate 1.30 → 1.59 %; senza
  tonalità 5.84 → 6.17 %. Cambi sbagliati 0.250 → 0.240 al secondo. Non vale una regola in più. I legati lenti restano come sono: 1.3 % delle note di chi canta bene, 3.7 % delle persone comuni.
- **Tenere spento il motore spettrale** finché non serve (serve il 24 % del tempo): il piano lo sa quando il suono sta già uscendo, e rimetterlo in moto costerebbe 0.7–1.5 ms in un colpo solo.

Errore di metodo trovato: le prove divise in parti da eseguire insieme, senza un ordine fisso, non sono disgiunte, e qualcuna può restare fuori. Dal pomeriggio del 25 si dividono con
`--order decl`; rifatte tutte: 188 su 188.

## 2026-12-25, seconda parte — Nel plug-in, e un cantante che scivola

**Nel plug-in.** Tre interruttori nuovi (97 parametri), nella pagina SONG: Smart Notes, Listen To Track, Follow Track Tuning. Accesi nelle istanze nuove, spenti nelle sessioni salvate prima, che
restano identiche; nessun preset li tocca. Cantante, tonalità e base conosciuti si salvano nella sessione.

**READ TAKE** (Studio): un pulsante rilegge tutta la ripresa dai due lati. Le note le taglia lo stesso pianificatore che lavora dal vivo: con il taglio che lo Studio usava prima si perdevano 2–2.5 punti
con chi stona, perché due note legate finivano in una sola. Una nota che ne conteneva due si divide solo dove cambia il significato (pezzi di almeno 60 ms).

**FIND KEY** chiede al motore che legge la canzone. Il vecchio rilevatore, sulle 78 registrazioni vere, dopo 12 secondi era giusto a meno di un semitono nel 74 e nel 54 % dei casi (e sbagliato nel 26 e nel
46 %: rispondeva sempre). Adesso risponde quando ne è sicuro, in circa 30 secondi: giusto nell'87 e nel 74 %, sbagliato nell'8 e nel 13 %. Con cantanti allenati 100 % dopo 11 secondi (78 % prima).

**Un solo modello per chi scivola** (senza tonalità impostata; [MATHEMATICAL_MODEL](MATHEMATICAL_MODEL.md) 4.2). Le persone vere si spostano anche di 2–4 semitoni in una canzone, e il motore a un certo punto
cambiava nome a tutte le note. Le regole aggiunte una alla volta (nomi tenuti, tonalità tenuta) sono state sostituite da una sola ipotesi: la tonalità ha un nome, e il riferimento di chi canta cammina
rispetto a essa. Tempo sulla nota giusta, persone vere: dal vivo 84.5 → 86.2, riprese intere 88.6 → 92.3; la seconda volta che si canta la canzone 90.4 dal vivo.

**Il rovescio, trovato prima dell'uscita**: una canzone che cambia davvero tonalità sembrava un cantante che cresce. Un cantante intonato, nell'ultimo ritornello alzato di un semitono, scendeva a 57 % (la nota più
vicina: 85). Ora anche la canzone può cambiare tonalità mentre la voce resta dov'è, e chi canta preciso cammina più piano: 80 in Rescue, 84.7 in modalità normale. Costa a chi scivola: persone vere 84.3 dal
vivo e 90.9 nelle riprese, invece di 86.2 e 92.3. Fra le due cose vince la seconda: chi è intonato non deve mai trovarsi peggio che senza plug-in. Chi è molto calante dopo un cambio di un semitono, senza
base, resta mal seguito (circa 50 %): dal solo canto le due spiegazioni sono la stessa curva.

**La base che cambia tonalità**: riconosciuta in circa 5 secondi confrontando gli ultimi 3, 5 e 10 con tutto quello che c'era prima, spostato di ogni semitono. Rescue, base alzata di un semitono: intonati
66 → 87, calanti 42 → 76, dilettanti 39 → 69; cambi inventati 0–0.02 a canzone. Quando si riparte dall'inizio torna la prima tonalità.

**CPU**: il conto nuovo costava 0.68 ms a fine nota; ora 0.37, perché dentro la finestra seguita ogni scarto ha un solo nome possibile (un giro di conti invece di sette, stessi numeri). I formanti si misurano solo
mentre si guarda la loro pagina.

**Filtro e rete insieme.** Le reti del 24 dicembre, sopra il conto nuovo, **peggiorano** le persone vere quando non c'è tonalità (85.8 → 85.1 dal vivo, 92.9 → 92.0 nelle riprese): vanno riallenate. E la risposta
diventa una miscela: quanto più il filtro è sicuro che chi canta è intonato, tanto meno conta la rete (peso della rete 1 − √p). Chi è preciso resta dov'era, gli altri tengono il guadagno, e la rete impara già
dentro la miscela: pilota di 6 minuti, persone vere 84.3 → 85.2 dal vivo, canzoni 72.6 → 73.5 (imparando fuori dalla miscela: 84.6 e 73.6).

Provato e **non tenuto**:

- **Quando cambia il cantante, tenere il punto in cui cantava** e rinnovare solo le abitudini: persone vere con la tonalità +0.2, canzoni −0.1. Una regola in più per niente.
- **Contare, per il nome delle note, quanto è strano essere così lontani dalla tonalità**, anche in Rescue: in modalità normale serve (chi non ha detto nulla è probabilmente intonato), in Rescue ribattezza
  chi canta a metà fra due note. Lì vale zero.
- **Cambi di tonalità più rari** (metà): persone vere +0.8, ma con un cambio vero gli intonati perdono 5–10 punti.

Errori trovati lavorando:

- L'accordatura della base veniva creduta subito dopo la riapertura della sessione (4 cent fuori): ora dopo un secondo di musica.
- Il pulsante READ TAKE esisteva ma non si vedeva: la prova non lo cercava, l'immagine sì. Ora la prova lo cerca per nome.
- Un'allocazione di memoria nel filo dell'audio (il cantante salvato) e uno stack troppo grande (i blocchi della base): trovati dalle prove, corretti.
- Il passo del cantante preciso era più piccolo della griglia, cioè fermo: ora la probabilità si divide fra le caselle vicine e il passo medio è quello voluto.
- La misura «tonalità impostata, dal vivo 94.2» scritta la mattina è di un esame precedente: rifatta, 93.9 (e 96.6 nelle riprese). Il motore con la tonalità non è cambiato.

**Il picco, trovato prima dell'uscita.** La media era buona (3.4 % di un core), ma nessuno aveva guardato il blocco più lungo. Senza tonalità, che è come il plug-in si apre, il lavoro di fine nota cadeva
tutto in un blocco: 0.80 ms, 1.04 con la rete, 1.06 con la base, contro 0.30 della 0.7.0. Con un buffer da 32 campioni un blocco dura 0.67 ms: l'audio avrebbe scattato quattro volte al secondo. Due rimedi:

- **meno lavoro, stessi numeri**: gli stati disposti in modo che un passo tocchi la memoria una volta sola, somme vettoriali più larghe, i cantanti e le tonalità con probabilità sotto 10⁻⁷ lasciati fuori quando
  si giudica una nota; nella rete l'attenzione su tutti i posti insieme. Filtro 0.55 → 0.26 ms, rete 0.29 → 0.16, lettura di una ripresa due volte più veloce. Differenza dal laboratorio: come prima;
- **a rate** fra un frame e l'altro ([ARCHITECTURE](ARCHITECTURE.md) 8). Blocco più lungo: 0.26 ms, 0.27 con la rete, 0.37 con la base.

Le risposte arrivano 2.5–5 ms dopo. Provati tre modi di riempire l'attesa in Rescue: una risposta provvisoria (stessa precisione, ma fino al 60 % di cambi in più), provvisoria solo se nettissima (15–30 % in
più), tenere la nota di prima (cambi come prima, precisione media −0.15 punti con la rete, 0 senza). Si tiene la nota di prima. Nota giusta e cambi sulle canzoni intere: [NEURAL_DESIGN](NEURAL_DESIGN.md) 7.

Errore preso dal confronto con il laboratorio: un valore nuovo chiamato `kWalk` nascondeva la costante `kWalk`, e il riferimento di chi canta camminava trenta volte troppo.

## 2026-12-25, sera — Il training ufficiale, il timbro in Live, un misuratore che non si lascia ingannare

- **Training ufficiale**, su ordine del proprietario: 22.8 minuti di training, 31.6 in tutto, ogni controllo superato. Le reti nuove da sole sono alla pari con quelle provvisorie; la media dei pesi fra le due è un po'
  meglio, e nel plug-in c'è quella ([NEURAL_DESIGN](NEURAL_DESIGN.md) 6 e 7.3). Più training non serve: il limite è il simulatore.
- **Timbro in Live** (sì del proprietario): i formanti tornano al loro posto già con le correzioni da 20 a 50 cent, non più da 40 a 100. Le sessioni della 0.7.0 tengono le soglie di allora.
- **Quei salti d'ottava dicevano una cosa vera.** Il misuratore sbagliava, ma perché il filtro alzava di 2.5 dB la terza armonica di un basso, 45 dB sopra la quarta: la differenza fra i due inviluppi salta entro 30 Hz e un
  filtro così corto non la segue. Nelle piccole correzioni il guadagno ora si calcola sulle armoniche che escono, con una curva tonda in cima ([MATHEMATICAL_MODEL](MATHEMATICAL_MODEL.md) 8.4). Il Live è diventato più
  pulito della 0.7.0 (163 registrazioni) e il prezzo in precisione è sceso da 0.03 a 0.01 cent. Nelle trasposizioni larghe era peggio, e lì resta il calcolo di sempre: da 150 cent in su ogni numero è quello della 0.7.0.
- **Un controllo che ha trovato altro.** Il banco del vibrato contava più scatti nel Live nuovo (0.36 → 0.68 al secondo). In parte erano salti d'ottava del misuratore su un basso (vedi sopra); il resto una nota al limite,
  decisa in un altro modo perché il ritardo del motore cambia di poco e con lui l'istante in cui si legge l'altezza. Su 322 registrazioni note e salti sono gli stessi. Per distinguere: `run_period_meter.py`.
- Quello strumento ha mostrato che **il motore voce della 0.8.0 era un po' meno periodico della 0.7.0**: i guadagni ballavano da un disegno all'altro. Lisciati su 12 ms invece di 3, stesso timbro entro 0.03 dB e circa metà
  della differenza sparita (e sui 126 brani del controllo finale non se ne vede più: 1.33 → 1.32 % con vibrato, 1.03 → 1.05 senza, 1.22 → 1.26 su vocadito).
- **Provato e non tenuto**: la stessa lisciatura nel Live (meno scatti, ma 0.05–0.15 dB di timbro in meno da 100 cent in su); soglie 0/50, 10/50, 10/70 e 20/70 (tutte entro 0.05 dB); il guadagno sulle armoniche anche nelle
  trasposizioni (−300 cent: fotogrammi irregolari 7.3 → 8.2 %); l'inviluppo a segmenti fra le armoniche (a +50 cent 3 dB di squilibrio dove la terza sovrasta la quarta, contro 1).
- **Errori trovati**: nella tabella del timbro il numero a −1200 cent era sbagliato (1.31 scritto, 1.65 vero, 1.63 ora); «fino a un tono» valeva solo fino a un semitono; tre prove e lo strumento della CPU tenevano il motore
  (870 kB) sullo stack da 1 MB, e una non ci stava più. Il motore per sé usa poco stack: 12 kB per prepararsi, 26 per lavorare, e ora c'è una prova che lo controlla.
