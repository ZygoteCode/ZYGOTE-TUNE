*Analisi scritta a mano sui risultati di questa esecuzione (analizzatore SHA-256 `33ced62a...`, 2026-12-20). Ogni
cifra citata compare nelle tabelle sopra; se lo script viene rieseguito su un'altra build, questa sezione va
riletta.*

### 6.1 Sintesi onesta

- **Canto (vocadito)**: ZVIA lag 0 ha RPA 0.979 e RCA 0.986 su tutti i frame, contro 0.899 del YIN di riferimento e
  0.855 dell'ACF; mediana dell'errore 2.24 cent. Il consenso batte ogni suo stimatore interno sugli stessi frame
  (E1 0.963, E2 0.957, E3 0.970): l'idea del consenso regge anche su registrazioni reali, spesso fatte con telefoni.
- **Il punto debole è il voicing, non il pitch**: VFA 0.252 su vocadito (YIN 0.076), quindi VDE 0.088 e OA 0.901,
  leggermente peggio del YIN di riferimento (VDE 0.080, OA 0.908). Un quarto dei frame che l'annotatore considera
  senza F0 riceve una nota da ZVIA.
- **Parlato (PTDB-TUG, 4718 file, 9.6 h)**: ZVIA lag 0 RPA 0.798 (0.813 nella variante pulita), VR 0.908,
  VFA 0.057, errori d'ottava 1.8 %, contro YIN di riferimento 0.600 (che rifiuta il 37 % dei frame voiced: VR 0.626)
  e ACF 0.780 (con VFA 0.363). Le cifre assolute sul parlato vanno lette con il riferimento (sezione 6.4).
- **Il lookahead non serve, così com'è**: lag 4 e lag 16 danno gli stessi numeri di lag 0 (vocadito RPA 0.979 per
  tutti; PTDB 0.798 per tutti). Il motivo è nel codice: il Viterbi a ritardo fisso decide solo il candidato di pitch,
  mentre la decisione voiced/unvoiced è presa frame per frame con isteresi (`PitchAnalyzer::emit`), quindi i ritardi
  non possono correggere attacchi e code; e i costi di continuità sono abbastanza piccoli rispetto alle emissioni da
  non cambiare quasi mai il percorso. Sui frame d'attacco il lag 4 riduce gli errori d'ottava da 0.027 a 0.022
  (vocadito, 0-30 ms): è l'unico effetto misurabile.
- **Range di profilo contro wide**: su vocadito quasi identici (0.979 contro 0.978). Su PTDB il range wide 65-1200 Hz
  è *migliore* del profilo (0.813 contro 0.798): il profilo femminile 100-600 Hz taglia le F0 basse del parlato
  (voce cricchiata a fine frase, 90-98 Hz nella parlante F06) e ZVIA è costretto a scegliere l'ottava sopra: per le
  parlanti femminili il range wide dà RPA 0.842 contro 0.804 (VR 0.949 contro 0.930), per i maschi il profilo 60-400 Hz
  resta di poco migliore (0.792 contro 0.783).

### 6.2 Modi di guasto principali, con prove

