# ZYGOTE TUNE — Latenza

La latenza è fissata da `prepare()` e dichiarata all'host; non cambia durante l'elaborazione. Cambia
solo quando cambiano **Quality** o **Voice** (intervallo di ricerca del pitch), che riavviano il
motore fuori dall'audio thread e comunicano la nuova latenza.

## Come si compone

| Componente | Live | Standard | High | Ultra |
|---|---|---|---|---|
| Ritardo d'analisi (finestra YIN, caso peggiore) | usato in ritardo | sì | sì | sì |
| Ritardo di decodifica (Viterbi a ritardo fisso) | 0 | 4 frame (10 ms) | 8 frame (20 ms) | 16 frame (40 ms) |
| Lookahead di correzione ZAPTE | 0 | 8 frame (20 ms) | 40 frame (100 ms) | 80 frame (200 ms) |
| Margine grano PSOLA (1.1 periodi di f_min) | — | sì | sì | sì |
| Motore di risintesi | Live (variabile, salti al periodo) | PSOLA | PSOLA | PSOLA |
| Retune negativa massima | 0 ms | −20 ms | −100 ms | −200 ms |
| Stadio d'uscita (lookahead true-peak, v0.4.0) | 31 campioni (0 con LOW LATENCY) | 31 campioni | 31 campioni | 31 campioni |

In Live il motore applica subito l'ultima analisi disponibile: la **prima** correzione di un attacco arriva
con il ritardo d'analisi (≈ un periodo della nota più grave dell'intervallo), che è il compromesso
di ogni correttore a bassa latenza. Dalla 0.5.0, una volta presa la nota, l'altezza è misurata su un solo periodo
dei campioni più recenti e prevista fino all'istante che la testina sta leggendo: su una nota in movimento la
correzione non è più in ritardo di 15–20 ms (MATHEMATICAL_MODEL 10.3). La latenza dichiarata non cambia.

**LOW LATENCY** (dopo la 0.6.0, solo Live): `L = d_min + T_tip/2` con `d_min` = dissolvenza + 4 campioni; la dissolvenza delle
giunzioni passa da 1 a 0.5 ms (`d_min` 52 → 28 campioni a 48 kHz) e lo stadio d'uscita non ha lookahead (31 → 0): 55
campioni in meno a 48 kHz. Intervallo Wide: 3.5 → **2.4 ms** a 48 kHz (44.1 kHz: 158 → 105 campioni, 3.58 → 2.38 ms). Il
ritardo vero oscilla fra `d_min` e `d_min + T` (giunzioni al periodo): `L` ne è la media per la voce tipica dell'intervallo,
così secco e corretto restano allineati.

## Valori misurati (48 kHz, da `Research/Reports/CORRECTION_BENCHMARK.md`)

| Intervallo vocale | Live | Standard | High | Ultra |
|---|---|---|---|---|
| Wide 65–1200 Hz | 3.5 ms | 72.9 ms | 162.9 ms | 282.9 ms |
| Bass 55–350 Hz | 5.3 ms | 79.1 ms | 169.1 ms | 289.1 ms |
| Tenor 90–600 Hz | 3.9 ms | 61.3 ms | 151.3 ms | 271.3 ms |
| Soprano 180–1300 Hz | 2.8 ms | 47.4 ms | 137.3 ms | 257.4 ms |

Dalla 0.4.0 ogni valore comprende i 31 campioni fissi dello stadio d'uscita (0.65 ms a 48 kHz: lookahead di 24
campioni del limitatore true peak più metà dei 16 tappi dell'interpolatore 4×). Sono presenti anche a limitatore
spento, così attivarlo o disattivarlo non sposta mai il tempo della traccia.

Indicazioni: **Live** per registrare e per il monitoraggio; **Standard** come impostazione generale
in mix; **High/Ultra** quando servono analisi del vibrato centrata, anticipazione (retune negativa),
preservazione dei rilasci e transizioni pianificate (rendering e mix). Restringere **Voice**
all'estensione reale del cantante riduce latenza ed errori d'ottava.

## Motori di risintesi (round 2)

- **Voice (PSOLA)**: formula sopra.
- **Auto (Hybrid)** e **Spectral (PV)**: `L = max(L_PSOLA, N)` con `N` = finestra STFT (2048 campioni a 48 kHz,
  42.7 ms). In Standard con l'intervallo Wide `L_PSOLA` è già maggiore: nessuna latenza in più
  (misurato: 3327 campioni con f_min = 70 Hz sia per Voice sia per Auto e Spectral, più i 31 dello stadio d'uscita).
- **HNM**: `L = D_an + Λ·hop + L_HNM`, `L_HNM = D·(2·12 + H_i + ⌈1.5·1.11·fs_i/f_min⌉ + 12)` (27.8 ms a 48 kHz con
  f_min = 70 Hz): circa 10 ms in più (misurato: 3786 campioni in Standard con f_min = 70 Hz, più i 31 dello stadio
  d'uscita).
- **Contrast e Freeze** con Voice e HNM (v0.4.0): il filtro d'inviluppo lavora sull'uscita già allineata del
  motore e analizza l'ingresso centrato sul campione che lascia la latenza: nessuna latenza in più.
- **Formanti in Live** (v0.5.0): filtro a fase minima progettato sui due periodi più recenti dell'ingresso: nessuna
  latenza in più. Vale anche per Contrast e Freeze.
- **Live**: sempre il motore a bassa latenza, qualunque sia il motore scelto.
- Il DC stimato viene ritardato della stessa latenza, quindi dry, mix e bypass restano allineati.
