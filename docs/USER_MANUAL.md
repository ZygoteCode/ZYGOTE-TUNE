# ZYGOTE TUNE — Manuale d'uso

## Avvio rapido
1. Inserisci ZYGOTE TUNE sulla traccia vocale (mono o stereo).
2. Scegli **Voice** in base all'estensione del cantante (riduce latenza ed errori d'ottava) e
   **Quality** (Live per registrare, Standard/High in mix).
3. Imposta **Key** e **Scale**, oppure lascia cantare qualche frase: il pannello **AUTO KEY** mostra
   la tonalità più probabile con le alternative; **APPLY KEY** si attiva solo quando la stima è
   affidabile (probabilità ≥ 60 %, margine ≥ 15 % sulle tonalità non imparentate, ≥ 16 note).
4. Scegli una **modalità** o un preset e regola **Retune**.

## Modalità (impostazioni consigliate applicate con un clic; Ctrl+clic cambia solo l'etichetta)
| Modalità | Definizione tecnica |
|---|---|
| Natural | Retune 60 ms Smooth, Strength 80 %, Flex 15 cent, vibrato e micro-variazioni intatti, Natural Sustain 60 %, Humanize 30 %, Quality High |
| Studio | Retune 25 ms Smooth, Strength 100 %, Flex 5 cent, Pitch Sustain 30 %, Quality High |
| Live | Retune 20 ms, Stabilizer 40 %, Quality Live (≈ 3 ms) |
| Modern | Retune 10 ms, transizioni Quantize, vibrato 60 %, micro 50 %, Natural Sustain 50 %, Pitch Sustain 50 % |
| Classic | Retune 5 ms Exponential, transizioni Quantize, vibrato e micro 30 % |
| Hard Tune | Retune 0, Quantize, vibrato e micro 0, Pitch Sustain 100 %, Stabilizer 70 % |
| Robot | come Hard Tune con Stabilizer 90 % |
| Electronic | Retune 0, transizioni Steps 60 ms, vibrato artificiale quadro 35 cent, formanti +200 cent |
| Natural Vibrato | Retune 30 ms, vibrato 100 %, Natural Sustain 100 %, Pitch Sustain 50 % (centro bloccato, vibrato vivo) |
| Manual | tutto neutro: nessuna intelligenza di durata, Stabilizer 0 |

## Controlli principali
- **Retune** (−200…+1000 ms): positivo = tempo per arrivare al 90 % della nota; 0 = istantaneo;
  negativo = anticipazione (la correzione arriva esattamente all'attacco della nota successiva;
  limite: Standard −20, High −100, Ultra −200 ms, Live nessuno). Trascina con Shift per la
  regolazione fine, con Ctrl+Shift per la super-fine; doppio clic azzera; il valore si può digitare.
- **Retune Curve**: Exponential, Smooth (nessuno scatto iniziale), Linear (tempo esatto).
- **Strength**: percentuale dell'errore rimosso. **Flex Tune**: zona in cent lasciata intatta attorno
  al target (con **Flex Knee** per il bordo morbido).
- **Stabilizer**: isteresi e persistenza prima di cambiare nota; elimina il "flutter" tra due note.
- **Transition** + stile: Natural (mantiene i glissandi), Quantize (gradino), Glide, Steps.
- **Vibrato** e **Micro** (−100…200 %): quanto del vibrato e delle micro-variazioni originali
  resta, indipendentemente dal Retune. 0 % appiattisce, valori negativi invertono, > 100 % esagera.
- **Humanize**: correzione progressivamente più morbida sulle note lunghe e micro-variazione
  naturale riproducibile dove è stata tolta.
- **Nat. Sustain**: riporta vibrato e micro-variazioni sulle note sostenute.
- **Pitch Sustain**: blocca il centro delle note sostenute sul target (meno deriva) senza toccare
  il vibrato. Natural Sustain e Pitch Sustain sono indipendenti.
- **Formant**: spostamento dei formanti in cent, indipendente dal pitch.

## Pannelli avanzati
- **EXPRESSION**: Micro, Short Notes (correzione più rapida di attacchi e note brevi), Sustain
  Threshold, Release (preserva le cadute di fine nota), Confidence Gate, Flex Knee.
- **VIBRATO SYNTH**: vibrato artificiale (Depth, Rate, Delay, Attack, Variation riproducibile, forma).
- **FORMANT & OUTPUT**: Preserve (100 % = formanti fermi quando il pitch si muove), Transpose, Fine,
  riferimento A4, Input, Output, Mix (allineato in latenza).