1. **Falsi allarmi su code periodiche a basso livello (canto).** Su vocadito i falsi allarmi hanno periodicità alta
   (il 27 % sopra 0.9 e nessuno sotto 0.5); i segmenti più lunghi stanno tra -26 e -32 dB sotto le note: esempi `vocadito_15.wav`
   4.926-5.262 s (ZVIA 240.6 Hz, YIN 240.7 Hz, periodicità 0.99, -27.3 dB) e 9.767-10.073 s (-31.6 dB),
   `vocadito_29.wav` 3.481-3.920 s (100.9 Hz, -26.0 dB). Sono code di riverbero, rumore tonale o voce a bassissimo
   livello che l'annotatore ha escluso. Il voicing di ZVIA è `smoothstep(periodicità, 0.35, 0.75)` x livello sopra un
   pavimento tracciato, con isteresi 0.55/0.30: una volta acceso resta acceso finché la periodicità supera circa 0.52,
   e un segnale periodico a -30 dB passa. Il file peggiore, `vocadito_34.wav` (VFA 0.599, ottava 0.093, YIN rif. RPA
   0.627), ha energia forte sotto la voce: nel segmento 2.120-2.260 s il livello a metà della F0 di riferimento è a soli
   -9.4 dB (tabella degli spettri; un controllo ad hoc durante l'analisi ha trovato picchi non armonici a 83 e 125 Hz),
   e ZVIA sceglie 98.0 Hz contro 195.6 Hz del riferimento.
2. **Voicing mancato a basso livello e negli attacchi del parlato.** PTDB: il 9.2 % dei frame voiced è dichiarato
   unvoiced; tra -30 e -20 dB sotto il picco del file ne sono corretti solo il 43.5 %, tra -20 e -10 dB il 69.3 %
   (88.4 % sopra -10 dB). I frame mancati hanno periodicità praticamente tutte sotto 0.6 (le classi sopra 0.6 valgono
   0.00), quelli rilevati per il 69 % sopra 0.9:
   la soglia di periodicità (0.35-0.75) è troppo esigente per voce debole, rauca o cricchiata. Negli ultimi 30 ms
   dei segmenti voiced del parlato ZVIA è corretto solo nel 51.5 % dei frame (22.2 % mancati, 24.2 % altri errori);
   nei primi 30 ms nel 68.8 %. Su vocadito, ultimi 30 ms: 89.7 % (6.3 % altri errori); primi 30 ms: 92.4 %
   (3.3 % mancati, 2.7 % ottave).
3. **Errori d'armonica: ottava sopra con armoniche dispari deboli, e terza armonica.** `vocadito_2.wav`
   21.574-22.009 s: riferimento 413.6 Hz, ZVIA e YIN 827.8 Hz; lo spettro misurato ha la fondamentale a -21.0 dB e
   la terza armonica a -21.9 dB rispetto alla seconda (0 dB): il segnale è quasi periodico a metà periodo e sia la
   CMNDF sia l'evidenza spettrale (che somma tutte le armoniche del candidato e premia 827.8 Hz, le cui armoniche sono
   tutte forti) preferiscono l'ottava sopra; il riferimento ha ragione (le parziali dispari esistono, circa 35 dB sopra
   i livelli interarmonici misurati a 0.5 e 1.5 x F0, -62.3 e -56.2 dB). `vocadito_21.wav` 11.153-11.662 s: riferimento 159.1 Hz, ZVIA 477.2 Hz = **3 x F0**; la terza armonica è la
   parziale più forte (formante), la fondamentale è a -15.7 dB e la seconda a -11.3 dB. ZVIA non ha mai il candidato
   giusto: aggiunge solo i parenti d'ottava (x2, /2) del primo minimo, e la penalità `edip` (+0.15 ai candidati con
   lag > 1.4 volte quello del primo minimo) colpisce proprio il periodo vero. Su PTDB gli errori d'ottava verso
   l'alto sono 46741 contro 6519 verso il basso.
4. **Subarmoniche e diplofonia (ottava sotto).** Su vocadito prevale l'ottava sotto (1193 contro 415). In
   `vocadito_33.wav` 8.520-8.665 s, a 75 ms dall'attacco, il segnale ha davvero una componente a metà frequenza
   (-18.8 dB a 115 Hz, -15.7 dB a 1.5 x F0): ZVIA e YIN scelgono 114.4 e 112.0 Hz, l'annotatore sente 230.2 Hz.
   Serve un criterio percettivo (rapporto subarmoniche/armoniche) prima di scendere d'ottava.
5. **Range troppo stretto.** PTDB, F06: riferimento 89.7-97.7 Hz, ZVIA 180-197 Hz (`mic_F06_si1552.wav`
   4.765-5.118 s, `mic_F06_sx230.wav` 5.295-5.653 s); lo spettro conferma la fondamentale (-19 / -22.6 dB) e la terza
   armonica (-15.7 / -10.7 dB): la F0 vera è sotto i 100 Hz del profilo femminile, quindi l'errore è del range, non
   dello stimatore. Il gruppo F0 < 100 Hz (soprattutto voci maschili) ha il 17.0 % di mancati e il 5.9 % di ottave.
6. **Voce cricchiata e vocal fry (VocalSet, senza riferimento).** Nel vocal fry ZVIA fa 2.87 salti d'ottava per
   secondo voiced (2.37 con lag 4) e 8.21 salti non d'ottava > 300 cent al secondo, contro 0.69 del YIN; negli
   inspirati 1.87 salti d'ottava al secondo. Tecniche stabili (straight, breathy, belt, pp, slow piano): 0.04-0.10
   salti d'ottava al secondo e accordo con YIN entro 50 cent del 98-99 %. Anche sulle voci "facili" ZVIA mostra più
   salti grandi non d'ottava del YIN (vibrato 0.45 contro 0.13 al secondo): sono transizioni tra candidati armonici
   (x3, x1.5) o frame di bordo voicing che ZVIA accende e YIN no; senza riferimento non si può dire chi ha ragione.
   La confidenza mediana è 0.91-0.95 per tutte le tecniche, vocal fry compreso: oggi non segnala le zone difficili.
7. **Lip trill**: ZVIA tiene il voicing (0.860 dei frame) dove il YIN di riferimento lo perde (0.282), con accordo
   tra i due dell'84.5 % sui frame che entrambi giudicano voiced.

### 6.3 Calibrazione

ECE 0.018 su vocadito e 0.044 su PTDB (0.040 nella variante pulita): la confidenza è ragionevolmente calibrata sui
frame che ZVIA dichiara voiced, ma non distingue le tecniche difficili (punto 6) e non può dire nulla dei falsi
allarmi, che hanno confidenza alta come le note vere (periodicità > 0.5).

