# ZYGOTE TUNE — Piano della 0.8.0

Ordine del proprietario, 24 dicembre 2026: fare **tutto questo prima** dell'uscita della 0.8.0, senza la minima regressione; il training ufficiale delle reti parte solo quando lo dice lui,
dopo avergli detto i minuti esatti. Per ogni punto: prima si misura quanto c'è da guadagnare, poi si fa.

| # | Punto | Stato |
|---|---|---|
| 1 | Timbro dopo la correzione, Standard/High/Ultra | **fatto** (24 dic.): 2.0 → 1.4 dB, limite teorico 1.2; altezza invariata ([MATHEMATICAL_MODEL](MATHEMATICAL_MODEL.md) 7.3) |
| 2 | Timbro nel Live | **fatto** (25 dic., sì del proprietario): a ±50 cent 1.85 → 1.15 dB, al prezzo di 0.02 cent di precisione (guadagni calcolati sulle armoniche, [MATHEMATICAL_MODEL](MATHEMATICAL_MODEL.md) 8.4); oltre mezza ottava il limite è il metodo |
| 3 | Naturalezza (regolarità della voce) | bordi delle note migliorati (con il punto 1); con le note intelligenti i cambi inutili dentro una nota scendono da 1.70 a 1.10 al secondo (nessuna tonalità) |
| 4 | Ascolto della base: tonalità, accordi, accordatura | motore **fatto** (25 dic.), senza rete: con la base e senza tonalità impostata 80.0 e 76.7 % contro 55.0 e 51.5 ([MATHEMATICAL_MODEL](MATHEMATICAL_MODEL.md) 4.3–4.4); riconosce anche la base che cambia tonalità; nel plug-in |
| 5 | Dati: cantanti stonati veri | **letti** (25 dic.): Dai 2015 è un esame di 78 canzoni intere vere, che ha trovato una regressione e fatto salire il motore di 3–4 punti ([NEURAL_DESIGN](NEURAL_DESIGN.md) 3.1, 7.2); Belyk 2018 (CC0): letto e misurato, non usato nel training ([NEURAL_DESIGN](NEURAL_DESIGN.md) 4); il cantante simulato è regolato su poche misure di metà dei cantanti di Dai |
| 6 | Dati: melodie pop | **fatto** (25 dic.) con ciò che c'è: 1245 linee moderne di PDMX, dal 5 al 35 % di ciò che la rete ascolta, e un esame di sole canzoni moderne; altre raccolte solo con il sì del proprietario |
| 7 | Espressione o errore: bend, scoop | **provato, non tenuto** (25 dic.): sulle voci vere non batte Retune Speed a 100–200 ms ([DEVELOPMENT_LOG](DEVELOPMENT_LOG.md)) |
| 8 | Primi istanti della nota, live senza tonalità | **fatto** (25 dic.): nei primi 0.1 s, persone vere, 60.0 → 81.7 % (nota più vicina: 61.1) |
| 9 | Il cantante ricordato nella sessione | motore **fatto** (25 dic.): senza tonalità +1.0 punti, +5.5 nei primi 15 secondi (persone vere); si salva con la sessione |
| 10 | Legati lenti | **provato, non tenuto** (25 dic.): 3.70 → 3.53 % di note in ritardo, altrove peggio |
| 11 | CPU | **fatto** (25 dic.): Standard −29 % rispetto alla 0.7.0, Live −21 %, con il suono nuovo e le note intelligenti |
| 12 | Reti nuove: pilota, errori, minuti esatti | **fatto** (25 dic.) ([NEURAL_DESIGN](NEURAL_DESIGN.md) 6 e 7.3) |
| 13 | Nel plug-in: parametri, interfaccia, «rileggi la ripresa», sessioni vecchie identiche (`sound070`) | **fatto** (25 dic.): pagina SONG, READ TAKE, FIND KEY nuovo |
| 14 | Training ufficiale | **fatto** (25 dic., su ordine): 31.6 minuti; nel plug-in la media dei pesi fra la rete di partenza e quella d'arrivo |
| 15 | Verifiche, documenti, manuale, uscita | **fatto** (25 dic.): 0.8.0 pubblicata |

## Regole di questo lavoro

- Suono nuovo solo nelle istanze nuove: `sound070` (0.5.0–0.7.0) e `legacy041` (prima) restano identici byte per byte. Controllo: `--core 070` del renderer contro quello della 0.7.0.
- Numeri scelti su dati di training o su canzoni sintetiche, mai sugli esami.
- Una cosa provata che non dà niente si toglie, e si scrive che non ha dato niente.
