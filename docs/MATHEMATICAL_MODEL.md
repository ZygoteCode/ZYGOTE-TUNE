# ZYGOTE TUNE — Modello matematico di ZVIA

Questo documento descrive, equazione per equazione, ciò che il codice fa davvero. Ogni sezione
indica il file sorgente di riferimento; i numeri citati come "misurati" provengono dai report
generati in `Research/Reports/`.

## 0. Convenzioni

- Altezza in **cent MIDI**: `p = 1200 log2(f / f_ref)`, `f_ref = 440·2^(−69/12) ≈ 8.1758 Hz`;
  la nota MIDI `n` sta a `100 n` cent (La4 = 6900). La correzione è sempre calcolata in cent.
- Riferimento d'accordatura `A4 = a` Hz: offset `o = 1200 log2(a / 440)` sommato alla griglia.
- Stato di analisi e traiettorie in `double`; buffer audio `float`. Livelli `L = 10 log10(max(e, 10⁻¹²))`.
- `S(x; lo, hi)`: smoothstep (0 sotto `lo`, 1 sopra `hi`, `t²(3−2t)` in mezzo).
- Hop di analisi `Δ = 2.5 ms` (≈ 400 frame/s). `fs` = frequenza dell'host.

## 1. Architettura ZVIA in sintesi

```
input ──► condizionamento (somma mid, guadagno) ──► MEPC (stima multipla, consenso, voicing, confidenza)
      │                                                   │ frame (t, F0, conf, voicing)
      │                                                   ▼
      │                                    ZAPTE (centro, vibrato, target, traiettoria, espressione,
      │                                           contesto armonico, durata, formanti)
      │                                                   │ piano (t, shift in cent, rapporto formanti, wet)
      ▼                                                   ▼
 linea di ritardo (latenza L) ──► risintesi (PSOLA oppure motore Live) ──► crossfade consonanti ──► mix/uscita
```

Le sei responsabilità richieste dalla specifica sono separate: analisi (MEPC), interpretazione
musicale e pianificazione (ZAPTE + contesto armonico), trasformazione (risintesi), timbro (rapporto
formanti per grano), verifica (benchmark e indicatori di confidenza/integrità in GUI).

## 2. Multi-Estimator Pitch Consensus (MEPC) — `PitchDetection/PitchAnalyzer.cpp`

### 2.1 Percorso di analisi

Il segnale mono è decimato di un fattore `k` potenza di 2 tale che `fs/k ≥ 16 kHz`
(44.1/48 kHz → 22.05/24 kHz; 96 → 24; 192 → 24) con un Butterworth del 4° ordine (due sezioni TPT,
`Q = 0.5412, 1.3066`) a `0.42 fs/k`. Con l'intervallo di ricerca `[f_min, f_max]`:
`τ_min = ⌊f_a/f_max⌋`, `τ_max = ⌈f_a/f_min⌉+1`, finestra `W = τ_max`, buffer `N_c = W + τ_max`
(regola "due periodi del più lungo" di YIN).

### 2.2 Stimatori

Con `a = x[0, W)` e `b = x[0, W+τ_max)` (campioni più vecchi per primi):

- `r(τ) = Σ_{j<W} x_j x_{j+τ}` calcolata via FFT (dimensione ≥ `W + τ_max`: nessun wrap circolare
  per i lag validi);
- `e_a = Σ_{j<W} x_j²`, `e_b(τ) = Σ_{j=τ}^{τ+W−1} x_j²` (somme prefisse);
- **E1 — YIN** (de Cheveigné & Kawahara 2002): `d(τ) = e_a + e_b(τ) − 2 r(τ)`,
  CMNDF `d'(τ) = d(τ) τ / Σ_{j=1}^{τ} d(j)`, regola del primo minimo sotto `θ = 0.15`;
- **E2 — NCCF** (come in RAPT, Talkin 1995): `φ(τ) = r(τ) / √(e_a e_b(τ))`;
- **E3 — evidenza armonica spettrale** (idea del kernel di SWIPE, Camacho & Harris 2008: peso
  positivo sulle armoniche, negativo tra di esse). Su `A(f) = |X(f)|^½` (Hann su 2.5 periodi di
  `f_min`, FFT con zero-padding ×2):

  `S(f) = Σ_{h=1}^{H} h^{−½} [A(h f) − A((h − ½) f)] / (Σ h^{−½} · Ā)`, `H = min(25, ⌊5 kHz / f⌋)`,

  con `Ā` media di `A` in 80 Hz–5 kHz. Un candidato un'ottava sopra il vero F0 paga i termini
  negativi sulle armoniche dispari; uno un'ottava sotto perde i termini positivi dispari.
- **Calcolo** (dopo la 0.6.0). A 48 kHz l'analisi gira a 24 kHz con un hop di 60 campioni: 400 frame al secondo, ciascuno
  con le FFT di `a`, `b` e del loro prodotto (1024 punti) e dello spettro (2048 punti), il 78 % del costo dell'analizzatore.
  Sono tutte sequenze reali: ora sono FFT reali (`RealFft`, una FFT complessa di N/2 punti), e `A = |X|^½` si calcola come
  `(Re² + Im²)^¼` senza `hypot`. L'analizzatore costa il 40 % in meno (6.6–6.8 → 4.1 % di un core) con le stesse decisioni:
  su 305 mila frame di VocalSet e 159 mila di parlato (PTDB-TUG) nessun voicing e nessuna frequenza cambiati oltre 0.01
  cent; sull'audio di 20 brani vocadito la differenza massima è di 1.2·10⁻⁷ (l'arrotondamento in virgola mobile).

### 2.3 Candidati

Insieme `C(t)`: il primo minimo di `d'` sotto soglia (sempre incluso: un segnale periodico ha minimi
egualmente profondi a tutti i multipli del periodo), i 5 minimi migliori ordinati per
`d'(τ) + 0.05 τ/τ_max` (spareggio verso lag corti), i 3 massimi di `φ` (`φ > 0.25`) ordinati per
`−φ + 0.05 τ/τ_max`, e i parenti d'ottava (`τ/2`, `2τ`) del primo minimo e del miglior minimo.
Raffinamento sub-campione per parabola; fusione dei candidati entro il 2.5 % in lag.

### 2.4 Costi e decodifica

Costo di emissione di un candidato `f` (lag `τ`):

`J(f) = 0.4 min(d'(τ), 1) + 0.2 min(1 − φ(τ), 1) + 0.4 E_S(f) + E_dip(f)`

con `E_S = clamp((S_max − S(f)) / (S_max + 0.05), 0, 1)` e `E_dip = 0.15` per i minimi più lunghi di
1.4× il primo minimo sotto soglia (sono multipli del periodo). Costo di transizione tra frame:

`T(f_a, f_b) = 0.2 min(|Δ|, 2400)/1200 + 0.15·[ |Δ| − 1200 | < 80 ]`, `Δ = 1200 log2(f_b/f_a)`.

Con lookahead `L` frame (ritardo di decodifica) un **Viterbi a ritardo fisso** decide il frame
`t − L` usando i frame fino a `t` (traliccio di `L + 2` frame, costi rinormalizzati); con `L = 0`
la decisione è causale. Una catena si interrompe dove il frame precedente non è vocalizzato
(`voicing ≤ 0.15`).

### 2.5 Voicing, confidenza, istante

- Periodicità `P = 1 − min_τ d'(τ)`; pavimento di rumore: minimo corrente del livello di frame con
  salita 20 dB/s nel primo secondo e 2 dB/s poi, mai oltre `L_voiced − 25 dB` (livello medio dei
  frame periodici, costante 2 s);
- `v = S(P; 0.35, 0.75) · S(L − pavimento; 6, 15) · S(L; −75, −60)`; decisione con isteresi
  (on > 0.55, off < 0.3);
- confidenza `c = v · clamp(1 − J*) · (0.5 + 0.5 a/3)`, `a` = numero di stimatori singoli
  (E1, E2, E3) entro 50 cent dalla decisione. ECE misurata sulla suite sintetica: 0.027;
- istante del frame: la funzione differenza confronta `x[0,W)` con `x[τ, τ+W)`, quindi la stima
  descrive l'intervallo `[0, W+τ)` e il frame è datato al suo centro `(W + τ*)/2` (τ* = candidato
  di costo minimo). Datarlo al centro dell'intero buffer introduceva un ritardo di ~5 ms sul
  vibrato (trovato dal benchmark: residuo di vibrato 25 → 9.5 cent dopo la correzione).

## 3. Eventi vocali e fasi della nota — `PitchCorrection/CorrectionPlanner.cpp`

