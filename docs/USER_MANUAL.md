# ZYGOTE TUNE — Manuale d'uso

## Avvio rapido
1. Inserisci ZYGOTE TUNE sulla traccia vocale (mono o stereo).
2. Scegli **Quality**: Live per cantarci dentro (≈ 3 ms), High per il mix.
3. Di' in che tonalità è la canzone. Tre modi, dal più sicuro: imposta **Key** e **Scale** a mano; manda la **base** all'ingresso
   side-chain del plugin (la tonalità, gli accordi e l'accordatura li sente da solo, non c'è altro da impostare); oppure premi **FIND
   KEY** e lascia suonare la voce una mezza strofa. È il passo che conta di più: con la scala giusta una nota cantata a metà strada
   non finisce mai su una nota sbagliata. Se non fai niente, **SMART NOTES** cerca la tonalità mentre ascolta.
4. Scegli come deve suonare (NATURAL, STUDIO, MODERN…) e, se serve, regola **Retune** e **Strength**.

## Due viste: SIMPLE e ADVANCED
**SIMPLE** mostra solo quello che serve per una ripresa, con una frase sotto ogni controllo: sei modi di suonare, la
tonalità, cinque manopole (Retune, Strength, Vibrato, Formant, Humanize), l'interruttore del vibrato, **RESCUE** e **OUT OF
CONTROL**. **ADVANCED** ha gli stessi comandi al loro posto e in più l'analisi, l'editor delle note (**EDIT NOTES**) e una
scheda per ogni domanda:

| Scheda | Risponde a |
|---|---|
| CORRECTION | Quanta tolleranza, quanta prova per cambiare nota, quanto in fretta sulle note brevi e lunghe |
| VIBRATO | Che cosa fare del vibrato del cantante, e che vibrato aggiungere |
| RESCUE | Come aiutare chi è molto stonato |
| SONG | Quale nota era intesa: la canzone intera, la base, che cosa si sa di chi canta |
| NATURALNESS | Che cosa resta di umano: tremolio, code, note tenute, di che cosa è fatto Humanize |
| FORMANT | Il timbro: preservazione, contrasto, freeze, monitor |
| MIDI & CHORDS | Note bersaglio dalla tastiera, accordi |
| HARMONY | Voci di armonia |
| OUTPUT | Trasposizione, livelli, limitatore, motore |
| VOICE RANGE | Dove cercare l'altezza, calibrazione della voce |

La riga in basso spiega il controllo sotto il mouse. La vista scelta viene ricordata.

## Modalità (impostazioni consigliate applicate con un clic; Ctrl+clic cambia solo la strategia)
| Modalità | Definizione tecnica |
|---|---|
| Natural | Retune 50 ms Smooth, Strength 85 %, Flex 10 cent, vibrato e micro-variazioni intatti, Natural Sustain 40 %, Humanize 20 %, Release 50 %, Quality High |
| Studio | Retune 15 ms Smooth, Strength 100 %, nessuna tolleranza: ogni nota arriva sulla sua altezza. Micro 80 %, Pitch Sustain 30 %, Quality High |
| Live | Retune 15 ms, Strength 100 %, Quality Live (≈ 3 ms) |
| Modern | Retune 8 ms, transizioni Quantize, vibrato 60 %, micro 50 %, Pitch Sustain 50 % |
| Classic | Retune 5 ms Exponential, transizioni Quantize, vibrato e micro 30 % |
| Hard Tune | Retune 0, Quantize, vibrato e micro 0, Pitch Sustain 100 %, Stabilizer 70 % |
| Robot | come Hard Tune con Stabilizer 90 % |
| Electronic | Retune 0, transizioni Steps 60 ms, vibrato artificiale quadro 35 cent |
| Natural Vibrato | Retune 20 ms, vibrato 100 %, Natural Sustain 100 %, Pitch Sustain 50 % (centro bloccato, vibrato vivo) |
| Manual | tutto neutro: nessuna intelligenza di durata, Stabilizer 0 |

