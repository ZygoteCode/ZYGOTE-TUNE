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
lookahead), velocità del centro `v_c = (p_c(i) − p_c(i−4)) / 4Δ`. Fasi: *onset* (`age < 40 ms`),
*release* (`rem < 80 ms`), *sustain* (`age ≥ soglia di sustain`), *transition* (`|v_c| > 300 ct/s`),
altrimenti *body*. Fattore di sustain `σ = S(age; thr, thr + 300 ms)`.

## 4. Contesto armonico (ZHCE)

### 4.1 Scale — `HarmonicContext/Scales.h`
Ogni scala è un insieme di 12 bit relativo alla tonica (26 scale documentate + Custom). Maschera
assoluta: rotazione a sinistra della tonica. Nota consentita più vicina: ricerca su `n0 ± 7`
semitoni della griglia `100 n + o`.

### 4.2 Auto Key — `HarmonicContext/KeyDetector.cpp`
Istogramma delle classi di altezza `h[pc] += Δ·c` per i frame in fase body/sustain con `c > 0.5`
(classe = nota più vicina al centro), con memoria esponenziale `τ = 40 s`. Per ognuna delle 24
tonalità, correlazione di Pearson con tre profili (Krumhansl–Kessler 1982, Temperley–Kostka–Payne,
Aarden–Essen, valori come in music21); punteggio = media; posteriore = softmax con temperatura
0.04 (scelta non calibrata). Tonalità dichiarata solo se `p₁ ≥ 0.6`, margine `≥ 0.15` sulla migliore
tonalità **non imparentata** (quinta, relativa, parallela escluse) e almeno 16 note; altrimenti la
GUI mostra le tre alternative come ambigue.

## 5. ZAPTE — ZYGOTE Adaptive Pitch Trajectory Engine