Per il frame deciso `i`: età della nota `age` (dall'ultimo cambio di target o inizio del tratto
vocalizzato), tempo residuo `rem` (frame fino alla fine del tratto vocalizzato, noto solo dentro il
lookahead). Fasi: *onset* (`age < 40 ms`), *release* (`rem < 80 ms`), *sustain* (`age ≥ soglia di sustain`),
*transition* (un glissato verso un'altra nota, 5.4),
altrimenti *body*. Fattore di sustain `σ = S(age; thr, thr + 300 ms)`.

## 4. Contesto armonico (ZHCE)

### 4.1 Scale — `HarmonicContext/Scales.h`
Ogni scala è un insieme di 12 bit relativo alla tonica (26 scale documentate + Custom). Maschera
assoluta: rotazione a sinistra della tonica. Nota consentita più vicina: ricerca su `n0 ± 7`
semitoni della griglia `100 n + o`.

### 4.1b Accordature (dopo la 0.6.0) — `HarmonicContext/Tunings.h`
Un'accordatura a dodici note è la deviazione `d_k` (cent) di ogni grado `k` della tonalità dal temperamento equabile;
la tonica non si muove (`d_0 = 0`). Incluse: naturale a 5 limiti (1/1 16/15 9/8 6/5 5/4 4/3 45/32 3/2 8/5 5/3 9/5 15/8),
pitagorica, mesotonica a 1/4 di comma, Werckmeister III, Kirnberger III, maqam Rast (terza e settima un quarto di tono
sotto) e Bayati (seconda un quarto di tono sotto), e un file Scala (`.scl`) a dodici note: righe con il punto in cent,
le altre rapporti; l'ultima è l'ottava; ogni grado entro ±60 cent dal suo semitono e almeno 20 cent sopra il precedente.

La logica delle note non cambia: lavora su un asse deformato. Con i nodi `x_n = 100 n + o + d_{(n − r) mod 12}` (`r`
tonica, `o` scarto del riferimento A4) e `y_n = 100 n + o`, la mappa lineare a tratti
`W(c) = y_n + (c − x_n) · 100 / (x_{n+1} − x_n)` per `x_n ≤ c < x_{n+1}` è monotona e porta ogni grado dell'accordatura
sul suo semitono. Prima del pianificatore l'altezza misurata (e quella della guida) diventa `W(c)`; dopo, ingresso,
centro, target e uscita tornano con `W⁻¹` e lo shift applicato è `W⁻¹(uscita′) − W⁻¹(ingresso′)`; i frame senza voce
tengono l'ultimo shift reale. Rescue, accordi, Studio e note MIDI in uscita vedono quindi i semitoni di sempre, e la nota
corretta cade dove l'accordatura la vuole (misurato: Mi cantato temperato in Do → 5/4, −13.7 cent, entro 1 cent in Live
e Standard; Rast −50 cent entro 1.5). Fra due gradi la mappa ha pendenza `100 / (x_{n+1} − x_n)` (0.87–1.15 per
l'accordatura naturale): un vibrato largo fra due note di deviazione diversa viene letto un po' più largo o più stretto.
Con il temperamento equabile la mappa non viene applicata: uscita identica bit per bit. Le sessioni sul motore 0.4.1 la
ignorano.

### 4.2 Auto Key — `HarmonicContext/KeyDetector.cpp`
Istogramma delle classi di altezza `h[pc] += Δ·c` per i frame in fase body/sustain con `c > 0.5`
(classe = nota più vicina al centro), con memoria esponenziale `τ = 40 s`. Per ognuna delle 24
tonalità, correlazione di Pearson con tre profili (Krumhansl–Kessler 1982, Temperley–Kostka–Payne,
Aarden–Essen, valori come in music21); punteggio = media; posteriore = softmax con temperatura
0.04 (scelta non calibrata). Tonalità dichiarata solo se `p₁ ≥ 0.6`, margine `≥ 0.15` sulla migliore
tonalità **non imparentata** (quinta, relativa, parallela escluse) e almeno 16 note; altrimenti la
GUI mostra le tre alternative come ambigue.

**FIND KEY dalla 0.8.0** (`PitchCorrection/KeyFinder`): ogni tratto cantato finisce in un motore suo, fuori dal thread audio, che cerca la tonalità come `SongFilter` senza tonalità impostata, qualunque sia
quella scelta adesso; la risposta di chi sta fermo (NEURAL_DESIGN, 3.1) moltiplicata per quella della base. La imposta quando le sue note sono credute oltre 0.95 dopo almeno 16 tratti, o oltre 0.85 dopo 10 s di
base. Su 78 canzoni cantate senza musica da 39 persone non professioniste, giusta entro un semitono: 87 e 74 % (sbagliata 8 e 13) dopo mezzo minuto; con l'istogramma qui sopra 74 e 54 % (26 e 46) dopo
12 s. Chi canta intonato: 100 % dopo 11 s contro 78. Resta l'istogramma solo per il motore della 0.4.

### 4.3 La base nel side-chain (v0.8.0) — `HarmonicContext/BackingListener`

Che cosa suona, ogni 50 ms. I due canali si analizzano separati e si sommano le potenze (i sintetizzatori larghi non si annullano). A circa 12 kHz, FFT di 4096 punti con una
finestra che sale in tre quarti e scende nell'ultimo: la risoluzione di 0.34 s, ma il suono più pesante ha 0.1 s. Il modulo si legge su tre punti per semitono, da 55 Hz a 2.1 kHz; da
ogni punto si toglie la media dell'ottava attorno (Hamming) e si divide per la sua deviazione, tenendo solo ciò che sporge: colore degli strumenti e batteria non contano. Le note si
piegano sulle dodici classi, con il La trovato.

**Accordatura.** Le cinque cime più forti del quadro danno ciascuna la distanza dal semitono più vicino; venti ipotesi da −50 a +45 cent, verosimiglianza 0.6 N(0, 10 cent) + 0.4 uniforme, peso 0.2 per
quadro (quadri vicini sentono le stesse note), memoria 60 s, a priori quasi tutto attorno a 440 Hz. Il valore è la media circolare della distribuzione, la sicurezza la sua lunghezza. La
griglia delle note ci va a 20 cent al secondo, solo se la sicurezza supera 0.9. Su 40 basi rese in audio: errore mediano 1.3 cent, 3.4 nel 90 %.

### 4.4 Che cosa dice la base delle note cantate (v0.8.0) — `HarmonicContext/BackingHarmony`

**Tonalità.** log P(k | base) = g(T) · w<sub>modo</sub>·x<sub>k</sub> + cost.: x<sub>k</sub> sono 48 numeri girati sulla tonica k (quanto suona ogni grado, quanto nel basso, quanto porta una triade maggiore o minore), media
di tutto il sentito con memoria 90 s; g cresce con i secondi sentiti. Pesi e g sono di massima verosimiglianza (regressione logistica a 24 classi con pesi condivisi per rotazione).

**La base che cambia tonalità.** Gli stessi 48 numeri degli ultimi 3, 5 e 10 secondi si confrontano con quelli di tutto ciò che c'era prima, girati di d semitoni: correlazione di croma, basso e triadi (pesi 0.20,
0.53, 0.10, 0.17). Se la canzone è salita di d, gli ultimi secondi sono la canzone di prima, spostata: log P(d) = log(0.004 · secondi · quanto d è usuale) + 6.7, 7.5 o 9 volte la differenza di
correlazione fra d e 0 (pesi imparati su 260 canzoni di training). Oltre 0.8 la memoria si gira di d e la tonalità resta sicura com'era; prima si tengono tutte e due le ipotesi. Un cambio di un semitono al ventesimo
secondo: seguito nell'87–93 % delle canzoni, con le note giuste dopo 3–6 secondi; canzoni che non cambiano: 0–0.02 cambi inventati a canzone. Quando si riparte da capo si torna alla prima
tonalità (o no: decidono i primi tre secondi). In Rescue, ultima parte un semitono più su, cantanti intonati: 66 → 87 % sulla nota giusta.

**Note.** log P(n | tonalità, che cosa suona) = log P(n | tonalità) + u(t) · Σ<sub>i</sub> [ a<sub>i</sub> c(n+i) + b<sub>i</sub> M(n−i) + d<sub>i</sub> m(n−i) ] − norma: c le classi che suonano sotto la nota, M e m le triadi; u(t) = 1.8 (1 − e<sup>−t/0.29</sup>)
perché più la nota dura più va d'accordo con l'accordo, per 0.7 perché la stessa nota viene chiesta più volte sullo stesso accordo.

**Nel filtro esatto** (NEURAL_DESIGN, sezione 3). Senza tonalità scelta il filtro sa la canzone a meno di una trasposizione: cantata un semitono sotto è la stessa canzone in un'altra tonalità. La base
toglie il dubbio. Il modello è quello senza base (il nome della tonalità, la distanza del riferimento da essa, da −3 a +3 semitoni): ogni nota j moltiplica gli stati per A<sub>j</sub>(u)<sup>0.25</sup>, quanto
va d'accordo con ciò che suonava se il riferimento è u semitoni sopra, e al momento di decidere conta P(tonalità | base) al posto di quella trovata dalla voce. Nessuna tonalità è data per certa e nessuna nota è vietata. Con la tonalità scelta dall'utente contano solo gli accordi e l'accordatura.