Una modalità decide *come* correggere: non tocca mai Formant, l'interruttore del vibrato, Rescue e Out Of Control.

## Controlli principali
- **Retune** (−200…+1000 ms): positivo = tempo per arrivare al 90 % della nota; 0 = istantaneo;
  negativo = anticipazione (la correzione arriva esattamente all'attacco della nota successiva;
  limite: Standard −20, High −100, Ultra −200 ms, Live nessuno). Trascina con Shift per la
  regolazione fine, con Ctrl+Shift per la super-fine; doppio clic azzera; il valore si può digitare.
- **Strength**: percentuale dell'errore rimosso. 100 % = sulla nota.
- **Vibrato** (0…200 %) e **VIBRATO ON/OFF**: quanto del vibrato del cantante resta, qualunque sia il Retune. 100 % come cantato,
  200 % il doppio, 0 % nessuno. Da 0 in giù è spento. Con l'interruttore su OFF non c'è alcun vibrato, né del cantante né
  aggiunto, su nessuna nota, per quanto acuta o larga; nessun'altra manopola lo riporta.
- **Formant**: colore della voce in cent, indipendente dall'altezza. Dalla 0.5.0 funziona in ogni qualità, Live compresa.
- **Humanize**: allenta il risultato (note lunghe più morbide, scoop mantenuti, micro-variazione riproducibile). Le sue parti
  sono nella scheda NATURALNESS.
- **HOLD NOTE** (ADVANCED): congela la nota bersaglio.

## Che cosa corregge e che cosa lascia
ZYGOTE TUNE segue le **note**, non l'altezza istante per istante. Note calanti o crescenti, attacchi dal basso, scivolamenti
che tornano indietro, note strascicate: tutto finisce sulla nota giusta. Restano il vibrato (nella misura scelta), il
tremolio fine (**Micro**) e i passaggi veri fra due note: con stile di transizione *Natural* un glissato rapido resta un
glissato, ma parte e atterra netto; uno scivolamento lento passa da nota a nota.

## RESCUE: per chi è molto stonato
Un correttore normale manda ogni nota alla **più vicina**; chi stona di più di un quarto di tono finisce spesso su quella
sbagliata. Rescue cerca la nota **intesa**: impara mentre canti se sei sempre calante o crescente, se stringi gli intervalli e
quanto sbagli, e legge ogni sillaba attraverso queste abitudini e la tonalità del brano.
1. Imposta Key e Scale, o manda la base al side-chain. Senza né l'una né l'altra SMART NOTES (scheda SONG) trova la tonalità da sé, ma
   nelle prime frasi sbaglia di più.
2. Accendi **RESCUE** e regola **Amount**: basso = si fida della voce, alto = si fida della tonalità.
3. Fai suonare la traccia una volta: le abitudini del cantante restano in memoria anche dopo lo stop. **FORGET SINGER**
   (scheda RESCUE) le cancella quando entra un'altra voce.

- **Syllable Hold**: una sillaba, una nota, per quanto la voce vaghi. **Learn**: quanto contano le abitudini imparate.
- **AUTO** (Rescue Auto, dalla 0.6.0): Rescue aspetta finché il cantante si dimostra intonato (entro una ventina di cent,
  intervalli giusti) e interviene appena non lo è. Serve quando non sai ancora chi canta: chi è intonato resta sulle sue
  note quasi come senza Rescue, chi stona riceve Rescue quasi per intero.
- **Il cantante, a parole**: anche con Rescue spento la scheda dice quanto chi canta è calante o crescente, quanto stringe
  gli intervalli e quanto sbaglia una nota in media. È una misura utile per chi studia canto.
- **FOLLOW GUIDE**: quando la voce da sola non basta. Canta o suona la melodia una volta su un'altra traccia (una voce, un
  piano, un synth, una nota per volta) e mandala all'ingresso *Guide* (side-chain) del plugin: chi canta segue quella melodia,
  nella propria ottava. La guida non si sente. In FL Studio: instrada la traccia guida verso quella della voce come
  side-chain, poi nella finestra del plugin (ingranaggio → Processing) assegna il secondo ingresso.

