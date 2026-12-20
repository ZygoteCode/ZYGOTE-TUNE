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

In Live il motore applica subito l'ultima analisi disponibile: la correzione degli attacchi arriva
con il ritardo d'analisi (≈ un periodo della nota più grave dell'intervallo), che è il compromesso
di ogni correttore a bassa latenza.

## Valori misurati (48 kHz, da `Research/Reports/CORRECTION_BENCHMARK.md`)

| Intervallo vocale | Live | Standard | High | Ultra |
|---|---|---|---|---|
| Wide 65–1200 Hz | 2.9 ms | 72.2 ms | 162.2 ms | 282.2 ms |
| Bass 55–350 Hz | 4.7 ms | 78.5 ms | 168.5 ms | 288.5 ms |
| Tenor 90–600 Hz | 3.2 ms | 60.6 ms | 150.7 ms | 270.6 ms |
| Soprano 180–1300 Hz | 2.1 ms | 46.7 ms | 136.7 ms | 256.7 ms |

Indicazioni: **Live** per registrare e per il monitoraggio; **Standard** come impostazione generale
in mix; **High/Ultra** quando servono analisi del vibrato centrata, anticipazione (retune negativa),
preservazione dei rilasci e transizioni pianificate (rendering e mix). Restringere **Voice**
all'estensione reale del cantante riduce latenza ed errori d'ottava.