**Quanto vale** (`ML/zt_ml/backing_exam.py`; canzoni d'esame, sei tipi di cantante simulati, punteggio assoluto: quota del tempo sulla nota giusta). 90 canzoni comuni (45 usate) e 54 moderne (45):

| | comuni | moderne |
|---|---|---|
| nessuna tonalità | 55.2 | 53.4 |
| tonalità giusta impostata | 76.8 | 77.3 |
| base ascoltata, nessuna tonalità | **80.0** | **76.8** |
| base ascoltata e tonalità giusta | **80.4** | **79.0** |

Chi canta intonato non perde nelle canzoni comuni (91.4 → 91.5) e perde 2 punti in quelle moderne senza tonalità (91.2 → 89.2): la tonalità sentita è giusta nel 78 % dei brani dopo 40 secondi, le note della
scala nell'83 %; dopo 4 secondi 59–69 % e 67–73 %. Limiti: basi suonate da strumenti sintetici, cantanti simulati; nessuna prova d'ascolto.

## 5. ZAPTE — ZYGOTE Adaptive Pitch Trajectory Engine

Dalla 0.5.0 ogni grandezza è misurata **dalla nota che si sta cantando** (5.10), non dalla media mobile
dell'altezza: `e = p − N`, con `N` nota del tracciatore. Le regole fino alla 0.4.1 restano disponibili, identiche
bit per bit, con *Out Of Control* (5.13).

### 5.1 Scomposizione dell'altezza
`e(i) = o(i) + v(i) + m(i)`:
- `v` — vibrato (5.11): `v = a·2 Re φ`, con `a` quota di vibrato lisciata (20 ms) e `φ` fasore medio delle
  osservazioni nei 36 frame seguenti, ognuna ruotata indietro fino al frame `i` (con il lookahead il vibrato è noto
  dalla prima oscillazione; senza, è l'osservazione stessa). La rotazione usa la velocità **misurata** dai fasori
  (`arg Σ φ_k φ̄_{k−1}`, 24 frame prima e 36 dopo, entro ±0.75 Hz dalla griglia), non quella dell'osservatore più vicino, e
  con almeno 8 frame di lookahead ogni osservazione è divisa per la risposta del suo osservatore a quella velocità
  (`H(z)/H(τ)·z τ̄`, forma chiusa dei poli del 5.11): un vibrato a metà fra due osservatori torna intero, non al 95 %;
- `o` — errore di intonazione: valore in `i` della retta ai minimi quadrati su 40 ms (centrata fin dove il
  lookahead arriva) dell'altezza **privata del vibrato noto**, dentro la nota;
- `m = e − o − v` — tremolio fine.
Togliere il vibrato prima della retta conta: una retta su 40 ms non segue la curvatura di un vibrato di ±95 cent e
ne lascerebbe ±11. L'errore del corpo della nota `ō` è `o` lisciato (20 ms nei primi 60 ms, poi 80 ms).

### 5.2 Vibrato rilevato
`vibratoOn` (grafica, resintesi della velocità) quando `a > 0.5`; velocità e profondità dal fasore: `2|φ|`.

### 5.3 Target
Il target è la nota del tracciatore (5.10) o, in Rescue, la nota intesa (5.12): nessuna altra isteresi. MIDI:
*Target* = classe tenuta più vicina, *Target (Octave)* = nota tenuta esatta, *Scale* = classi tenute come maschera;
sono gli insiemi di note consentite del tracciatore. *Hold Note* congela il target.

### 5.4 Transizioni e glissati
*Quantize* — gradino con correzione completa finché il centro non è entro 30 cent dal nuovo target (max 150 ms);
*Glide* — `T(u) = T_a + (T_b − T_a) S(u; 0, 1)`; *Steps* — come Glide ma quantizzato alle note consentite.
Nelle finestre forzate `Δ = errore`.

*Natural*: fra due note la voce è lontana da entrambe. Se il movimento privo di vibrato supera 250 ct/s si cercano
l'inizio e la fine del glissato (tratto che continua nello stesso verso a più di 125 ct/s, al massimo 0.5 s):
- se la fine è **dentro il lookahead** ed è un'altra nota, l'uscita è un glissato unico e pulito
  `p_out = N_a + S(u; 0.25, 0.75)·(N_b − N_a)`, `u = (p − N_a − ē_a)/(N_b + ē_b − N_a − ē_a)`, con `ē` errore medio
  delle due note ai bordi: lascia la prima nota e atterra sulla seconda di netto, ed è a metà quando lo è la voce;
- altrimenti (Live, o scivolate più lente del lookahead) l'uscita passa da nota a nota.
Uno scivolamento che torna alla sua nota, e un'altezza che si ferma fra due note, non sono glissati: sono
sbavature e vengono corretti. Durante il glissato la correzione segue l'obiettivo senza il ritardo della risposta di
Retune: `Δ ← Δ + (g − g₋₁)` prima dell'aggiornamento 5.6, così resta da chiudere solo l'errore già aperto.

### 5.5 Tolleranza (Flex Tune), strength, gate
Errore `e = T(i) − p_c`, `p_c = N + o`. Zona di tolleranza `F` con ginocchio `K' = min(K, 2F)`:
`flex(e) = sgn(e)·{0 se |e| ≤ F − K'/2; |e| − F se |e| ≥ F + K'/2; (|e| − F + K'/2)²/(2K') altrimenti}`.
`F` si allarga fino a ×2 per note brevi note in anticipo (`S(150 ms − durata; 0, 70)`) e si riduce
con il Pitch Sustain (`F·(1 − lock·σ)`). Obiettivo:
`g = s_eff · flex(e) · S(c; 0.6 G, 1.2 G) · α_rel`, con `s_eff = s + lock·σ·(1 − s)` e
`α_rel = 1 − rp·S(80 ms − rem; 0, 80 ms)`.

### 5.6 Retune Speed: semantica rigorosa
`R` (ms) definisce la risposta della correzione del centro `Δ`:
- `R > 0` — risposta causale che raggiunge il **90 %** di un gradino dopo `R`:
  *Exponential* `Δ ← g + a(Δ − g)`, `a = exp(−Δ ln 10 / R)`; *Smooth* due poli coincidenti con
  `a = exp(−3.88972 Δ / R)` (criticamente smorzata, nessuno scatto iniziale); *Linear* pendenza
  costante `|g − Δ|/R` ricalcolata a ogni cambio di obiettivo > 25 cent (raggiunge la nota in
  esattamente `R`). Misurato: 10/50/200 ms → 7.5/47.5/197.5 ms (risoluzione 2.5 ms);
- `R = 0` — identità (`Δ = g`), correzione istantanea;
- `R < 0` — **anticipazione**: la traiettoria del target è mediata sui successivi `|R|`
  (filtro a scatola anticausale, limitato dal lookahead `Λ` della modalità):
  `Δ(i) = s·flex( (1/(n+1)) Σ_{k=0}^{n} T(i+k) − p_c(i) )`, `n = min(|R|/Δ, Λ)`.
  L'uscita rampa verso la nota successiva prima che il cantante la raggiunga e vi arriva
  esattamente all'attacco. Un tempo negativo non è una costante di tempo fisica negativa: è una
  scelta di quanto futuro usare. Live: 0 ms disponibili; Standard 20 ms; High 100 ms; Ultra 200 ms.

Durata della nota: in onset/body `R·(1 − short)`; in sustain
`R·(1 + 8·hum·σ)·(1 − 0.9·lock·σ)` (Humanize rallenta, Pitch Sustain accelera e blocca).

### 5.7 Uscita ed espressione
Con `g_v, g_m` guadagni di vibrato e tremolio (`0..2`; *Vibrato Off* ⇒ `g_v = 0`; sotto zero valgono 0), in sustain
`g_m ← g_m + ns·σ·(1 − g_m)` e `g_v ← g_v + ns·σ·(1 − g_v)·min(1, g_v)`: Natural Sustain restituisce vibrato a chi
lo ha ridotto, mai a chi lo ha spento.

Due percorsi, mescolati con `A = min(1, g_v)`:
- *vivo* `Δ + (ĝ_v v' − v) + (g_m − 1) m`, con `ĝ_v = 1` se `g_v < 1` e `g_v` altrimenti: la correzione del centro, con il
  vibrato del cantante (sotto il 100 % la riduzione la fa già la miscela: il guadagno si applica una volta sola);
- *fermo* `Φ + (ō − o − v) + (g_m − 1) m`: la nota senza alcun vibrato. `Φ` è la risposta di Retune applicata all'errore
  `ō`; quello che si muove dentro la nota è tolto subito, riconosciuto o no come vibrato.
`shift = (1 − A)·fermo + A·vivo + v_synth + h + transpose`.

Residuo di un vibrato vero di ±65 cent con Vibrato 0 % (98 registrazioni VocalSet, piano): Live ±5, Standard ±4, High ±3;
0.4.1: ±25, ±22, ±30. Con Vibrato 50 % ne resta la metà (±29–31), con 100 % 57–62 su 65–68 (il resto è la parte del vibrato
che si confonde con l'errore della nota nei primi istanti).

**Vibrato da aggiungere** (`addedVibrato`): non è un oscillatore. Profondità
`D·S(age; delay, delay + attack)·α_ril·(1 + var·(0.20 fioritura + 0.22 j_d + 0.40 w_d))`, velocità
`f·(1 − 0.08 (1 − apertura) + 0.10 finale)·(1 + var·(0.12 j_f + 0.19 w_f))`: `j` estratti per nota, `w` rumore a un polo
(250 ms, varianza unitaria, limitato a ±2), *fioritura* = crescita nei 1.5 s dopo l'attacco, *finale* = ultimi 350 ms se
il lookahead li vede (Prame 1994: i cicli finali accelerano). Con `var = 60 %` periodo e profondità variano del 5 % e
del 12 % da ciclo a ciclo; nei cantanti di VocalSet 4.6 % e 11 %. Una chiusura (nuova nota) scende con costante 45 ms:
mai uno scatto. Se il cantante ha già un vibrato e non è stato ridotto (`S(g_v; 0.4, 0.9)`), si alza `g_v` fino alla
profondità chiesta e il sintetico tace: mai due vibrati che battono. Tutto con seme fisso: un render si ripete.

Humanize: rumore deterministico (LCG con seme fisso) filtrato passa-banda 10–20 Hz, normalizzato a varianza unitaria
in `prepare()`, ampiezza `8·hum·(1 − min(1, |g_m|))` cent RMS: si aggiunge dove la micro-variazione naturale è stata tolta.

### 5.8 Formanti
Rapporto per grano `β = 2^{(F_shift + (1 − preserve)·shift)/1200}`; `preserve = 1` mantiene
l'inviluppo quando il pitch si muove, `0` lo fa seguire il pitch. Misurato (test armonico esatto,
sez. 6 del report di correzione): con preserve 100 % errore 0.8–1.5 dB rispetto all'inviluppo
preservato per ±200/±500 cent. In Live lo applica il filtro 8.4: fino alla 0.4.1 la manopola Formant in Live non
faceva nulla.

### 5.9 Percorso consonanti
`wet = S(voicing; 0.35, 0.65)` lisciato (5 ms); fuori dai tratti vocalizzati lo shift decade a 0
(5 ms) e l'uscita incrocia verso il segnale secco allineato in latenza.

### 5.10 Quale nota si sta cantando (v0.5.0) — `PitchCorrection/NoteTracker`
Cammino di costo minimo (Viterbi) sulle note consentite:
`C_i(n) = min( C_{i−1}(n), min_m C_{i−1}(m) + c·r(n, m) ) + w_i · min(|x_i − 100 n| − A_n, 300)² / (2·50²)`.
- `x` — altezza sulla griglia, meno il vibrato già noto (`hint` del 5.11): un vibrato riconosciuto non è una prova;
- `w` — `(1 + 1.5·(1 − S(|ẋ|; 200, 600)))·clamp(c/0.6, 0.25, 1)`: un'altezza che riposa dice più di una che passa;
- `c = (4 + 100·stab·…)·(0.6 nei melismi)·(fino a 0.35 nei primi 80 ms se non c'è lookahead)`: la prova richiesta;
- `r` — 1 per un semitono, 0.45 per un tono, 0.33 oltre: nessuno attraversa una quarta per sbaglio. Vale il maggiore fra
  la distanza delle note e quella percorsa davvero dalla voce: un tono non passa mai per una terza;
- `A_n` — attrazione delle note dell'accordo (Chord Gravity, fino a 50 cent). Dopo una pausa `c` scende fino a −85 %;
- **isteresi** (Stabilizer): la nota tenuta da più di 0.1 s sembra più vicina di `stab·H·(1 − S(|x − ℓ|; 14, 31))` cent
  (`H` = 40 cent, *Hysteresis*), con `ℓ` l'altezza a cui la si sta cantando (media esponenziale, 0.3 s; riparte a ogni nota
  e a ogni pausa). Finché la voce resta dove la cantava la nota resta, anche a metà fra due semitoni con un'oscillazione
  lenta di 15 cent (0.4.1: nessun cambio con Stabilizer 50–100 %; prima di questa regola la 0.5.0 ne faceva uno al
  secondo); appena la voce si sposta di 30 cent l'isteresi sparisce e la nota cambia come senza.
Un vibrato che supera la metà strada torna indietro prima di aver pagato. Con il ritardo di decodifica (il lookahead) il
cammino sa che cosa viene dopo e mette il cambio dove avviene. Il cammino è poi seguito nota per nota dall'ultima
suonata: una nota di meno di 30 ms è saltata, e con ≥ 30 ms di lookahead non si cambia mai contro il verso della voce.

Note giuste (98 registrazioni con vibrato, note entro 35 cent dal semitono), 0.4.1 → 0.5.0: Live 0.860 → 0.990, Standard
0.902 → 0.989, High 0.944 → 0.998; cambi di nota sbagliati al secondo 5.0 → 0.26, 3.3 → 0.23, 1.8 → 0.08.

**Legati lenti** (provato nella 0.6.0, non tenuto). Un passaggio legato lento di un semitono, cantato senza vibrato,
aspetta che la voce vada lontano prima di pagare il cambio. Provata una regola a metà prova (`c × 0.5`) quando la voce
**ha lasciato** la nota tenuta (entro 25 cent da essa nei 300 ms prima) e **riposa** altrove (ferma entro 12 cent per
30 ms, a più di 45 cent, senza vibrato riconosciuto). Anticipa i legati (VocalSet in Live: note oltre 50 ms 4.8 → 3.7 %;
vocadito in Standard 4.1 → 2.7 %) ma segue anche chi scivola di 50 cent dentro una nota invece di riportarlo: centri delle
note su VocalSet in Live p90 34.8 → 36.2 cent, su vocadito in Standard mediana 1.35 → 1.58, in High p90 21.3 → 24.5; con
la regola solo nel Live, sui cantanti stonati simulati più cambi dentro una nota (+0.01…0.03 al secondo). Le varianti
provate (finestra di 100–200 ms invece di 300, regola pesata da quanto il cantante appreso è stonato) riducono il costo
insieme al guadagno senza toglierlo. Non tenuta: il tracciatore resta quello della 0.5.0.

### 5.11 Osservatore del vibrato (v0.5.0) — `PitchCorrection/VibratoObserver`
Nove osservatori (4–8 Hz, passo 0.5) modellano l'altezza come costante più fasore rotante e correggono entrambi con
l'errore di predizione. I poli sono imposti: costante 12 ms, fasore 80 ms; alla velocità del vibrato il centro ha uno
zero, quindi un vibrato noto sparisce dal centro qualunque sia l'estensione. Vince l'errore minore (memoria 80 ms).
- `share` (severa) — `S(1 − E/E_gliss; 0.3, 0.7)·S(estensione; 8, 18)·S(durata; 0.4, 0.75)`: deve spiegare la voce meglio
  di un glissato semplice e deve durare (il fasore risuona anche dopo un salto, ma si spegne);
- `hint` (indulgente) — contro la nota ferma invece che contro il glissato, ma non peggio di quest'ultimo
  (`S(1 − E/E_gliss; −0.4, 0.2)`): basta a non scambiare la prima oscillazione per una nota;
- entrambe si annullano se negli ultimi 30 ms l'altezza è ferma (escursione sotto il 4–9 % dell'estensione): fra due note
  veloci la voce riposa, un vibrato mai.