Che cosa aspettarsi (91 melodie vere stonate apposta, quota di tempo sulla nota intesa, Standard): sempre calante 72 % → 86 %; scarso
51 % → 59 %; disperato 32 % → 38 %. Con la guida 96–97 % per tutti. Chi è intonato non ne ha bisogno: con Rescue acceso scende dal 97 al 94 %.

## SONG: la canzone, non la nota (dalla 0.8.0)
Un correttore guarda una nota per volta. Questa scheda guarda la canzone.
- **SMART NOTES**: ogni nota viene letta insieme a tutte quelle sentite fin lì: come sbaglia chi canta, in che tonalità è il brano, come
  si muovono di solito le melodie, le frasi che ritornano. In Rescue decide lei la nota; altrove la nota resta la più vicina, a meno che
  un'altra sia molto più probabile. Chi è intonato non sente differenza. Chi canta senza musica e scivola piano piano resta nella
  tonalità in cui ha cominciato.
- **LISTEN TO TRACK**: manda la base (senza la voce) all'ingresso side-chain. Non si sente da qui: serve a sapere in che tonalità è e che
  accordo c'è sotto ogni nota. Una Key impostata a mano vince sempre su quella sentita.
- **FOLLOW ITS TUNING**: se la base non è accordata a La = 440 Hz (dischi vecchi, basi accelerate o rallentate) le note si spostano di
  conseguenza.
- A destra si legge che cosa è stato capito: tonalità trovata, quanto è crescente o calante chi canta, quanto stringe gli intervalli.
- **START AFRESH**: altra canzone o altra voce, dimentica tutto. Se no il plugin ricorda chi canta, la tonalità e la base, anche nella sessione
  salvata: la seconda volta parte già sapendo.

Se il side-chain è già occupato da una guida (**FOLLOW GUIDE** di Rescue) la base non viene ascoltata: l'ingresso è uno solo.

## Sessioni salvate con una versione precedente
Una sessione salvata con la 0.5.0, 0.6.0 o 0.7.0 si riapre **con il suono della 0.7.0** e con la scheda SONG spenta; un avviso sopra il grafico
lo dice e **USE THE NEW SOUND** la passa a quello di adesso, che tiene meglio il timbro. SMART NOTES e la base si accendono a parte.

Una sessione salvata con una versione precedente alla 0.5.0 si riapre **suonando come allora** (il motore della 0.4.1,
identico campione per campione) e un avviso sopra il grafico lo dice. **USE THE NEW CORE** la passa al nucleo di questa
versione: note decise, vibrato spento che resta spento, formanti al loro posto anche in Live. Suonerà diversa; per tornare
indietro ricarica la sessione senza salvarla. La scelta resta salvata nella sessione.

## OUT OF CONTROL
Il motore indomito delle versioni fino alla 0.4: i bersagli si muovono dentro i vibrati larghi, le sbavature passano, Vibrato
sotto lo 0 % capovolge il vibrato. È un effetto. Rescue non agisce finché è acceso.

## Schede ADVANCED
- **CORRECTION** — *Flex Tune*: zona in cent lasciata intatta attorno al target (*Knee* = bordo morbido; *Dynamic* la allarga su note di
  passaggio e altezze incerte). *Stabilizer*: quanta prova serve per passare a una nuova nota (*Hysteresis* e *Persistence* ne sono le
  due parti). *Transition* + *Trans. Time*: Natural, Quantize (gradino), Glide, Steps. *Retune Curve*: Exponential, Smooth, Linear.
  *Short Notes*: correzione più rapida di attacchi e note brevi. *Long Notes*: più lenta sulle note tenute. *Conf. Gate*.