### 6.4 Limiti del riferimento PTDB-TUG

Il riferimento è a sua volta una stima automatica (RAPT sul laringografo, frame da 10 ms) e va allineato: sul
campione bilanciato di 429 file l'RPA di ZVIA lag 0 passa da 0.513 (offset 0) a 0.800 (offset +20 ms; +22.5 ms
massimizza la media dei tre tracker), il YIN di riferimento da 0.387 a 0.597: la convenzione temporale non è "frame i
a i x 10 ms" (su vocadito l'offset misurato è solo +5 ms). Contiene inoltre frame voiced in silenzio acustico (esempi `mic_M07_si1621.wav`
0.219-2.756 s e `mic_F08_si1818.wav` 1.018-2.316 s: riferimento 100 Hz con microfono a -47/-52 dB e periodicità
0.11-0.18; questi frame sono il 9.8 % del riferimento voiced per F08, l'8.9 % per M02, il 6.5 % per M07 e il 5.6 %
per F04, meno dello 0.6 % per gli altri parlanti) e, per F08, un accumulo anomalo di F0 tra 99 e 101 Hz (9.8 % dei
frame voiced contro meno dello 0.7 % per le altre parlanti, F04 a parte con 2.8 %), con tratti a circa 100 Hz dove il microfono ha la fondamentale a -53 dB e la voce è a 192-260 Hz
(`mic_F08_si1820.wav` 5.835-6.260 s, `mic_F08_si1851.wav` 2.720-3.044 s): lì sbaglia il riferimento, non ZVIA. La
mediana dell'errore di 10.7 cent (contro 2.2 sul canto) riflette anche la risoluzione del riferimento sul parlato,
dove la F0 si muove in fretta. I confronti tra sistemi restano validi (stesso riferimento per tutti); le cifre
assolute sono un limite inferiore.

### 6.5 Interventi DSP raccomandati (ordinati per impatto atteso)

1. **Voicing come stato del decodificatore, con un gate di livello relativo.** Aggiungere al trellis lo stato
   unvoiced (costi di transizione voiced/unvoiced, durata minima dei segmenti, come in pYIN) così che il lookahead
   decida anche attacchi e code; e spegnere il voicing quando il livello scende di oltre 25-30 dB sotto il livello
   voiced recente, a prescindere dalla periodicità. Bersaglio: VFA 0.252 su vocadito (falsi allarmi a -26/-32 dB con
   periodicità > 0.8) e il 51.5 % di corretti negli ultimi 30 ms del parlato. È anche l'unico modo per far rendere i
   lag 4/16, oggi identici a lag 0.
2. **Candidati e verifica armonica completi.** Aggiungere i multipli del periodo del primo minimo (2T, 3T, 4T: F0/2,
   F0/3, F0/4) e i sottomultipli (T/2, T/3), sostituire la penalità fissa `edip` con un test sul rapporto delle
   profondità CMNDF, e decidere tra F e F/k con un setaccio armonico che conti le parziali presenti (picco sopra il
   pavimento locale) invece di sommare magnitudini pesate: in `vocadito_2` le armoniche dispari a -21 dB e in
   `vocadito_21` fondamentale e seconda a -16/-11 dB sono chiaramente presenti.
3. **Criterio subarmonico percettivo prima di scendere d'ottava.** Accettare F/2 solo se il rapporto
   subarmoniche/armoniche (SHR, Sun 2002) supera una soglia e la candidata più alta non spiega già lo spettro
   (`vocadito_33`: componente a -18.8 dB scelta come F0; `vocadito_34`: energia non armonica a 83/125 Hz che trascina
   a 98 Hz). Riduce gli errori verso il basso del canto (1193) e l'instabilità nel vocal fry.
4. **Voicing per voce debole e cricchiata.** Abbassare la soglia di periodicità quando l'evidenza spettrale
   armonica è forte e c'è continuità con il frame precedente (oggi i frame mancati hanno tutti periodicità < 0.6),
   e finestre multi-risoluzione (più corte per F0 alte) per gli attacchi: 15.9 % di mancati nei primi 30 ms del parlato.
5. **Range di profilo più tolleranti e uscita "fuori range" esplicita.** Estendere i profili verso il basso (parlato
   femminile almeno 70-75 Hz, che su PTDB porterebbe le parlanti dal 0.804 del profilo verso lo 0.842 misurato con il range wide; i profili cantati "Alto" 130 Hz e "Soprano" 180 Hz rischiano lo stesso problema su note
   basse e fry) oppure, quando l'evidenza indica una F0 sotto il minimo, dichiarare unvoiced invece di saltare
   all'ottava sopra. Infine, ricalibrare la confidenza
   includendo il setaccio armonico e la stabilità del percorso, perché oggi resta 0.92-0.95 anche nel vocal fry.