### 5.12 Rescue: la nota intesa (v0.5.0) — `PitchCorrection/MelodyDecoder`
Chi stona di solito sente bene e produce male ([RESEARCH.md](RESEARCH.md), «Chi stona di solito sente bene»): canta tutto troppo alto o basso, stringe gli
intervalli, sbaglia ogni nota di una quantità diversa, e il suo riferimento interno si sposta piano. Modello di una nota
cantata `y` rispetto a quella intesa `n`:
`perno + (y − perno)·s − b = 100 n + ε`, `ε/(σ s) ~ t₃` (code larghe: anche un cantante preciso ogni tanto manca una nota).
- Stato: scarto `b` (−200…200 cent, passo 20), allargamento `s` ∈ {1, 1.15, 1.3, 1.45}, errore tipico `σ` ∈ {18, 32, 58, 100}
  cent; probabilità congiunta su 336 stati. *Perno* = media delle ultime ~24 note.
- Prima di ogni nota `b` si diffonde di 10 cent; dopo, ogni stato è pesato con `(Σ_n π(n)·t₃(…) + 0.02)^w`, `w` = durata / 0.2 s
  (≤ 1; note sotto 60 ms non insegnano).
- Prior delle note `π(n)`: profilo tonale di Krumhansl–Kessler elevato a `2κ`, `κ = min(1, 0.4 + Amount)`; note dell'accordo
  × `(1 + 4·Amount)`; scala cromatica ⇒ prior piatto. *Amount* allarga anche la credenza iniziale: scarto `30 + 50 A²` cent,
  peso degli intervalli stretti e degli errori grandi.
- Decisione: `argmax_n π(n) Σ p(b, s, σ)·t₃`, su tutto il tratto (sillaba) cantato finora più il lookahead; i primi 40 ms e i
  frame in movimento contano il 15 %. Un tratto finisce a un cambio di nota del tracciatore (che riceve l'altezza già
  *raddrizzata*), a una pausa o a un calo di livello di 6 dB che risale di 5 (una sillaba). Dentro un tratto la lettura cambia solo
  se la nuova è `1.2·(1 + 10·Hold)^{S(età; 60, 500 ms)}` volte più probabile.
- La memoria sopravvive allo stop del trasporto; *Forget Singer* la azzera. Nessun glissato naturale in Rescue: uno
  scivolamento è una ricerca della nota.

**Guida** (`rescueGuide`): il secondo ingresso è analizzato come il primo (55–1400 Hz) e seguito dal suo tracciatore. Le note
possibili diventano quelle della guida negli ultimi 80 ms e, all'inizio di una sillaba, nei prossimi 60: chi entra un poco
prima o dopo non prende la nota sbagliata. L'ottava è il multiplo di 1200 cent più vicino alla distanza media fra le
due voci (memoria 5 s, isteresi 750 cent). La guida non si sente mai.

Misure su 91 melodie vere stonate apposta (VALIDATION 8.10, Standard): quota di tempo sulla nota intesa, nota più vicina → Rescue →
con guida: scarto costante 0.724 → 0.855 → 0.962; intervalli stretti 0.628 → 0.716 → 0.962; scarsi 0.514 → 0.589 → 0.961; disperati
0.325 → 0.381 → 0.961; intonati 0.972 → 0.938 → 0.965.