- **VIBRATO** — del cantante: *Nat. Sustain* ne restituisce un po' sulle note tenute se lo hai ridotto, *Rate* ne cambia la velocità. Da
  aggiungere: *Depth*, *Rate*, *Delay*, *Attack*, *Release*, *Variation* (60 % = irregolare come un cantante allenato, 0 % = macchina),
  forma e sincronizzazione al tempo (1/1 … 1/16T). Se il cantante ha già un vibrato, viene approfondito il suo: mai due insieme.
- **NATURALNESS** — *Micro*, *Pitch Sustain* (blocca il centro delle note tenute senza toccare il vibrato), *Release* (code naturali), quando una
  nota conta come tenuta, e le quattro parti di Humanize: *Long Notes*, *Scoops*, *Variation*, *Overshoot*.

## Tastiera e scale
La tastiera mostra le note consentite (scala sulla tonalità), la nota cantata (contorno blu), il
target (barra verde) e le note MIDI tenute (punto). Un clic su un tasto passa alla scala **Custom**
partendo dalla scala corrente.

## Accordature (scheda MIDI & CHORDS, gruppo TUNING)
**Tuning** sceglie dove cadono le note, rispetto alla tonica della tonalità (che non si muove mai): Equal (temperamento
equabile, il default), Just (terze e quinte pure, 5/4 e 3/2), Pythagorean, Meantone 1/4, Werckmeister III, Kirnberger III,
Rast e Bayati (maqam con i quarti di tono) o **Custom (Scala)**: **LOAD .SCL** carica un file Scala a dodici note e lo
seleziona; l'accordatura personalizzata si salva con la sessione. Tutto il resto (stabilizzatore, Rescue, accordi, Studio,
MIDI OUT) continua a ragionare in note: cambia solo l'altezza su cui la nota viene intonata. Scegli la tonalità giusta:
l'accordatura naturale in Do mette il Mi 13.7 cent sotto il temperato, in Mi lo lascia dov'è. I file Scala con un numero
di note diverso da dodici, o con gradi a più di 60 cent dal loro semitono, vengono rifiutati con il motivo.

## Armonie (scheda HARMONY)
Due voci in più, che cantano un intervallo dalla nota già corretta: **Harmony 1** e **Harmony 2** scelgono l'intervallo
(unisono per un raddoppio, terza, quarta, quinta, sesta, ottava, sopra o sotto), **Level** e **Pan** il livello e la
posizione (tracce stereo), **Humanize** una piccola stonatura fissa e una deriva lenta di qualche cent, perché suonino
cantate e non copiate. Gli intervalli contano i gradi della tonalità: con la tonalità giusta una terza sopra è maggiore o
minore come vuole la scala (Mi → Sol in Do maggiore); senza tonalità è una terza maggiore. Seguono la melodia corretta,
vibrato ed espressione compresi, e l'accordatura scelta. In Standard, High e Ultra usano il motore della voce (PSOLA), che
tiene i formanti; in Live il motore a bassa latenza con i formanti rimessi al loro posto. Suonano solo dove la voce
principale canta (non sulle consonanti). Spente, non costano nulla.

## MIDI
**MIDI Mode**: Target (nota tenuta più vicina, qualsiasi ottava), Target (Octave) (nota tenuta
esatta), Scale (le note tenute definiscono la scala). Invia la traccia MIDI al plugin dal tuo host.

## Display e analisi
Display: curva originale (grigio), corretta (blu), target e banda Flex (verde), righe della scala;
rotella del mouse = zoom verticale. Pannello: nota target, deviazione in cent, confidenza, voicing,
fase della nota e durata, vibrato (frequenza ed estensione), correzione applicata, latenza.

## Scorciatoie e interfaccia
Tab/Shift+Tab tra i controlli, frecce per regolare, Ctrl+Z / Ctrl+Y annulla e ripeti, finestra
ridimensionabile (interfaccia vettoriale scalata), spiegazione di ogni controllo nella riga in basso.