## Tastiera e scale
La tastiera mostra le note consentite (scala sulla tonalità), la nota cantata (contorno blu), il
target (barra verde) e le note MIDI tenute (punto). Un clic su un tasto passa alla scala **Custom**
partendo dalla scala corrente.

## MIDI
**MIDI Mode**: Target (nota tenuta più vicina, qualsiasi ottava), Target (Octave) (nota tenuta
esatta), Scale (le note tenute definiscono la scala). Invia la traccia MIDI al plugin dal tuo host.

## Display e analisi
Display: curva originale (grigio), corretta (blu), target e banda Flex (verde), righe della scala;
rotella del mouse = zoom verticale. Pannello: nota target, deviazione in cent, confidenza, voicing,
fase della nota e durata, vibrato (frequenza ed estensione), correzione applicata, latenza.

## Scorciatoie e interfaccia
Tab/Shift+Tab tra i controlli, frecce per regolare, Ctrl+Z / Ctrl+Y annulla e ripeti, finestra
ridimensionabile (interfaccia vettoriale scalata), tooltip su ogni controllo.

## Motore di risintesi (scheda FORMANT & OUTPUT)
- **Auto (Hybrid)** (default): PSOLA sulla voce pulita, vocoder di fase sui passaggi con respiro, rumore,
  rientri o più voci, con dissolvenza frame per frame. Nessuna latenza in più in Standard con Wide.
- **Voice (PSOLA)**: solo il motore a periodi (il più leggero).
- **Spectral (PV)**: solo il vocoder di fase (prese rumorose o con rientri).
- **HNM (Harmonic+Noise)**: sposta solo le armoniche, respiro e consonanti restano identici; ~10 ms di latenza
  in più in Standard e più CPU.
- In qualità Live si usa sempre il motore a bassa latenza. Cambiare motore ri-prepara il motore audio.

## Formanti: Contrast e Freeze (scheda FORMANT & OUTPUT, v0.2.0)
- **Contrast** (−100…+100 %): valori negativi appiattiscono i picchi formantici (suono più neutro, al limite
  sussurrato/robotico), positivi li accentuano (voce più presente e articolata).
- **FREEZE**: blocca il timbro della prossima vocale stabile; la melodia continua a muoversi con quel timbro.
  Spegni e riaccendi per catturarne un'altra.
- Dalla 0.4.0 funzionano con **tutti** i motori di qualità Standard/High/Ultra: il motore spettrale li applica
  nativamente, Voice (PSOLA) e HNM tramite un filtro d'inviluppo allineato all'audio (nessuna latenza in più).
  In Auto il motore PSOLA resta attivo sulla voce pulita.
- Dalla 0.5.0 funzionano anche in qualità **Live**, insieme a Formant e Preserve, senza latenza in più: i formanti
  restano al loro posto anche trasponendo. Sotto i 40 cent di correzione il filtro resta spento (lo spostamento
  dei formanti non si sentirebbe) e la correzione è una pura linea di ritardo.

## Limitatore di sicurezza (scheda FORMANT & OUTPUT, v0.3.0)
- **LIMITER** (attivo di default) e **Ceiling** (−12…0 dB, default −0.3 dB): dalla 0.4.0 è un limitatore
  **true peak** (picchi tra i campioni stimati con sovracampionamento 4×) con lookahead: attacco a rampa morbida,
  rilascio 50 ms, guadagno comune ai canali. Costa 31 campioni di latenza fissa (0.65 ms a 48 kHz), sempre inclusi
  nella latenza riportata all'host. Sotto il ceiling l'uscita è identica bit per bit. Riduzione nel pannello analisi.