**Rescue Auto** (v0.6.0, `rescueAuto`, spento di default). Ogni parte di Rescue costa a chi è intonato: senza tenuta della
sillaba 0.956, senza apprendimento 0.955, senza spinta della tonalità 0.950, con tutte 0.938 (senza Rescue 0.972). Con
*Auto* tutte e tre agiscono quanto il cantante si è dimostrato stonato:
`need = S(max(|b̄|/40, (s̄ − 1)/0.12, (σ̄ − 22)/25); 0.5, 0.95)`, con `b̄, s̄, σ̄` scarto, allargamento ed errore appresi
(medie a posteriori). La tenuta vale `1 + 3·Hold·need`, l'altezza raddrizzata `x + need·(x' − x)`, e la nota intesa
sostituisce la più vicina solo con `need ≥ 0.5` (o con la guida). Il cantante viene imparato anche a Rescue spento: la
scheda Rescue dice quanto canta calante o crescente e quanto stringe gli intervalli.

### 5.14 Sessioni salvate prima della 0.5.0 (v0.6.0) — `ZviaConfiguration::legacy041`
Una sessione che porta `pluginVersion` < 0.5.0 (o nessuna versione) si riapre con il **motore della 0.4.1**: Out Of
Control per le note, nessuna tenuta dell'ottava nell'analisi, nessuna analisi breve né formanti in Live, la regola di
giunzione e la stima della continua del Live di allora, il PSOLA di allora (correzione letta all'istante di uscita, grani sulla
griglia d'uscita anche senza voce), il pareggio di livello in Live e il filtro di Contrast/Freeze di allora
(`LegacyEnvelopeFilter`, il codice della 0.4.1). Uscita identica bit per bit al renderer della 0.4.1 in Live, Standard e High,
su voci vere e sintetiche, con Contrast. Un avviso lo dice e *USE THE NEW CORE* passa al nucleo di questa versione; la scelta
è salvata con la sessione (`legacyCore`).

### 5.13 Out Of Control (v0.5.0)
`outOfControl`: centro a media mobile, rilevamento del vibrato ad attraversamenti, isteresi e persistenza sul target,
protezione dei glissati e guadagni negativi (−100 % inverte il vibrato) esattamente come nella 0.4.1 (1656 render del
pianificatore identici bit per bit). È un effetto: i target si muovono dentro i vibrati larghi, le sbavature passano. Rescue
non agisce.

## 6. Latenza — `ZviaProcessor.cpp`, `docs/LATENCY.md`
`L = max(L_psola, D_an + Λ·hop + ⌈1.1 T0_max⌉ + hop)` per Standard/High/Ultra, dove
`D_an = k·(N_c − (W + τ_min)/2 + lag·hop)` è il ritardo d'analisi nel caso peggiore; Live:
`L = d_min + P_tip/2` del motore Live. Lag di decodifica / lookahead di correzione: Live 0/0,
Standard 4/8, High 8/40, Ultra 16/80 frame.

## 7. Risintesi

### 7.1 PSOLA — `Resynthesis/PsolaShifter.cpp` (TD-PSOLA, Moulines & Charpentier 1990)
- **Marker di analisi**: uno per periodo; posizione predetta `m_{i−1} + T0`, raffinata massimizzando
  la NCCF tra il periodo precedente e quello candidato in ±15 % di `T0` (ricerca grossolana a passo
  `fs/24 kHz`, poi a risoluzione piena e parabola sub-campione); all'inizio dei tratti vocalizzati
  o con correlazione < 0.4, ancoraggio al massimo positivo; nei tratti non vocalizzati spaziatura
  fissa di 5 ms.
- **Grani**: finestra a coseno rialzato **asimmetrica** che va dal marker precedente al successivo
  (metà sinistra `m_i − m_{i−1}`, destra `m_{i+1} − m_i`): con `r = β = 1` le metà consecutive sono
  una partizione esatta dell'unità → identità esatta (null test 238 dB).
- **Sintesi**: marker di sintesi avanzati di `(m_{i+1} − m_i)/r`; ogni marker prende il marker di
  analisi disponibile più vicino; il grano è letto in `m_i + jβ` (interpolazione cubica di
  Catmull-Rom) per `j ∈ [−left/β, right/β]` e sommato in overlap-add. L'uscita è divisa per
  `max(1, Σw)` (i grani densi del pitch verso l'alto non alzano il livello; i vuoti verso il basso
  non vengono amplificati) e i grani sono moltiplicati per `1/√r` per `r < 1` (energia con
  sovrapposizione incoerente). Misurato: shift ±700 cent entro 8 cent, livello entro 1.7 dB.
- **La catena resta sulla voce** (v0.5.0): la distanza fra due marker è limitata a `[0.25 min(T_a, T_b), 2 max(T_a, T_b)]`, lo stesso
  numero per le due metà che la condividono (prima ogni metà usava il periodo del proprio marker, e fra i 5 ms di una consonante e il
  periodo di una nota grave non coincidevano), e nei tratti senza voce il grano seguente torna sul marker di analisi
  (`avanzamento = m_{i+1} − s`). Ogni nota parte in fase con l'ingresso, quindi con il segnale secco della consonante da cui è sfumata, e senza
  correzione l'uscita è identica all'ingresso anche sulle voci vere (prima: stesso suono, spostato di una frazione di periodo).
- **La correzione di un periodo è letta su quel periodo** (v0.5.0): `r` e `β` del grano vengono dalla traccia di shift nel
  periodo che il grano ricostruisce, non all'istante di uscita del grano, che può distare mezzo periodo e più. Dentro un
  vibrato di ±80 cent a 5.8 Hz quella mezza distanza valeva 5–10 cent: con Vibrato 0 % ne restavano 9.6 (0.4.1: 10.4), ora 1.8. Se il
  punto è oltre l'ultimo frame pianificato si usa l'ultimo (mai più lontano di prima). Provata nella 0.6.0 la **media** sul
  periodo (quattro letture): toglie un po' di rumore fra le armoniche (−83.6 → −84.0 dB in media nello Standard) ma rende
  l'hard tune meno esatto (p90 3.9 → 4.0 cent, frame oltre 25 cent 1.8 → 1.9 %): non tenuta.
- I due canali condividono i marker (immagine stereo invariata).

### 7.2 Motore Live — `Resynthesis/LiveShifter.cpp`
Lettore a velocità variabile su linea di ritardo: il ritardo evolve come `d ← d + (1 − r)`; se esce
da `[d_min, d_min + P]` la testina salta di circa un periodo, scegliendo il salto in ±10 % di `P`
che massimizza la correlazione tra le due posizioni di lettura, con crossfade a coseno rialzato di
1 ms. Il limite superiore vale solo mentre il ritardo cresce (`r < 1`): con `r = 1` la testina resta dov'è e una
voce non corretta di qualunque altezza passa bit per bit (fino alla 0.4.1 saltava di un periodo sopra ~600 Hz).
Nei tratti non vocalizzati il ritardo è riportato verso la latenza dichiarata a ≤ 0.02
campioni per campione (≈ 0.7 cent, inudibile), così la latenza dichiarata è il ritardo medio reale.
Latenza ≈ `d_min + P_tip/2` (2.1–4.7 ms a 48 kHz secondo l'intervallo vocale). Il ricampionamento sposta i formanti
con il pitch: li rimette a posto il filtro d'inviluppo della sezione 8.4 (v0.5.0). L'altezza da correggere è quella
dell'audio che la testina sta per leggere (sezione 10.3, v0.5.0).

### 7.3 Che cosa perde un grano, e come si rimette (v0.8.0) — `Formants/GrainEqualiser`

PSOLA legge lo spettro di un grano di Hann lungo due periodi alle armoniche della nuova altezza. Siano `c_h` le ampiezze complesse delle armoniche della
voce **viste dalla marca** su cui il grano è centrato, `r` il rapporto d'altezza, `β` quello dei formanti. L'armonica `k` dell'uscita cade nella posizione
`p = k r/β`, misurata in armoniche dell'ingresso, e vale

```
Y_k = Σ_m c_m W(p − m),     W(v) = sinc(2v) / (1 − 4v²)     (trasformata della finestra: 1 in 0, ½ in ±½, 0 in ±1)
```

A metà fra due armoniche è `½(c_h + c_(h+1))`: arriva all'inviluppo tracciato fra le due solo se hanno la stessa fase alla marca. In una voce vera le risonanze
ritardano bande diverse di millisecondi diversi, quindi una marca che vada bene per tutte non esiste: spostandola nel periodo la distanza mediana dall'inviluppo va da 2.0 a
5.9 dB. La perdita però è **nota in forma chiusa** dalle `c_h` di quei due periodi (una sola FFT), senza guardare l'uscita:

```
ln G_k = ln E(p) − ln|Y_k|,     E: lineare nel logaritmo fra |c_h| e |c_(h+1)|,     |ln G_k| ≤ 12 dB
```

più un guadagno uguale a tutte le frequenze che conserva la potenza della voce, distribuita su un altro numero di armoniche.

- **Il fiato non perde niente** (le sue fasi sono nuove a ogni grano) e va lasciato stare. Un suono periodico a metà fra due armoniche vale esattamente la loro media; il
  quadrato della distanza da lì, diviso per la potenza attorno e mediato su nove armoniche, è 0 per una voce e ¼ per il rumore. `ln G_k` conta `1 − S(quel rapporto; 0.07, 0.17)`. Senza,
  il filtro amplificava piccoli scatti di consonante sopra 6 kHz.
- **Un filtro che si muove non deve girare fasi.** A fase minima (come in 8.3 e 8.4) ogni variazione del guadagno ruota le armoniche, e l'altezza ne risente: 0.21 → 0.30 cent mediani
  a ±50. Il filtro è quindi **a fase zero**: 249 coefficienti simmetrici con gli ultimi 25 % sfumati, una FFT per disegno invece di tre. I suoi 124 campioni di ritardo (a 48 kHz) non si aggiungono: il
  motore PSOLA lavora 124 campioni in anticipo dentro la latenza che c'era già (`PsolaShifter::setAhead`). Con questo l'errore d'altezza è quello di prima (0.19–0.21 a ±50, 0.60 e 0.58 a ±300).
- Un disegno ogni 256 campioni, per il grano che si sentirà quando il filtro sarà del tutto al suo posto (un disegno dopo) e con la correzione di quel momento; i guadagni si lisciano con τ = 12 ms. Con 3 ms il timbro è lo
  stesso (entro 0.03 dB), ma i guadagni ballano da un disegno all'altro e la voce diventa un po' meno periodica: note vere ferme e con vibrato, fotogrammi che somigliano per meno del
  97 % al periodo prima 1.37 % nella 0.7.0, 1.47 con 3 ms, 1.42 con 12 (`run_period_meter.py`). Fra 5 e 15 cent di correzione entra a poco a poco; sotto 5 il motore passa bit per bit.

Distanza mediana fra gli inviluppi (300–6000 Hz, sei brani vocadito, un passaggio), in dB. «Perfetto»: lo stesso misuratore su uno spostamento ideale.

| cent | −1200 | −700 | −300 | −100 | −50 | −20 | +20 | +50 | +100 | +300 | +700 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 0.7.0 | 1.96 | 2.01 | 1.98 | 2.02 | 1.64 | 0.97 | 0.91 | 1.66 | 1.92 | 2.51 | 2.70 |
| 0.8.0 | 1.63 | 1.50 | 1.45 | 1.40 | 1.27 | 0.83 | 0.82 | 1.38 | 1.48 | 1.92 | 2.29 |
| perfetto | 0.73 | 0.89 | 1.18 | 1.19 | 1.10 | – | – | 1.17 | 1.31 | 1.75 | 2.08 |

**La sfumatura verso l'originale.** Fino alla 0.7.0 il segnale corretto sfumava in quello secco al bordo di ogni nota, dove la voce è ancora forte: due altezze che battono. Dalla 0.5.0 i grani
tornano sulle loro marche appena la voce finisce, cioè l'uscita ridiventa l'ingresso: ora la sfumatura avviene quattro frame (10 ms) fuori dalla nota. Nei primi 10 ms di ogni tratto la perdita di periodicità scende
da 0.029 a 0.020, e 40 ms dopo la voce l'uscita è di nuovo l'ingresso (−100 dB).

Provato e non tenuto: spostare la marca verso il centro d'energia (2.9 → 2.6 dB, contro gli 0 della correzione esatta); guadagni lisciati di meno sulle variazioni grandi; per il motore Live, analisi fino a 20 kHz, giunzioni
lunghe mezzo periodo, 512 e 1024 coefficienti, inviluppo seguito da un filtro di Kalman pesato sul fiato. **Nel Live il limite è il metodo**: abbassando di una quinta ciò che esce a 2–6 kHz viene da 3–9 kHz, dove
una voce è soprattutto fiato (armoniche contro rumore: −2.6 dB anche per un ricampionamento perfetto, −8.7 dopo aver rimesso i formanti).

Vale per Standard, High e Ultra con motore Auto e Voice. Le sessioni salvate con le versioni 0.5.0–0.7.0 tengono il suono della 0.7.0, byte per byte (`ZviaConfiguration::sound070`).

### 7.6 Armonie (dopo la 0.6.0) — `Resynthesis/HarmonyVoices`
Fino a due voci in più cantano un intervallo dalla nota corretta. L'intervallo è contato in **gradi della tonalità**:
da una nota `n` (sulla griglia dei semitoni del pianificatore) si sale o si scende di `s` note della scala (una nota fuori
scala parte da dov'è), quindi una terza sopra Mi in Do maggiore è Sol (3 semitoni) e sopra Do è Mi (4); senza tonalità
(cromatico), e per ottave e unisono, valgono semitoni fissi (3ª 4, 4ª 5, 5ª 7, 6ª 9, ottava 12). Con un'accordatura
(4.1b) l'intervallo reale è `W⁻¹(g + 100 Δ) − W⁻¹(g)`, dal target accordato della voce principale a quello dell'armonia.
Lo shift della voce `v` è quello reale della voce principale più l'intervallo, più un'umanità `h`: una stonatura fissa
(`+4 h` e `−5 h` cent) e una deriva lenta (rumore filtrato a ~0.5 Hz, ±`6 h` cent). Ogni voce ha il suo motore: in
Standard, High e Ultra un PSOLA con la stessa latenza del principale (i grani tengono l'inviluppo: niente "voce da
cartone animato" sulle terze sopra); in Live il motore a ricampionamento seguito dal suo filtro dei formanti a latenza
zero, come la voce principale (7.2, 8.4). La voce suona solo dove la principale è vocalizzata (peso `wet` del percorso
consonanti), con livello e pan a potenza costante (`θ = (p + 1) π/4`, guadagni `√2 cos θ`, `√2 sin θ`: unità al centro);
si somma dopo il pareggio di livello della voce principale. Una voce spenta non lavora affatto e riparte da ferma quando
si accende; i motori (grandi) sono allocati in `prepare()`. Misurato: Mi cantato 10 cent calante, terza sopra in Do
maggiore → la voce principale a 6399.5–6399.8 cent, l'armonia a 6699.5 (Live e Standard).

## 8. Risintesi ibrida — `ZviaProcessor.cpp`, `Resynthesis/SpectralShifter`, `Resynthesis/HnmShifter`

Tre motori con lo stesso contratto (traccia F0, traccia dello shift `{Δ, β, wet}`, latenza fissa scelta in
`prepare()`), selezionati dal parametro **Engine**:

- **Voice (PSOLA)** — sez. 7.
- **Spectral (PV)**: vocoder di fase a picchi bloccati (Laroche & Dolson 1999). STFT con finestra
  `N = 2^round(log2(0.0427 · fs))` (2048 a 48 kHz), picchi e regioni d'influenza calcolati sul segnale mid e
  condivisi dai canali; ogni regione è traslata di `r = 2^(Δ/1200)` con rotazione di fase coerente. L'inviluppo
  spettrale è stimato con il *true envelope* (cepstro iterato, Röbel & Rodet 2005): con preservazione dei
  formanti l'ampiezza traslata è riportata sull'inviluppo originale campionato a `f·β`. Reset di fase ancorato
  agli attacchi (onset). Latenza minima = `N` campioni.
- **HNM (armoniche + rumore)**: ogni 2.5 ms si analizzano esattamente 3 periodi della F0 locale a ~22–24 kHz
  (F0 raffinata per frame); si sintetizza solo la differenza `d = ĥ − h` tra la parte armonica traslata e quella
  originale e la si somma all'ingresso ritardato, quindi respiro, consonanti e il contenuto sopra 8 kHz passano
  intatti e Δ = 0, β = 1 è un'identità esatta. Fase: modello sorgente-filtro (la fase del tratto vocale segue i
  formanti); armoniche rumorose modellate solo in parte; fasi della sorgente lisciate per grandi shift verso il
  basso. Latenza minima `L = D·(2·12 + H_i + ⌈1.5·1.11·fs_i/f_min⌉ + 12)`.
- **Auto (Hybrid)**: PSOLA e PV girano in parallelo; il planner calcola per frame
  `w* = 1 − smoothstep(min(c, p), 0.45, 0.75)` (c confidenza, p periodicità), lo liscia con
  `τ = 15 ms` e lo mantiene nei tratti non intonati; l'uscita è `y = (1 − w)·y_PSOLA + w·y_PV`.
  Voce pulita → PSOLA; respiro, rumore, rientri, polifonia → PV.

Tutti i motori che usano il percorso spettrale condividono una sola latenza `L ≥ N`; con HNM l'orchestratore
usa `L = D_an + Λ·hop + L_HNM`, così la traccia F0 copre già il bordo lontano di ogni finestra d'analisi.

### 8.1 Elaborazione dell'inviluppo (v0.2.0, solo percorso spettrale)

Sull'inviluppo bersaglio `T(j) = V(j/β)`:
- **Formant Contrast** κ ∈ [−1, 1]: `T'(j) = μ + (1 + κ)·(T(j) − μ)`, μ = media di T su 100 Hz – 8 kHz
  (κ = −1 inviluppo piatto, κ = +1 picchi formantici raddoppiati in dB). Misurato: dispersione dei livelli
  armonici 7.4 dB → 14.7 dB a +100 %, ≈ 0 a −100 %.