### 5.1 Centro e scomposizione espressiva
Centro `p_c(i)` = media dei frame vocalizzati entro un periodo di vibrato (`2·h + 1` frame,
`h = round(0.5/f_v · 1/Δ)`, 8 frame se non c'è vibrato), centrata quanto il lookahead consente, senza
attraversare pause e scartando frame oltre `2.2·d_v + 40` cent (60 cent senza vibrato). Deviazione
`d = p − p_c`; componente di vibrato `v` = deviazione lisciata su ±1/24 s (taglia il fine tremolio
sopra ~12 Hz) quando il vibrato è rilevato, altrimenti 0; residuo micro `m = d − v`.

### 5.2 Rilevamento del vibrato
Su `p − p_slow` (centro lento ±125 ms, indipendente dalla decisione sul vibrato stesso) negli
ultimi 0.6 s del tratto: attraversamenti con isteresi ±4 cent; vibrato se frequenza 4–8.5 Hz,
ampiezza `√(2·mean(d²)) ≥ 15` cent, almeno 4 attraversamenti (2 cicli) e regolarità
(dev. std/media dei semiperiodi) < 0.4; mantenuto finché 3.5–9 Hz e ≥ 10 cent.

### 5.3 Target e Note Stabilizer
Candidato `T* = nota consentita più vicina a p_c` (a `p` istantaneo nei primi 20 ms). Cambio di
target solo se `p_c` supera il confine tra le due note di `H = 40·stab` cent per più di
`P = 60 ms·stab`, oppure se il salto istantaneo supera `150 + H` cent per 2 frame; nessun cambio se
la confidenza è sotto metà della soglia di confidenza. MIDI: *Target* = classe tenuta più vicina,
*Target (Octave)* = nota tenuta esatta, *Scale* = classi tenute come maschera.

### 5.4 Traiettoria del target e transizioni
Al cambio di nota (`T_a → T_b` al frame `b`), con `u = (i − b)Δ / t_tr`:
*Natural* — target a gradino, ma correzione ridotta da `1 − S(|v_c|; 300, 1200)` (il glissando del
cantante passa); *Quantize* — gradino con correzione completa finché il centro non è entro 30 cent
dal nuovo target (max 150 ms); *Glide* — `T(u) = T_a + (T_b − T_a) S(u; 0, 1)`; *Steps* — come Glide
ma quantizzato alle note consentite (scala elettronica). Nelle finestre forzate `Δ = errore`.

### 5.5 Tolleranza (Flex Tune), strength, gate
Errore `e = T(i) − p_c`. Zona di tolleranza `F` con ginocchio `K' = min(K, 2F)`:
`flex(e) = sgn(e)·{0 se |e| ≤ F − K'/2; |e| − F se |e| ≥ F + K'/2; (|e| − F + K'/2)²/(2K') altrimenti}`.
`F` si allarga fino a ×2 per note brevi note in anticipo (`S(150 ms − durata; 0, 70)`) e si riduce
con il Pitch Sustain (`F·(1 − lock·σ)`). Obiettivo:
`g = s_eff · flex(e) · S(c; 0.6 G, 1.2 G) · α_tr · α_rel`, con `s_eff = s + lock·σ·(1 − s)` e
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

### 5.7 Uscita, espressione, humanize, vibrato artificiale
`p_out = p_c + Δ + g_v v + g_m m + v_synth + h + transpose`, `shift = p_out − p`.
`g_v, g_m ∈ [−1, 2]` (1 mantiene, 0 rimuove, −1 inverte, 2 raddoppia), indipendenti da `R`;
in sustain `g ← g + ns·σ·(1 − g)` (Natural Sustain). Humanize: rumore deterministico (LCG con seme
fisso) filtrato passa-banda 10–20 Hz (differenza di due passa-basso a un polo), normalizzato a
varianza unitaria in `prepare()`, ampiezza `8·hum·(1 − min(1, |g_m|))` cent RMS — si aggiunge dove la
micro-variazione naturale è stata tolta. Vibrato artificiale: `D·(1 + 0.25 var·j_d)·env·shape(φ)`,
`φ += 2π f (1 + 0.12 var·j_f) Δ`, `env = S(age; delay, delay + attack)·(1 − S(80 ms − rem))`, forme
seno / triangolo / quadra morbida (`tanh(4 sin φ)/tanh 4`); `j_f, j_d` estratti per nota dallo stesso
generatore con seme (riproducibile).

### 5.8 Formanti
Rapporto per grano `β = 2^{(F_shift + (1 − preserve)·shift)/1200}`; `preserve = 1` mantiene
l'inviluppo quando il pitch si muove, `0` lo fa seguire il pitch. Misurato (test armonico esatto,
sez. 6 del report di correzione): con preserve 100 % errore 0.8–1.5 dB rispetto all'inviluppo
preservato per ±200/±500 cent.

### 5.9 Percorso consonanti
`wet = S(voicing; 0.35, 0.65)` lisciato (5 ms); fuori dai tratti vocalizzati lo shift decade a 0
(5 ms) e l'uscita incrocia verso il segnale secco allineato in latenza.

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
- I due canali condividono i marker (immagine stereo invariata).

### 7.2 Motore Live — `Resynthesis/LiveShifter.cpp`
Lettore a velocità variabile su linea di ritardo: il ritardo evolve come `d ← d + (1 − r)`; se esce
da `[d_min, d_min + P]` la testina salta di circa un periodo, scegliendo il salto in ±10 % di `P`
che massimizza la correlazione tra le due posizioni di lettura, con crossfade a coseno rialzato di
1 ms. Nei tratti non vocalizzati il ritardo è riportato verso la latenza dichiarata a ≤ 0.02
campioni per campione (≈ 0.7 cent, inudibile), così la latenza dichiarata è il ritardo medio reale.
Latenza ≈ `d_min + P_tip/2` (2.1–4.7 ms a 48 kHz secondo l'intervallo vocale). In questo motore i
formanti seguono il pitch (ricampionamento).