## Motore di risintesi (scheda OUTPUT)
- **Auto (Hybrid)** (default): PSOLA sulla voce pulita, vocoder di fase sui passaggi con respiro, rumore,
  rientri o più voci, con dissolvenza frame per frame. Nessuna latenza in più in Standard con Wide.
- **Voice (PSOLA)**: solo il motore a periodi (il più leggero).
- **Spectral (PV)**: solo il vocoder di fase (prese rumorose o con rientri).
- **HNM (Harmonic+Noise)**: sposta solo le armoniche, respiro e consonanti restano identici; ~10 ms di latenza
  in più in Standard e più CPU.
- In qualità Live si usa sempre il motore a bassa latenza. Cambiare motore ri-prepara il motore audio.

## Formanti: Contrast e Freeze (scheda FORMANT)
- **Contrast** (−100…+100 %): valori negativi appiattiscono i picchi formantici (suono più neutro, al limite
  sussurrato/robotico), positivi li accentuano (voce più presente e articolata).
- **FREEZE**: blocca il timbro della prossima vocale stabile; la melodia continua a muoversi con quel timbro.
  Spegni e riaccendi per catturarne un'altra.
- Dalla 0.4.0 funzionano con **tutti** i motori di qualità Standard/High/Ultra: il motore spettrale li applica
  nativamente, Voice (PSOLA) e HNM tramite un filtro d'inviluppo allineato all'audio (nessuna latenza in più).
  In Auto il motore PSOLA resta attivo sulla voce pulita.
- Dalla 0.5.0 funzionano anche in qualità **Live**, insieme a Formant e Preserve, senza latenza in più: i formanti
  restano al loro posto anche trasponendo. Sotto i 20 cent di correzione il filtro resta spento (lo spostamento
  dei formanti non si sentirebbe) e la correzione è una pura linea di ritardo; da 50 in su il timbro è tutto al suo posto. Fino alla
  0.7.0, e nelle sessioni salvate allora, le due soglie erano 40 e 100 cent.

## Limitatore di sicurezza (scheda OUTPUT)
- **LIMITER** (attivo di default) e **Ceiling** (−12…0 dB, default −0.3 dB): dalla 0.4.0 è un limitatore
  **true peak** (picchi tra i campioni stimati con sovracampionamento 4×) con lookahead: attacco a rampa morbida,
  rilascio 50 ms, guadagno comune ai canali. Costa 31 campioni di latenza fissa (0.65 ms a 48 kHz), sempre inclusi
  nella latenza riportata all'host. Sotto il ceiling l'uscita è identica bit per bit. Riduzione nel pannello analisi.
- **LOW LATENCY** (gruppo ENGINE, spento di default; solo Live): circa 1 ms di latenza in meno, da 3.5 a 2.4 ms a 48 kHz con
  l'intervallo Wide. Le giunzioni del motore Live si dissolvono in 0.5 ms invece di 1 ms e lo stadio d'uscita non ha
  lookahead: il limitatore diventa un soft clip istantaneo che parte 1 dB sotto il ceiling e non lo supera mai (i picchi
  tra i campioni non sono controllati). Sulle registrazioni di prova intonazione, vibrato, voicing e livello sono quelli del
  Live normale. Cambiarlo riavvia il motore e comunica la nuova latenza all'host. Le sessioni salvate prima della 0.5.0
  (motore 0.4.1) non lo usano.