- **Formant Freeze**: `V_f` = inviluppo catturato dopo 6 frame voiced consecutivi (nota assestata); finché è
  attivo `T(j) = V_f(j/β)`, quindi `|Y| = |X|·V_f/V`: il timbro resta quello catturato. Misurato: 0.6 dB
  dall'inviluppo congelato su una vocale diversa (3.x dB da quella cantata).
- Il guadagno totale resta normalizzato (sez. 8). In Auto, se κ ≠ 0 o Freeze, il peso del motore spettrale
  è portato a 1 con τ = 50 ms. (Dalla 0.4.0 valgono anche per Voice e HNM, sezione 8.3; dalla 0.5.0 per Live, 8.4.)

### 8.2 Immagine stereo nel PSOLA (v0.2.0)

Ritardo tra i canali d = argmax della correlazione normalizzata L/R su 1024 campioni ogni 2048 (|lag| ≤ 1.5 ms,
raffinamento parabolico, accettato se il picco ≥ 0.6, lisciato con passo 0.3). I segni restano quelli del mono;
il canale c legge e posiziona i grani con offset `δ_c = ∓d/2`: `y_c(k) += w(k − s − δ_c)·x_c(m + δ_c + (k − s − δ_c)·β)`,
con una somma delle finestre per canale (ogni canale resta una partizione dell'unità, identità a shift 0).

### 8.3 Contrast e Freeze per PSOLA e HNM (v0.4.0) — `Formants/EnvelopeFilter`

FIR a fase minima variabile sull'uscita del motore. Ogni 256 campioni: LPC d'ordine 18 a ~16 kHz su 32 ms di Hann
**centrati sul campione d'ingresso che lascia la latenza** (allineato, nessuna latenza aggiunta), lag window
gaussiana di 40 Hz; inviluppo `ln E(f)` su una griglia di 512 punti a piena banda, deformato dal rapporto formantico
del motore (`E_out(f) = E_in(f/β)`); bersaglio `T = E_out` oppure l'inviluppo congelato (6 aggiornamenti voiced
consecutivi); contrasto attorno al **trend lineare in log-frequenza** su 150 Hz – 6 kHz (picchi formantici più o meno
marcati, inclinazione complessiva invariata — la stessa definizione ora usata dal motore spettrale);
`ln G = T' − E_out`, azzerato sotto 80 Hz e sopra 7.5 kHz, a energia neutra su 300 Hz – 4 kHz, limitato a −24/+18 dB;
cepstro reale ripiegato → esponenziale → 256 tappi; coefficienti interpolati campione per campione verso ogni nuovo
progetto (dalla 0.5.0; prima a gradini di 32 campioni). Spento: bypass bit-esatto.
In Auto il percorso PSOLA è filtrato e quello spettrale elabora nativamente (nessuna presa in carico forzata).

### 8.4 Formanti nel motore Live (v0.5.0) — `EnvelopeFilter::processLive`

Il ricampionamento di rapporto `r = 2^(Δ/1200)` sposta tutto l'inviluppo: `E_out(f) = E(f/r)`. Lo stesso filtro a fase
minima della 8.3 lo riporta dove chiede il rapporto formantico `β`, senza latenza:

`ln G(f) = w·[ln E(f/β) − ln E(f/r)] + (contrasto e freeze come in 8.3)`.

- **Inviluppo dalle armoniche.** Una LPC su voci acute segue le armoniche invece dei formanti (misurato: con la LPC i
  formanti restavano a 190–210 cent dal posto giusto su 300). I due periodi più recenti dell'ingresso decimato vengono
  ricampionati su 512 punti (sinc finestrato a 12 tappi, Kaiser β = 5): l'armonica `h` cade esattamente sul bin `2h` e
  la finestra di Hann tocca solo i due bin adiacenti, quindi il livello di una voce ferma non dipende da dove cade la
  finestra nel periodo. `ln E` è lineare a tratti tra le armoniche, lisciato con τ = 8 ms da un progetto al successivo;
  un'armonica conta al più 12 dB sotto la media delle vicine (parziale mancante o altezza letta un'ottava sotto, non
  una valle tra formanti).
- **Toni senza armoniche** (fischi): `w = smoothstep(10·log₁₀(Σ_{h≥2} a_h² / a_1²), −40, −28)`: non hanno formanti da
  conservare e passano invariati.
- **Piccole correzioni.** Con `κ = preserve·Δ`, sotto 20 cent il filtro è un'identità esatta e la correzione resta una
  pura linea di ritardo; da 20 a 50 cent entra con uno smoothstep. Lo spostamento residuo dei formanti è al più di
  23 cent (1.4 %), sotto la soglia di percezione. I tratti non vocalizzati non sono mai filtrati. Fino alla 0.7.0 (e nelle
  sessioni salvate allora) le soglie erano 40 e 100 cent, il residuo 46 cent (2.7 %): una correzione di 50 cent, la più comune su un
  cantante così così, lasciava i formanti quasi dove li portava l'altezza. Distanza fra gli inviluppi a ±50 cent 1.85 → 1.15 dB.
- **Nelle piccole correzioni il guadagno si calcola sulle armoniche** (v0.8.0). Quello che il ricampionamento ha spostato conta, e si conosce, solo alle armoniche che escono, `h r f₀`:
  `g_h = L(h r/β) − L(h)`, con `L` il logaritmo del livello delle armoniche; fra l'una e l'altra `ln G` è una retta. La differenza fra i due inviluppi a ogni frequenza, usata fino alla 0.7.0, salta di molti dB
  entro 30 Hz dove un'armonica sovrasta la successiva, e 256 tappi non la seguono: su un basso con la terza armonica 45 dB sopra la quarta (VocalSet), −50 cent alzavano la terza di 2.5 dB rispetto alle prime
  due (ora 0.4), e un tracker la prendeva per la nota. `L(p)` fra due armoniche è una cubica monotona (Fritsch, Carlson 1980): sale e scende solo dove salgono e scendono i livelli, ed è tonda in cima, come una
  risonanza; a segmenti crederebbe che la voce cada di 4 dB a 30 Hz dalla cima. Vale per spostamenti da rimettere fino a 50 cent, a 150 è di nuovo il calcolo di sempre, che nelle trasposizioni larghe è più
  pulito (−300 cent, fotogrammi irregolari 7.3 % contro 8.2). Errore di altezza vero (misuratore a rapporti, sotto) a ±50 cent 0.17 → 0.19 cent, a ±100 0.37 → 0.28.
- **Intonazione.** Un filtro che cambia ruota la fase di ogni armonica: `Δφ_h` in un hop `T` sposta la sua frequenza di
  `Δφ_h/(2π h f T)`. La media pesata con `a_h² h²` (il peso con cui le armoniche fissano il periodo della forma d'onda)
  è lo scarto d'altezza che il filtro introdurrebbe: il rapporto di lettura viene moltiplicato per il suo inverso.
- **Livello, continua e silenzio** (v0.6.0). Ogni progetto conserva da sé la potenza delle armoniche
  (`Σ a_h² G²(h f) = Σ a_h²`, entro ±8.7 dB) con lo stesso guadagno a tutte le frequenze: un livello, che non ruota la fase
  di nessuna armonica. La parte sotto 20 Hz (SVF del secondo ordine) aggira il filtro e il pareggio lento della sezione 9,
  quindi la continua passa esatta. Quell'SVF lascia però passare la fondamentale di una voce a −40 dB: dopo uno stop netto
  risuonava per ~35 ms a −41…−66 dBFS. Ora, dopo 32 campioni (a 48 kHz) di **silenzio digitale** su tutti i canali, la parte
  sotto 20 Hz si spegne in 1 ms e l'SVF riparte da fermo: l'uscita finisce con i tappi del filtro, al più 7 ms dopo il
  ritardo del motore, poi zero esatto. Un segnale che non è esattamente zero non cambia.
  Provato e scartato nella 0.6.0: tutto il segnale nel filtro, ogni progetto con la continua esatta (pareggio solo dove il
  filtro lavora, somma dei tappi corretta con una Hann larga) e niente pareggio lento. Un guadagno che a ogni progetto cambia
  in una banda sola ruota la fase delle armoniche (fase minima: trasformata di Hilbert del logaritmo del modulo; la rampa a
  6–7.5 kHz pesa di più sulle armoniche forti fra 1 e 3 kHz): sul vibrato tenuto il misuratore contava più scatti (0.41 →
  0.48 al secondo) e più cambi di nota (0.38 → 0.45). Lisciato nel tempo (τ = 40 ms) gli scatti tornavano quelli della 0.5.0
  ma lo scarto di livello nelle trasposizioni si allargava (fino a +1.23 dB invece di +0.89); lo stesso guadagno a tutte le
  frequenze toglieva gli scatti ma faceva uscire la continua con guadagno `e^m` (±15–20 % a ±500 cent); confrontare le fasi
  del progetto vecchio e nuovo alla stessa frequenza nella compensazione dell'intonazione dava guadagni e perdite misti.
- Progetto ogni 256 campioni, coefficienti interpolati campione per campione, dissolvenza verso l'identità in un hop.
  Progettare ogni 512 campioni allarga lo scarto dell'inviluppo (2.33 → 2.55 dB) e i salti di livello: resta 256.
- **Calcolo** (v0.6.0). I tre passi del cepstrum e i livelli delle armoniche sono FFT di sequenze reali (`RealFft`: una
  FFT complessa di N/2 punti, tabelle per stadio); i tappi e l'interpolazione sono in float con AVX2 + FMA (SSE2 dove non
  c'è, −140 dB dalla doppia precisione); `exp` del logaritmo dello spettro e del pareggio sono vettoriali, e così il
  ricampionatore a 12 tappi. Circa il 60 % di cicli in meno a parità di uscita.

Misurato su canto reale trasposto di ±300 cent (vocadito): formanti a 300 cent dal posto giusto → **entro 20**
(Standard: 11), distanza dall'inviluppo originale 6.2–6.7 → 2.2–2.4 dB (Standard 2.1–2.6).

**Quanto è precisa la trasposizione** (v0.6.0, `run_transposition_meter.py`). Un tracker d'altezza sull'uscita legge
un'altezza diversa quando cambia l'inviluppo, anche attraverso un EQ fisso, che un'altezza non può spostarla: ±12 dB
di EQ statico sull'uscita di un ricampionatore puro portano lo "scarto di shift" di `run_real_output_benchmark.py` da
0.76 a 1.23 cent, quanto il filtro dei formanti. Il misuratore a rapporti trova ogni armonica chiara dell'ingresso
nell'uscita (1–8, entrambe 20 dB sopra l'intorno) e prende la mediana dei rapporti di frequenza, senza pesi di livello:
lo stesso EQ non lo sposta (0.40 → 0.40 cent). Con questo, sulle stesse registrazioni: formanti che seguono l'altezza
(0.4.1) 0.40 / 0.41 cent mediani a +300 / −300; Live con i formanti al loro posto 0.60 / 0.65; Standard (PSOLA, che i
formanti li tiene da sempre) 0.73 / 0.84 contro 0.38 / 0.43 senza. Su note ferme sintetiche l'errore è 0.000 cent con
e senza filtro: il resto è il prezzo di tenere fermi i formanti mentre l'altezza si muove (le armoniche cambiano livello
attraversandoli, come in una voce vera), e il Live lo paga meno dello Standard. Hop più corto, lisciatura più lunga o
filtro tenuto fermo finché l'inviluppo non cambia non lo riducono; la compensazione della fase (`trim`) serve
nell'hard tune (senza, 0.80 → 0.91 cent mediani su vocadito) e resta.

