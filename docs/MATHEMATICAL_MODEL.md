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
1 ms. Il limite superiore vale solo mentre il ritardo cresce (`r < 1`): con `r = 1` la testina resta dov'è e una
voce non corretta di qualunque altezza passa bit per bit (fino alla 0.4.1 saltava di un periodo sopra ~600 Hz).
Nei tratti non vocalizzati il ritardo è riportato verso la latenza dichiarata a ≤ 0.02
campioni per campione (≈ 0.7 cent, inudibile), così la latenza dichiarata è il ritardo medio reale.
Latenza ≈ `d_min + P_tip/2` (2.1–4.7 ms a 48 kHz secondo l'intervallo vocale). Il ricampionamento sposta i formanti
con il pitch: li rimette a posto il filtro d'inviluppo della sezione 8.4 (v0.5.0). L'altezza da correggere è quella
dell'audio che la testina sta per leggere (sezione 10.3, v0.5.0).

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
- **Piccole correzioni.** Con `κ = preserve·Δ`, sotto 40 cent il filtro è un'identità esatta e la correzione resta una
  pura linea di ritardo; da 40 a 100 cent entra con uno smoothstep. Lo spostamento residuo dei formanti è al più di
  46 cent (2.7 %), attorno alla soglia di percezione. I tratti non vocalizzati non sono mai filtrati.
- **Intonazione.** Un filtro che cambia ruota la fase di ogni armonica: `Δφ_h` in un hop `T` sposta la sua frequenza di
  `Δφ_h/(2π h f T)`. La media pesata con `a_h² h²` (il peso con cui le armoniche fissano il periodo della forma d'onda)
  è lo scarto d'altezza che il filtro introdurrebbe: il rapporto di lettura viene moltiplicato per il suo inverso.
- **Livello e continua.** Ogni progetto conserva da sé la potenza delle armoniche (`Σ a_h² G²(h f) = Σ a_h²`, entro
  ±8.7 dB), così il pareggio lento della sezione 9 resta a 1 e una consonante subito dopo una nota trasposta esce al suo
  livello. Sotto 20 Hz (SVF passa-basso, Butterworth) il segnale non è filtrato né scalato: il FIR lì non ha un guadagno
  esatto.
- Progetto ogni 256 campioni, coefficienti interpolati campione per campione, dissolvenza verso l'identità in un hop.

Misurato su canto reale trasposto di ±300 cent (vocadito): formanti a 300 cent dal posto giusto → **entro 20**
(Standard: 11), distanza dall'inviluppo originale 6.2–6.7 → 2.2–2.4 dB (Standard 2.1–2.6). Il prezzo è mezzo cent
di scarto mediano d'altezza in più sulle trasposizioni: in parte è l'effetto naturale dei formanti fermi (la stessa
vocale sintetizzata all'altezza trasposta ne mostra 0.6).

## 9. Condizionamento dell'ingresso e integrità dell'uscita

- Analisi: passa-alto Butterworth del 2° ordine a 30 Hz sul segnale mono prima del decimatore (il DC puro
  non è più "intonato").
- DC sul percorso audio: per canale `ĉ[n] = LP₄(x[n])` (due SVF TPT in cascata, 3 Hz, Q 0.5412 e 1.3066);
  i motori ricevono solo `x − ĉ`; `ĉ` ritardato di `L` campioni viene risommato al ramo dry e al ramo wet.
  Un offset non viene quindi modulato dalle finestre (niente ronzio verso il basso) e dry/bypass restano esatti.
  In Live la stima non serve (una linea di ritardo lascia passare la continua) e dalla 0.5.0 non è usata.
- Livello: energie esponenziali (τ = 200 ms, solo nei frame voiced) `E_d` del dry AC e `E_w` del wet AC,
  `g* = clamp(√((E_d+ε)/(E_w+ε)), 0.708, 1.413)`, `g` lisciato con τ = 50 ms e applicato al wet AC.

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
- **Centro senza vibrato con poco lookahead**: quando il lookahead disponibile è inferiore a mezzo periodo di
  vibrato, `x(k) = a + b·k/K + c·sin(ωk) + d·cos(ωk)` è stimato ai minimi quadrati sull'ultimo periodo
  (ω = 2π·f_v·hop): centro `a`, vibrato `d` al frame deciso (Standard e Live).
- **Melisma**: ≥ 3 cambi di nota in 600 ms; dentro un melisma isteresi × 0.5, persistenza × 0.3, retune × 0.4.
- **Onset**: con lookahead il target nasce dalla parte stabile della nota; nei primi 80 ms la protezione glide
  è sostituita da `scoopKeep = H·Expressiveness·(1 − age/80 ms)·smoothstep(|x − T|, 20, 60)`.
- **Humanize** come somma di componenti: Naturalness (note lunghe più morbide e tolleranza fino a 12 cent),
  Expressiveness (scoop mantenuti), Pitch Variation (micro-variazione 10–20 Hz solo dove manca), Transition
  Humanize (overshoot del 13 % dell'intervallo con picco a ~107 ms, Saitou et al. 2005).
- **Dynamic Flex**: tolleranza `+ D·(8·(1−c) + 10·[nota non stabile nella triade/accordo])`.
- **Accordi**: contesto da MIDI tenuto (MIDI Mode Off) o manuale; le note dell'accordo attraggono le altezze
  intermedie fino a 50 cent·Gravity.
- **Vibrato**: rate naturale riscalato (stessa ampiezza istantanea, fase avanzata a scala·rate), rilascio prima
  della fine nota, sincronizzazione al tempo dell'host `f = BPM/60 · cicli per battuta`.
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
- **Piano**: solo le note editate e le curve, in un `SnapshotBuffer` (triplo buffer senza copia per il lettore).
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