## Schede HUMANIZE e MIDI & CHORDS
- **HUMANIZE**: quote della manopola Humanize — Naturalness (note lunghe più morbide e libere fino a 12 cent),
  Expressiveness (mantiene gli scoop d'attacco), Pitch Variation (micro-variazione naturale solo dove manca),
  Transition Humanize (overshoot naturale sulle transizioni artificiali); isteresi e persistenza del Note
  Stabilizer al 100 %.
- **EXPRESSION**: anche Dynamic Flex, Long Notes (correzione più lenta delle note lunghe) e Duration Sensitivity.
- **VIBRATO SYNTH**: Release (sfuma prima della fine nota), Nat. Rate (velocità del vibrato del cantante, con la
  sua profondità) e Sync al tempo dell'host (1/1 … 1/16T).
- **MIDI & CHORDS**: Chord Mode (Off, MIDI = le note tenute sono l'accordo con MIDI Mode Off, Manual = radice e
  tipo scelti), Chord Gravity, canale MIDI (Omni = tutti), VELOCITY (la velocity scala la forza nelle modalità
  Target). Clic destro su un tasto della tastiera: nota bersaglio virtuale. **HOLD** congela la nota bersaglio.

## Voce: calibrazione (scheda VOICE)
Premi CALIBRATE e canta ~8 secondi nella tua estensione abituale: range (5–95 %), altezza tipica, intonazione
mediana, vibrato, brillantezza e formanti medi. APPLY RANGE imposta Voice = Custom (Calibrated) con l'intervallo
di ricerca suggerito (meno latenza, meno errori d'ottava). SAVE/LOAD PROFILE salva e richiama profili JSON in
Documenti/ZYGOTE TUNE/Voices. Il range calibrato non viene salvato nei preset.

## Pitch Editing Studio (pulsante STUDIO)
1. Premi **CAPTURE** e avvia l'host: l'altezza della traccia viene registrata sulla timeline dell'host (una
   nuova cattura dello stesso tratto lo sostituisce). Le note vengono segmentate mentre canti.
2. **SELECT**: clic, Shift-clic o riquadro per selezionare; trascina in verticale per cambiare il target
   (semitoni; Alt = cent liberi); doppio clic = torna al motore in tempo reale; clic destro = menu (quantizza,
   reset, bypass, split, merge, vibrato, transizione, drift, onset).
3. **DRAW**: disegna una curva di pitch (l'uscita la segue esattamente); Alt-trascina cancella le curve.
   **SPLIT**: clic su una nota per dividerla.
4. Inspector a destra: Strength (quantizzazione selettiva), Drift corr., Vibrato, Transition (Global o ms),
   Onset keep (Global o %), Bypass, QUANTIZE con quantità e velocità, SPLIT AT PLAYHEAD, MERGE.
5. **EDITS ON** confronta con e senza modifiche; **FOLLOW** segue il playhead; Ctrl+Z / Ctrl+Y annullano e
   ripetono le modifiche dello Studio; Q quantizza, B bypass, Canc reset, frecce ±1 semitono (Shift ±10 cent).
6. La striscia in alto mostra le tonalità rilevate lungo la timeline. Le modifiche sono salvate nel progetto
   dell'host. Le note non modificate restano corrette dal motore in tempo reale. Niente ARA2.

## Accordi e cori (v0.4.0)
- Accordi (bicordi, triadi, settime, anche cantati da più voci): riconosciuti da un'analisi multi-F0 e lasciati
  intatti ("chord … not corrected" nel pannello). Le code di riverbero e i legati di una voce solista non vengono
  scambiati per accordi.
- Cori all'unisono e voci raddoppiate: riconosciuti come "ensemble" e corretti con il motore spettrale (in Auto),
  che sposta coerentemente tutte le voci.
- Anche gli accordi di toni puri (sintetizzatori a onda sinusoidale, fischi) sono riconosciuti, comprese le terze
  temperate che non suggeriscono alcuna fondamentale comune.
- Un coro stonato che canta un accordo viene riconosciuto solo su parte dei frame.

## Analisi
Il pannello mostra anche la fonazione (modale, breathy, testa/falsetto, fry con H1–H2 e HNR: il fry non viene
mai corretto), melisma e HOLD, asimmetria del vibrato, deriva e stabilità della nota. Note sopra l'intervallo
di ricerca e bicordi (terze, seste) vengono lasciati intatti.

## Limiti noti
- Materiale monofonico: accordi riconosciuti e lasciati intatti, cori all'unisono corretti come ensemble; un coro
  stonato su un accordo è riconosciuto solo in parte.
- Motore Live: la prima correzione di ogni attacco arriva con il ritardo d'analisi (circa un periodo della nota più
  grave dell'intervallo); usa Standard o superiore per le funzioni che richiedono lookahead.
- Immagine stereo: in qualità Live un ritardo tra i canali scala con lo shift (ricampionamento); nei motori
  Standard il ritardo e la differenza di livello sono conservati (corretto in 0.2.0).
- Nessun test d'ascolto, nessun test in DAW automatizzato, niente ARA2 e build macOS.