## 9. Condizionamento dell'ingresso e integrità dell'uscita

- Analisi: passa-alto Butterworth del 2° ordine a 30 Hz sul segnale mono prima del decimatore (il DC puro
  non è più "intonato").
- DC sul percorso audio: per canale `ĉ[n] = LP₄(x[n])` (due SVF TPT in cascata, 3 Hz, Q 0.5412 e 1.3066);
  i motori ricevono solo `x − ĉ`; `ĉ` ritardato di `L` campioni viene risommato al ramo dry e al ramo wet.
  Un offset non viene quindi modulato dalle finestre (niente ronzio verso il basso) e dry/bypass restano esatti.
  In Live la stima non serve (una linea di ritardo lascia passare la continua) e dalla 0.5.0 non è usata.
- Livello: energie esponenziali (τ = 200 ms, solo nei frame voiced) `E_d` del dry AC e `E_w` del wet AC,
  `g* = clamp(√((E_d+ε)/(E_w+ε)), 0.708, 1.413)`, `g` lisciato con τ = 50 ms e applicato al wet AC. In Live la parte sotto
  20 Hz che aggira il filtro dei formanti resta a guadagno 1 (8.4). Provato nella 0.6.0 senza pareggio in Live: lo scarto
  di livello di una voce trasposta di ±300 cent si allargava (massimo +0.89 → +1.14 dB; scartato).