## MIDI e accordi (scheda MIDI & CHORDS)
- *Chord Mode*: Off, MIDI (le note tenute sono l'accordo, con MIDI Mode Off), Manual (radice e tipo scelti). *Chord Gravity*:
  quanto le note dell'accordo attirano le altezze intermedie. Canale MIDI (Omni = tutti). VELOCITY: la velocity scala la
  forza nelle modalità Target. Clic destro su un tasto della tastiera: nota bersaglio virtuale.
- **MIDI OUT** (spento di default): il plug-in manda la melodia come note MIDI sul canale 1, cioè la nota su cui intona la
  voce, con la velocity del suo attacco, al campione in cui si sente (latenza compresa). Registra l'uscita MIDI del plug-in
  su una traccia per avere la melodia in note. Una nota finisce quando ne comincia un'altra o dopo 7.5 ms senza voce. Il
  MIDI in ingresso (note bersaglio, accordi) non passa mai in uscita.

## Voce: calibrazione (scheda VOICE RANGE)
Premi CALIBRATE e canta ~8 secondi nella tua estensione abituale: range (5–95 %), altezza tipica, intonazione
mediana, vibrato, brillantezza e formanti medi. APPLY RANGE imposta Voice = Custom (Calibrated) con l'intervallo
di ricerca suggerito (meno latenza, meno errori d'ottava). SAVE/LOAD PROFILE salva e richiama profili JSON in
Documenti/ZYGOTE TUNE/Voices. Il range calibrato non viene salvato nei preset.

## Pitch Editing Studio (ADVANCED, pulsante EDIT NOTES)
1. Premi **CAPTURE** e avvia l'host: l'altezza della traccia viene registrata sulla timeline dell'host (una
   nuova cattura dello stesso tratto lo sostituisce). Le note vengono segmentate mentre canti.
2. **SELECT**: clic, Shift-clic o riquadro per selezionare; trascina in verticale per cambiare il target
   (semitoni; Alt = cent liberi); doppio clic = torna al motore in tempo reale; clic destro = menu (quantizza,
   reset, bypass, split, merge, vibrato, transizione, drift, onset).
3. **READ TAKE** (tasto R): legge tutta la ripresa in una volta e trova la nota che ogni nota voleva essere, guardando prima e dopo, la tonalità, le
   frasi che ritornano e la base, se era collegata durante la cattura. Una nota che erano due viene divisa. Le note lette sono azzurre,
   quelle di cui non è sicuro gialle: controlla quelle. Dicono al motore solo *quale* nota è: velocità, forza e tutto il resto restano alle
   manopole. Quelle modificate a mano non le tocca; Ctrl+Z torna indietro. Se cambi tonalità o ricatturi, premilo di nuovo. *Amount* di
   Rescue dice quanto è stonato chi canta.
4. **DRAW**: disegna una curva di pitch (l'uscita la segue esattamente); Alt-trascina cancella le curve.
   **SPLIT**: clic su una nota per dividerla.
5. Inspector a destra: Strength (quantizzazione selettiva), Drift corr., Vibrato, Transition (Global o ms),
   Onset keep (Global o %), Bypass, QUANTIZE con quantità e velocità, SPLIT AT PLAYHEAD, MERGE.
6. **EDITS ON** confronta con e senza modifiche; **FOLLOW** segue il playhead; Ctrl+Z / Ctrl+Y annullano e
   ripetono le modifiche dello Studio; Q quantizza, B bypass, Canc reset, frecce ±1 semitono (Shift ±10 cent).
7. La striscia in alto mostra le tonalità rilevate lungo la timeline. Le modifiche sono salvate nel progetto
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
- Nessun test d'ascolto (il VST3 passa pluginval al livello 10 e dà la stessa uscita con ogni dimensione di blocco in un
  host VST3), niente ARA2 e build macOS.
- Armonie, accordature e MIDI OUT (0.7.0) sono misurati su note sintetiche e coperti dai test, non ancora in sessioni
  vere. Le armonie seguono la voce principale: dove la voce principale sbaglia nota, sbagliano anche loro.
- Rescue e SMART NOTES imparano il cantante in pochi secondi: nei primi secondi di un cantante molto calante o crescente sbagliano più
  spesso; per chi stona molto alza **Amount**, che allarga la fiducia iniziale. Nella seconda passata, o con READ TAKE, lo sanno già.
- Chi canta senza musica può scivolare di due o tre semitoni in una canzone: SMART NOTES tiene la tonalità fino a tre semitoni di distanza. Se la
  canzone cambia davvero tonalità la segue, in qualche nota.