- Campioni non numerici (NaN, ±∞; v0.6.0): proseguono l'ultimo campione buono e si spengono (×0.995 per campione a 48 kHz,
  −40 dB in ~20 ms). Un campione isolato non cambia l'uscita se non nei millisecondi attorno; in Live il motore può però
  giuntare su un altro periodo (la 0.5.0 li faceva diventare zeri, che lo spostavano più spesso: residuo dopo
  l'allineamento −46 → −57 dB a +500 cent, −41 → −48 dB a −300).

### 9.1 Limitatore true-peak (v0.4.0)

Ogni percorso (elaborato e bypass) è ritardato di `D = L_a − 1 + T/2 = 31` campioni (`L_a = 24`, `T = 16` tappi per
fase), sempre, anche a limitatore spento: la latenza riportata è `L_motore + 31`. Picco vero del campione `j`:
`p_j = max(|y_j|, |ŷ_{j+1/4}|, |ŷ_{j+1/2}|, |ŷ_{j+3/4}|)` con interpolatori 4× a seno cardinale finestrato (Blackman su
±8.5 campioni, guadagno DC unitario per fase), massimo sui canali. Guadagno richiesto `r_j = min(1, C/p_j)`;
`h_j = min_{i<L_a} r_{j−i}`; `a_j = (1/L_a) Σ_{i<L_a} h_{j−i}` (rampa d'attacco che raggiunge `r` esattamente sul picco: ogni
campione d'uscita riceve un guadagno ≤ il proprio requisito); rilascio a un polo di 50 ms; applicato al campione
`j − (L_a − 1)`. Se nessun picco vero supera `C`, `g ≡ 1` e l'uscita è identica bit per bit (ritardata).

## 10. Robustezza dell'analisi — `PitchAnalyzer.cpp`

- **Sopra l'intervallo**: se esiste un dip della CMNDF in `[τ_min/2, τ_min)` con `d' < 0.15`,
  `d' ≤ min_{[τ_min,τ_max]} d' + 0.03` e `S(fs/τ) ≥ S(fs/2τ)` (evidenza spettrale), il periodo vero è più corto
  del minimo consentito: frame *out of range*, voicing 0, nessuna correzione.
- **Inter-armonico**: per la decisione `f` si misura `IHR = Σ h^-½ A((h−½)f) / Σ h^-½ A(hf)`; se `f ≥ 2·f_min`
  (dove lo spettro risolve mezza spaziatura armonica) il voicing è moltiplicato per `1 − smoothstep(IHR, 0.65, 0.9)`.
- **Polifonia**: (a) fondamentale assente con armoniche h3–h8 sparse (< 60 % presenti: terze, seste) oppure
  (b) per `f ≥ 2.2·f_min` almeno due picchi (o uno a ≥ 0.8) a ≥ 0.5 dell'armonica più forte fuori dai lobi delle
  armoniche di `f`: frame polifonico, voicing × 0.15, nessuna correzione. (c) Quinte (2:3) e quarte (3:4), v0.3.0:
  fondamentale assente, h5 e h7 assenti e almeno tre tra h2, h3, h4, h6, h8 presenti.
- **Fonazione** (sez. 4.6): `HNR = 10 log10(p/(1−p))`, `H1−H2 = 40 log10(A(f)/A(2f))` (A = √|X|).
  Fry: `f < 85 Hz` e periodi irregolari (p < 0.8 o salto di periodo > 8 %) → mai corretto; breathy: HNR < 12 dB;
  testa/falsetto: H1−H2 > 8 dB; altrimenti modale.

### 10.1 Multi-F0, accordi e cori (v0.4.0) — `PitchDetection/PolyphonyAnalyzer`

Ogni ~10 ms su 2048 campioni del segnale d'analisi (~85 ms): `Y = max(0, √|X| − media locale ±100 Hz)`; salienza
`s(f) = Σ_m (f + 27)/(m f + 320)·max Y` vicino a `m f` su una griglia di 1/8 di semitono (Klapuri 2006); stima iterativa
con cancellazione per **levigatezza spettrale** (si sottrae solo l'ampiezza attesa dalla media delle armoniche vicine).
Una F0 ulteriore è una nota se: salienza ≥ 0.35 della prima; nuova classe d'altezza; non in rapporto intero con la
principale (componente subarmonica); non 3/2 o 5/2 della principale con energia a f/2 (raddoppio di periodo); non eco
(una nota che era principale negli ultimi 1.5 s con salienza ora < 0.6 di allora: coda di riverbero o legato); 3 delle
prime 6 armoniche presenti nel residuo. **Toni puri** (sintesi sinusoidale, fischi): picchi entro 20 dB dal bin più
forte senza armoniche proprie (nulla sopra −50 dB a 2f e 3f) e senza un tono più grave di cui siano armonica (nulla
sopra −20 dB a f/2 … f/6); se il picco più forte del frame è un tono puro, due o più toni puri di classi diverse sono un
accordo qualunque subarmonica comune suggeriscano (una voce su quella subarmonica avrebbe più parziali, e la parziale
più forte di una voce ha sempre armoniche; il rumore non passa: ha energia a 2f e 3f).

Stato di accordo: frame con periodicità ≥ 0.3, stesso accordo (≥ 2 classi in comune) per 15 analisi, acceso solo se
una nota concorda con la F0 seguita dall'analizzatore (miglior candidato o YIN; non richiesto per i toni puri); un
accordo confermato resiste alle analisi a una nota salvo voce singola pulita (periodicità ≥ 0.85). Accordo → frame non
correggibile. Le regole d'intervallo (fondamentale mancante) valgono come conferma (≥ 2 note nel multi-F0, 100 ms di
persistenza) e richiedono un'armonica dispari; la regola della seconda serie armonica è disattivata (scattava sulle
code di riverbero).

**Coro all'unisono**: per le parziali 4–10 sopra 800 Hz che esistono davvero (picco sopra la media locale dello
spettro compresso, entro 50 dB dal bin più forte), spread in eccesso rispetto al lobo della finestra; media su 20
analisi > 12 cent con centroide fermo (< metà dello spread; il vibrato muove il centroide) → frame al motore spettrale
in Auto, correzione mantenuta. Senza il test di presenza un tono puro passava per un coro (lobi laterali fermi).

**Regola inter-armonica** (bit 2): ogni decisione ≥ 2× il minimo dell'intervallo con energia tra le armoniche pari a
quella sulle armoniche (IHR) perde il voicing, `v ← v·(1 − smoothstep(IHR, 0.5, 0.8))`: respiri, consonanti e rumore
letti come altezza, note sotto l'intervallo agganciate a un'armonica formantica, accordi. Dalla 0.4.1 non si applica
dove il contesto dice voce (sezione 10.2).

Calibrazione contro i dati reali (ablazione regola per regola con `Research/Python/ablate_checks.py`, renderer della
0.3.0 ricompilato dal tag per il confronto; tabella completa in VALIDATION 8.8): sul canto (vocadito) la 0.4.0 supera la
0.3.0 in RPA, VR e falsi allarmi; sul parlato (PTDB-TUG) riduce falsi allarmi, errori d'ottava e frame corretti con
un'altezza sbagliata, con una recall leggermente inferiore.

### 10.2 Contesto della voce e correzione d'ottava (v0.4.1) — `PitchAnalyzer::emit`

Per ogni frame deciso (candidato `f` del percorso di Viterbi, livello `L`):

- **picco della voce** `P`: attacco istantaneo sui frame con periodicità > 0.6, decadimento 4 dB/s; `L̂ = L − P`;
- **registro della voce** `R`: media a 1 s di `log2 f` sui frame voiced con confidenza > 0.9 (confidenza calcolata senza
  la regola inter-armonica); media cumulativa finché non raggiunge la costante di 1 s, usato solo dopo 50 ms di voce
  sicura (un falso allarme prima dell'attacco non lo tiene un'ottava lontano dalla voce); `ΔR = |log2 f − R|`;
- `IHR₃`: rapporto inter-armonico sulle sole armoniche 1–3 (la *barra di voce* delle consonanti sonore resta pulita anche
  quando la frizione riempie le bande alte); `ZCR`: passaggi per lo zero per campione del frame d'analisi;
- `H½ = Σ_{h≤4} A((h−½)f, ±1 bin) / Σ_{h≤4} ½·[A((h−¼)f) + A((h−¾)f)]`: picchi a metà strada tra le armoniche rispetto alle
  valli a un quarto. Una voce un'ottava sotto la decisione li produce (sono le sue armoniche dispari), il rumore no.

**La regola inter-armonica non si applica** se `ΔR < 0.9` ottave e vale almeno una condizione:

1. *vicino chiaro*: uno dei 4 frame precedenti (già decisi) o dei 4 successivi (percorso di Viterbi corrente, quanti ne
   consente il ritardo: nessuno in Live) ha voicing ≥ 0.8 senza la regola, `IHR < 0.6` e altezza entro 150 cent;
2. *prolungamento*: il frame precedente è voiced, `IHR₃ < 0.9`, `L̂ > −32 dB`, `f` non a un'ottava (±150 cent) dalla F0
   dominante della finestra lunga;
3. *inizio*: il frame precedente non è voiced, `IHR₃ < 0.65`, `L̂ > −18 dB`, `ZCR < 0.12`, stessa esclusione d'ottava
   (soglie severe perché respiri e rumori non guadagnino frammenti voiced isolati).

**Rifiuti** (`voicing × 0.15`): `L̂ < −32 dB`, `IHR₃ > 0.1` e `ZCR > 0.05` (respiri e rumore di fondo molto sotto la voce);
confidenza < 0.8, `ΔR > 1` ottava e `IHR₃ > 0.45` (decisioni incerte fuori dal registro), salvo la discesa di fine
frase: sotto il registro, `L̂ > −15 dB`, periodicità > 0.8 e `f` non a un'ottava dalla F0 dominante (un errore d'ottava in
giù ha lo stesso aspetto); confidenza < 0.6, `IHR₃ > 0.6` e `f` a un'ottava dalla F0 dominante (errori d'ottava).

**Correzione d'ottava**: un frame voiced con `H½ > 2.5`, `IHR₃ > 0.3` e `f/2 ≥ f_min` viene deciso a `f/2`. Isteresi: se il
frame precedente è stato corretto e la decisione è entro 100 cent dalla sua, bastano `H½ > 1.8` e `IHR₃ > 0.2`, così
l'altezza non sfarfalla tra due ottave (per un correttore è peggio di un errore d'ottava stabile).

Le soglie sono state scelte su vocadito e su un ottavo di PTDB-TUG; la verifica è sui restanti 4128 file di PTDB-TUG, su
VocalSet e con i ritardi di Live e High (VALIDATION 8.9). Bit di ablazione: 256 contesto, 512 correzione d'ottava
(`PitchAnalyzerSettings::checks`, predefinito 783 fino alla 0.4.1).

### 10.3 Altezza dell'audio in uscita in Live (v0.5.0) — `PitchAnalyzer::trackNow`

La decisione (voicing, ottava) ha bisogno di una finestra lunga quanto la nota più grave dell'intervallo, centrata
~20 ms prima del campione più recente; il motore Live legge invece 1–10 ms nel passato. Correggere con quella decisione
applicava a ogni istante la correzione di 15–20 ms prima. Presa la decisione, una seconda misura guarda solo i
campioni più recenti:

- finestra di un numero intero di periodi della nota decisa (uno, o quanti ne servono per 2 ms), con l'ultimo campione
  pesato per la frazione: su una voce ferma contiene sempre la stessa parte della forma d'onda e la stima non ondeggia;
- funzione differenza normalizzata `d(τ) = 1 − 2Σx_j x_{j+τ}/Σ(x_j² + x_{j+τ}²)` entro ±2.5 semitoni dalla decisione,
  costo di continuità 0.0004 per cent, minimo parabolico; la stima descrive l'istante `(W − 1 + τ)/2` prima del
  campione più recente;
- pendenza ai minimi quadrati sugli ultimi 3 frame e previsione `c + pendenza·(età − bersaglio)`, dove il bersaglio è
  il ritardo attuale della testina meno mezzo hop. La parte prevista è limitata a ±12 cent: basta a vibrato e glissati,
  mentre su un salto di nota una previsione libera supera l'arrivo di decine di cent per 1–2 frame, proprio dove il
  correttore sceglie il bersaglio;
- la previsione sostituisce la decisione in proporzione alla periodicità della finestra corta
  (`smoothstep(1 − d, 0.5, 0.8)`); un salto oltre 150 cent azzera la storia.

Voicing, ottava e confidenza restano quelli della decisione; lo Studio cattura l'analisi originale con i suoi istanti.
La latenza dichiarata non cambia. Hard tune su canto reale, scarto dal semitono: vocadito 9.3 → 1.1 cent (frame stabili)
e 14.0 → 2.1 (tutti); VocalSet, mai usato per la taratura, 11.2 → 0.8 e 19.9 → 1.7.

### 10.4 Tenuta dell'ottava nei raddoppi di periodo (v0.5.0) — `PitchAnalyzer::holdOctave`

Quasi tutti gli errori d'ottava rimasti sul canto erano verso il basso (1045 frame su 1104 su vocadito): per qualche
decina di ms la voce raddoppia il periodo (creak, attacchi ruvidi, code di nota) e la forma d'onda si ripete davvero
due volte più lentamente, mentre la nota continua. L'evidenza spettrale del singolo frame non basta; serve il contesto.

I frame voiced continui (salti < 150 cent, pause ≤ 100 ms) formano una *corsa*. La decisione `f` viene portata a `2f`
solo nelle corse iniziate con un salto di −1200 ± 150 cent (la tenuta può iniziare nei primi 13 frame) o con un attacco
dopo almeno 20 ms di pausa (primi 4 frame), e solo se valgono tutte:

| condizione | salto d'ottava | attacco | per restare |
|---|---|---|---|
| F0 dominante della finestra lunga (85 ms) entro 150 cent da `2f` | sì | sì | sì |
| distanza dal registro della voce `ΔR` (ottave) | > 0.5 | 0.7–1.5 | > 0.3 |
| `IHR₃` (energia tra le prime armoniche) | > 0.2 | > 0.3 | > 0.15 |
| `H½` (sezione 10.2) | < 2 | < 1.5 | < 2 |
| forza dell'ottava alta `U = ρ(τ/2) − D/15` | > 1.0 (0.6) | > 1.0 (0.6) | > 0.7 (—) |

`ρ(τ/2)` è la correlazione normalizzata a mezzo periodo (±4 %), `D` il rapporto in dB tra le armoniche dispari
(1, 3, 5) e pari (2, 4, 6) di `f`: più il raddoppio è debole, più `U` è alto. Tra parentesi le soglie mentre la voce
**tiene le note**: quota (media a 2 s) dei frame i cui ultimi 100 ms stanno entro un semitono, > 0.4. Una nota tenuta
continua anche attraverso un raddoppio forte; nel parlato un raddoppio forte è davvero un creak un'ottava sotto
(il riferimento di PTDB-TUG è il laringografo). Persa una condizione, la corsa resta com'è letta fino alla fine: niente
sfarfallio. Voicing, confidenza e registro non cambiano mai (il registro usa la decisione prima della tenuta).

Un salto d'ottava vero è seguito in 14–16 ms invece di 1–2 (la finestra lunga deve spostarsi sulla nuova nota).

**Varianti scartate**: tenere l'ottava senza la forza `U` (832 errori corretti sul canto, ma parlato peggiore: −855
frame giusti su tutto PTDB-TUG, quasi tutti di una sola voce molto creaky); usare in High e Ultra il ritorno
all'ottava alta già visibile nel lookahead (+40 frame sul canto, meno margine sul parlato: metà dei tratti che
ritornano sono raddoppi veri per il laringografo). Bit di ablazione 1024 (`checks` predefinito 1807).

## 11. ZAPTE v2 — estensioni

- **Strategie**: Classic (Classic, Hard Tune, Robot: velocità e vibrato accoppiati, si corregge il pitch
  istantaneo), Manual (nessun adattamento automatico alla durata), Decoupled (tutte le altre modalità).
- **Melisma**: ≥ 3 cambi di nota in 600 ms; dentro un melisma la prova richiesta per cambiare nota × 0.6, retune × 0.4.
- **Onset**: con lookahead il target nasce dal cammino, che vede la parte stabile della nota; nei primi 80 ms `scoopKeep = H·Expressiveness·(1 − age/80 ms)·smoothstep(|x − T|, 20, 60)`.
- **Humanize** come somma di componenti: Naturalness (note lunghe più morbide e tolleranza fino a 12 cent),
  Expressiveness (scoop mantenuti), Pitch Variation (micro-variazione 10–20 Hz solo dove manca), Transition
  Humanize (overshoot del 13 % dell'intervallo con picco a ~107 ms, Saitou et al. 2005).
- **Dynamic Flex**: tolleranza `+ D·(8·(1−c) + 10·[nota non stabile nella triade/accordo])`.
- **Accordi**: contesto da MIDI tenuto (MIDI Mode Off) o manuale; le note dell'accordo attraggono le altezze
  intermedie fino a 50 cent·Gravity.
- **Vibrato**: rate naturale riscalato (stessa ampiezza istantanea, fase avanzata a scala·rate), sincronizzazione al tempo dell'host `f = BPM/60 · cicli per battuta`.
- **MIDI**: filtro di canale, velocity → forza nelle modalità Target, note virtuali dalla tastiera.

## 12. Pitch Editing Studio — `Studio/StudioModel`, `Studio/StudioPlan`

- **Cattura**: ogni frame d'analisi `(t_host, cents, confidenza, livello, voiced)` mentre l'host suona; `t_host`
  da una `TimelineMap` (una voce per tratto continuo di trasporto: salti, loop e stop creano una nuova voce) che
  converte il campione d'ingresso in secondi dell'host. Griglia a 5 ms; una nuova cattura sostituisce lo stesso tratto.
- **Segmentazione**: tratti voiced (buchi ≤ 30 ms colmati); centro = mediana ±30 ms poi media ±90 ms; nuova nota
  quando il centro resta > 0.75 semitoni dalla nota corrente per 60 ms (taglio riportato al bordo di ±0.5
  semitoni, semitono della nuova nota dalla mediana dei 200 ms successivi); frammenti < 40 ms uniti; vicini sullo
  stesso semitono (|Δ mediana| < 50 cent) uniti; altezza originale = mediana del corpo (15 % tagliato ai bordi).
- **Edit per nota**: target, strength (quantizzazione selettiva), drift, vibrato (−1…2), tempo di transizione,
  onset, bypass; split, merge, curve disegnate che sostituiscono il loro intervallo; 200 passi di undo/redo.
- **READ TAKE** (v0.8.0, `Studio/StudioReader`): in un thread a parte la griglia ripassa nel motore dal vivo, che la taglia in tratti come fa mentre si canta (`CorrectionPlanner::setStretchLog`): sono i tratti su cui
  le reti sono state allenate. `TakeReader` li legge tutti insieme, prima e dopo, con la base se era stata catturata (croma e basso ogni 50 ms, `StudioModel::TrackCell`). Una nota dello
  Studio si divide solo dove i suoi tratti volevano essere note diverse, di almeno 60 ms. Nel piano una nota letta non è una modifica: dice al motore quale nota è (`NoteOverride::meantBy`) e tutto il
  resto resta alle manopole. Il motore cambia nota un po' prima o dopo il taglio dello Studio: attorno ai tagli (60 ms) decide l'altezza che sente. Una canzone di quattro minuti: circa un secondo;
- **Piano**: solo le note editate, quelle lette e le curve, in un `SnapshotBuffer` (triplo buffer senza copia per il lettore).
  Per ogni frame il motore chiede `query(t_host)`: curva (vince) → uscita = curva; nota → target forzato,
  tolleranza 0, `s' = s + drift·body·(1 − s)`, retune = transizione, vibrato = gain della nota, onset per nota;
  bypass → correzione 0. Le note non editate restano al motore in tempo reale.
- **Timeline delle tonalità**: ensemble di tonalità su finestre di 8 s ogni secondo, note pesate per la
  sovrapposizione; finestre confidenti unite in segmenti.

## 13. Calibrazione della voce — `Analysis/VoiceCalibration.h`

Su N secondi di frame voiced con confidenza ≥ 0.6: istogramma a 10 cent → percentili 5/50/95 (range e altezza
tipica), intervallo di ricerca suggerito `[P5 − 5 semitoni, P95 + 7 semitoni]`, intonazione = mediana
`|centro − nota più vicina|`, vibrato (rate, profondità, quota di tempo), brillantezza (inviluppo > 2 kHz meno
< 1 kHz), F1/F2 medi pesati per la confidenza.
