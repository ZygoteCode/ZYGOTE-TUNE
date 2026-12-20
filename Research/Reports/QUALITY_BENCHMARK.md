# ZYGOTE TUNE — Benchmark di qualità audio (Live e Standard)

Generato il 2026-12-20 da `Research/Python/run_quality_benchmark.py` con una copia privata del renderer
(`Research/Tools/zygote_tune_render_quality.exe`, SHA-256 `2e58c031809dadbb…`, build del 2026-12-20 15:51).
Tutti i numeri vengono dalle esecuzioni dello script; le tabelle complete, rigenerabili, sono in
`Research/Reports/generated/QUALITY_TABLES.md` (con `quality_results.json` e le figure in
`Research/Reports/generated/quality/`, cartella ignorata da git). Il riepilogo numerico versionabile è
`Research/Reports/QUALITY_BENCHMARK.json`.

**Materiale esclusivamente sintetico, nessun test d'ascolto.** Le metriche misurano artefatti oggettivi su
segnali con verità nota; non dicono quanto un artefatto sia udibile su una voce reale né sostituiscono
ABX/MUSHRA. Nessun confronto con prodotti commerciali è stato eseguito.

## Aggiornamento dopo le correzioni (commit `f987cf8`)

Lo stesso script è stato rieseguito sul build che corregge i difetti 1–5, 7 e 8 descritti più sotto
(renderer ricompilato, motore Standard ora in modalità **Auto ibrida** PSOLA + vocoder di fase). Le sezioni
seguenti di questo documento descrivono lo stato *precedente* e restano come motivazione delle modifiche;
le tabelle aggiornate sono in `Research/Reports/generated/QUALITY_TABLES.md`. Ogni correzione ha un test di
regressione in `Tests/Unit/QualityDefectTests.cpp`.

| Difetto | Prima | Dopo |
|---|---|---|
| 1. Giunzioni Live disallineate sotto ~180 Hz | rumore inter-armonico −42…−53 dB (vocali 82–147 Hz) | −88…−115 dB a 110 Hz (−89…−128 dB su tutte le vocali, input −158 dB) |
| 2. Note sopra l'intervallo (1300 Hz, Wide) | tracciate un'ottava sotto: subarmonica +4.6 dB, livello −13.4 dB | frame segnalati *out of range* (0 % voiced), nota lasciata intatta, nessun artefatto |
| 3. Note sotto l'intervallo (55 Hz, Wide) | 25 % dei frame voiced a 627–651 Hz, inter-armonico −17.5/−24.5 dB | 0 % voiced, uscita identica all'ingresso; con il profilo Bass la nota è corretta normalmente |
| 4. Offset DC + pitch verso il basso | ronzio a 147 Hz a −39.6 dBFS, DC 0.05 → 0.0433 | DC 0.0500 → 0.0500; artefatto AC −67…−128 dB sotto il livello del DC |
| 5. Livello dipendente dallo shift | −1.7…−2.5 dB a +500 cent, +1.25 dB a −500 cent (preserve 0 %) | entro ±0.04 dB in tutti i casi (adattamento d'energia wet/dry, ±3 dB) |
| 7. Bicordi presi per una voce | corretti verso un F0 inesistente (confidenza 0.57) | riconosciuti come polifonici (fondamentale mancante o seconda serie armonica) e lasciati intatti |
| 8. DC puro classificato voiced | 97–99 % dei frame | 0 % (passa-alto 30 Hz sul percorso d'analisi) |
| 6. Immagine stereo con ritardo tra i canali (commit `65339ab`) | ILD alterato fino a 1.36 dB, coerenza 0.95 a ±500 cent | Standard: ILD −3.00 → −2.97…−3.02 dB (max 0.15 dB per nota), ITD 0.496–0.505 ms, coerenza ≥ 0.999 |
| CPU (stereo, I/O incluso) | Live 6.9 %, Standard 8.2 % di un core | Live 4.5 %, Standard 8.3 % (ora con due motori in parallelo) |

Restano aperti: nel motore Live il ritardo tra i canali scala con 1/r (0.375 ms a +500 cent, 0.669 ms a −500
cent per 0.5 ms in ingresso: è intrinseco al ricampionamento a ritardo variabile, l'ILD resta intatto); la
crescita dei picchi su ingressi già clippati a fondo scala (RMS invariato, ma il fattore di cresta cambia: fino
a +2.3 dBFS a −500 cent nel motore Standard), per cui servirebbe un limitatore di sicurezza opzionale; il
difetto 9 (immagini del ricampionatore Live sopra 18 kHz, −95…−107 dB, inudibili). I quarti e le quinte giuste
(rapporti 3:4 e 2:3) non sono ancora riconosciuti come bicordi.

## Sintesi

- **Trasparenza dove non c'è correzione**: silenzio digitale → zeri esatti; rumore bianco a −80 dBFS → uscita
  identica bit per bit; consonanti (click, plosive, burst di rumore) passano identiche (similarità 1.000,
  nessun pre-eco) in entrambi i motori; nessun campione non finito o subnormale in 96.1 M campioni d'uscita.
- **Motore Live**: THD+N −79…−83 dB su seni trasposti ±100/±500 cent, livello invariato (0.00 dB), ILD stereo
  intatto. **Difetto principale trovato**: le giunzioni ("splice") del motore Live sono disallineate di 1–3
  campioni per voci sotto ~180 Hz → rumore inter-armonico −42…−53 dB contro −70…−90 dB sopra 196 Hz
  (causa individuata nel codice, sez. Difetti n. 1).
- **Motore Standard (PSOLA)**: rumore inter-armonico sulle vocali −88…−112 dB, ma livello dipendente dallo
  shift (−1.7…−2.5 dB a +500 cent), ronzio da offset DC quando abbassa il pitch, artefatti gravi con note
  sopra l'intervallo vocale (ottava sotto nel tracking) e ILD stereo alterato fino a 1.4 dB con ITD tra i canali.
- **Accordi**: come previsto per un motore monofonico, un bicordo non armonico viene "corretto" verso un F0
  inesistente con confidenza 0.57 (IMD+N −12.5 dB Live, −3.3 dB Standard).
- **CPU** (tempo CPU del processo, I/O WAV incluso): Live 68.7 ms, Standard 81.5 ms per secondo di audio
  stereo (6.9 % e 8.2 % di un core); il silenzio costa meno (nessun rallentamento da denormali).

## Metodo

- 48 kHz, intervallo vocale Wide 65–1200 Hz salvo indicazione, impostazioni di default del plug-in
  (Strength 100 %, Retune 20 ms curva Smooth, Formant Preserve 100 %, Mix 100 %). "Standard, preserve 0 %"
  = stesso motore PSOLA con i formanti che seguono il pitch (grani ricampionati).
- Il renderer elabora l'ingresso più una coda pari alla latenza e la rimuove: uscita allineata all'ingresso
  secondo la latenza dichiarata. Le uscite sono float32 (eccessi sopra 0 dBFS visibili).
- Spettri: finestra di Kaiser β = 20 su 2 s stazionari (lobi laterali < −150 dB), potenza per banda.
  Pavimento di misura (THD+N del seno float32 d'ingresso): −153 dB.
- Ogni sezione dello script è indipendente (`--only thdn,ihn,…`) e i risultati si accumulano nel JSON; il
  benchmark completo dura ~4 minuti, diviso in passi da < 2 minuti.

## 1a. THD+N su seni puri (picco −12 dBFS)

THD+N = potenza residua (tutto tranne il lobo principale della fondamentale d'uscita attesa) rispetto al
totale, 20 Hz–20 kHz. Correzione di default. Con Strength 0 % (shift = transpose esatto) Live e Standard con
preserve 100 % danno gli stessi valori (±0.8 dB), preserve 0 % a 220 Hz migliora di 14–18 dB (−131 dB) e a
transpose 0 tutti i motori sono identità esatta (−153 dB, il pavimento di misura).

| ingresso | transpose | Live | Standard | Standard, preserve 0 % |
|---|---|---|---|---|
| 220 Hz | 0 | −115.9 | −90.8 | −115.1 |
| 220 Hz | +100 | −82.9 | −41.6 | −114.6 |
| 220 Hz | −100 | −82.6 | −25.1 | −115.3 |
| 220 Hz | +500 | −82.8 | −30.8 | −112.9 |
| 220 Hz | −500 | −82.8 | **−5.9** | −116.9 |
| 440 Hz | 0 | −125.2 | −87.5 | −125.2 |
| 440 Hz | +100 | −79.2 | −41.6 | −112.2 |
| 440 Hz | −100 | −79.1 | −25.1 | −112.1 |
| 440 Hz | +500 | −80.0 | −30.8 | −111.3 |
| 440 Hz | −500 | −79.8 | **−5.9** | −111.5 |

Errore di intonazione dell'uscita ≤ 0.14 cent ovunque. Livello della fondamentale: Live 0.00 dB; Standard
−0.07/−0.30 dB a ±100 cent e −2.6 dB a ±500 cent; preserve 0 % +1.25 dB a −500 cent. Il residuo più forte di
Live è a −88…−92 dB, alla frequenza d'ingresso (probabilmente dalle dissolvenze di 1 ms delle giunzioni).

**Interpretazione.** Su un seno il PSOLA che preserva i formanti non può restituire un seno: tratta il seno
come una voce con un "formante" stretto alla frequenza d'origine e ne campiona l'inviluppo sulle nuove
armoniche (a −500 cent la seconda armonica arriva a −4.6 dB). Non è un guasto ma una proprietà del modello:
Standard con preserve 100 % non è adatto a sorgenti tonali non vocali (fischi, lead synth, falsetto quasi
sinusoidale); con preserve 0 % il THD+N è −111…−117 dB. A correzione quasi nulla (transpose 0, correzione di
−0.07 cent) lo Standard scende comunque a −88…−91 dB perché esce dall'identità esatta dei grani.

## 1b. Rumore inter-armonico sulle vocali

Energia nella metà centrale tra armoniche ((k+¼)f0…(k+¾)f0) rispetto all'energia entro ±f0/4 dalle
armoniche, f0/2–10 kHz. Vocali sintetiche pure (ingresso −158 dB), correzione di default.

| vocale | transpose | Live | Standard | Standard, preserve 0 % |
|---|---|---|---|---|
| /a/ 110 Hz | ±100 | −52.5 / −52.6 | −100.1 / −109.2 | −99.0 / −108.9 |
| /a/ 110 Hz | ±500 | −44.9 / −43.7 | −99.6 / −102.8 | −106.2 / −107.7 |
| /a/ 196 Hz | ±100 | −89.9 / −90.8 | −92.2 / −91.6 | −91.3 / −92.7 |
| /a/ 196 Hz | ±500 | −84.9 / −86.0 | −91.0 / −105.4 | −93.5 / −112.5 |
| /e/ 330 Hz | ±100 | −87.5 / −85.8 | −102.5 / −90.4 | −101.7 / −91.1 |
| /e/ 330 Hz | ±500 | −78.1 / −77.7 | −89.7 / −94.6 | −86.3 / −103.8 |
| /a/ 196 Hz, jitter 0.4 %, shimmer 3 % (ingresso −34.2) | ±500 | −35.4 / −33.2 | −37.1 / −33.0 | −36.3 / −34.3 |

Andamento con F0 (/a/, Live / Standard): 82 Hz −49.4/−104.5 (+100) e −42.7/−110.9 (+500); 147 Hz
−49.5/−95.0 e −42.3/−111.9; 196 Hz −89.9/−92.2 e −84.9/−91.0; 262 Hz −85.9/−90.5 e −80.8/−96.5; 392 Hz
−78.6/−96.7 e −69.5/−88.0. Il salto netto di Live tra 147 e 196 Hz ha una causa precisa nel codice
(Difetti n. 1). Sulla vocale con jitter/shimmer il rumore proprio dell'ingresso (−34 dB) domina e nessun
motore lo peggiora di più di 1.2 dB.

Energia sopra 18 kHz (indice di immagini/aliasing del lettore a ricampionamento): ingresso −158 dB, Live e
preserve 0 % −95…−107 dB, Standard −128…−141 dB rispetto al totale; con la vocale /e/ che ha già contenuto
alto (−79.7 dB) Live a +500 cent arriva a −72.7 dB. Inudibile su questo materiale.

## 2. Intermodulazione (due toni uguali, picco −18 dBFS ciascuno, transpose 0)

IMD+N = tutto tranne i due toni d'uscita, rispetto al totale. Con Strength 0 % entrambi i motori sono
un'identità esatta (−153 dB): l'intermodulazione nasce solo dalla ri-intonazione.

| ingresso | F0 deciso dall'analisi (confidenza) | shift pianificato | Live: IMD+N, prodotto peggiore | Standard: IMD+N, prodotto peggiore |
|---|---|---|---|---|
| 200 + 300 Hz | 100.0 Hz (1.00) | −35.0 cent | −93.7 dB, −101 dBc | −32.0 dB, 2f2−f1 −29.2 dBc |
| 196 + 294 Hz (2:3 su G2, già intonati) | 98.0 Hz (1.00) | 0.0 cent | −117.1 dB, −144 dBc | −101.2 dB, −98.8 dBc |
| C4 + E4 (261.6 + 329.6 Hz) | **302.2 Hz (0.57)** | **−50.1 cent** | **−12.5 dB**, −13.5 dBc a 262 Hz | **−3.3 dB**, −0.1 dBc a 250 Hz |

**Interpretazione.** Un bicordo armonico (rapporto 2:3) è per l'analisi una voce a 98–100 Hz: Live lo sposta
pulito (ricampionamento), PSOLA genera prodotti sulle armoniche del periodo comune (−29 dBc). Con una terza
temperata l'analisi decide un F0 inesistente (302 Hz, tra i due toni) con confidenza 0.57, sopra la soglia
del gate (0.35): la correzione di −50 cent viene applicata per intero, Live sposta i due toni di −60 e −48
cent e PSOLA distrugge l'accordo. Il motore è dichiarato monofonico; il punto debole è la confidenza, che non
scende in presenza di polifonia (Difetti n. 7).

## 3. Click e discontinuità

Rilevatore: residuo di una predizione cubica simmetrica a 4 punti (differenza del 4° ordine); un blocco di
2.5 ms è segnalato se il suo massimo supera di 10 dB il 90° percentile dei massimi dei blocchi entro ±25 ms.
La prima versione (soglia sul RMS locale) segnalava i picchi sincroni col periodo che la vocale sintetica ha
già in ingresso (fattore di cresta del residuo ~20 dB) e la discontinuità finale di un segnale non sfumato:
corretta prima di produrre questi numeri. Sensibilità misurata iniettando artefatti nella frase pulita:
salti di 10 campioni 22/22, salti di 1 campione 12/22, impulsi a −40 dB dal RMS locale 10/22, a −50 dB 0/22.

| segnale | impostazioni | eventi/s ingresso | Live: eventi/s (nuovi) | Standard: eventi/s (nuovi) |
|---|---|---|---|---|
| frase con pause | default | 2.42 | 2.15 (0) | 1.88 (0) |
| frase con pause | hard tune (retune 0) | 2.42 | 2.15 (0) | 1.88 (0) |
| frase con pause | transpose +500 | 2.42 | 1.61 (0) | 1.61 (0) |
| vocale, vibrato 7.5 Hz ±100 cent | default / vibrato rimosso / +500 | 0 | 0 / 0 / 0 | 0 / 0 / 0 |

Gli eventi della frase sono attacchi e chiusure delle note, presenti anche nell'ingresso; "nuovi" = eventi
d'uscita senza un evento d'ingresso entro 5 ms. Nessun motore aggiunge discontinuità isolate rilevabili.
Gli artefatti periodici (uno per giunzione o per grano) non sono click isolati e sono misurati in 1b.

## 4. Transitori (consonanti prima di vocali A3 + 30 cent, picco −10.5 dBFS)

Click di lingua, plosiva grave "p", plosiva acuta "t" e burst di rumore da 15 ms, ciascuno con VOT di 15 e
40 ms, con correzione di default e con transpose +500: in tutte le 32 misure tempo di salita, picco
(0.00 dB) e forma d'onda (similarità 1.000) sono identici all'ingresso e non c'è pre-eco (silenzio digitale
prima dell'attacco). Unica differenza: Live a +500, "p" con VOT 40 ms, attacco spostato di 0.02 ms e salita
0.58 invece di 0.60 ms (un campione: il ritardo del motore Live sta ancora rientrando verso la latenza
dichiarata). La salita di 5–7 ms del
burst di rumore è un effetto della definizione (90 % del picco dell'inviluppo di un rumore), uguale in
ingresso e uscita. Limite: le consonanti sono non vocalizzate e separate dalle vocali; consonanti sonore e
coarticolazione non sono testate.

## 5. Coerenza stereo (frase con pause; analisi sul mid, risintesi condivisa)

| ingresso | impostazioni | Live: ITD, ILD | Standard: ITD, ILD (scarto max per nota), coerenza min | Standard preserve 0 %: ITD |
|---|---|---|---|---|
| ITD 0.50 ms, ILD −3 dB | default | 0.501 ms, −3.00 dB | 0.501 ms, −2.98 dB (0.04), 0.9998 | 0.501 ms |
| ITD 0.50 ms, ILD −3 dB | +500 cent | **0.375 ms**, −3.00 dB | 0.467 ms, **−2.03 dB (1.36)**, **0.955** | 0.376 ms |
| ITD 0.50 ms, ILD −3 dB | −500 cent | **0.669 ms**, −3.00 dB | 0.492 ms, −2.65 dB (0.81), 0.951 | 0.669 ms |
| ITD 0, ILD −6 dB | tutte | 0.000 ms, −6.00 dB | 0.000 ms, −6.00 dB (0.00), 1.0000 | 0.000 ms |

Con i soli livelli diversi l'immagine è intatta ovunque. Con un ritardo tra i canali, i motori a
ricampionamento (Live, preserve 0 %) scalano l'ITD di 1/r (0.5 ms → 0.375 ms a +500 cent): conseguenza fisica
del ricampionamento. Il PSOLA mantiene l'ITD ma altera ILD e coerenza (Difetti n. 6).

## 6. Rumore di fondo

Silenzio digitale (3 s): uscita composta da zeri esatti in tutte le impostazioni (default, ±500 cent) e in
entrambi i motori. Rumore bianco a −80 dBFS RMS: uscita identica all'ingresso campione per campione
(max |out − in| = 0), nessun DC aggiunto, nessun subnormale, nessun valore non finito. Il rumore non è
vocalizzato, quindi non viene trasposto: è il comportamento corretto.

## 7. Memoria e CPU (frase stereo ripetuta, 5 esecuzioni per punto, mediane; Ryzen 5 3600)

Picco del working set e tempo CPU (utente + kernel) letti dall'API di Windows (`GetProcessMemoryInfo`,
`GetProcessTimes`) sull'handle del processo di rendering.

| motore | durata | tempo CPU | picco working set | picco memoria privata |
|---|---|---|---|---|
| Live | 2 / 5 / 10 / 20 s | 0.156 / 0.359 / 0.719 / 1.391 s | 7.7 / 12.5 / 20.5 / 35.1 MB | 4.9 / 9.4 / 17.4 / 32.1 MB |
| Standard | 2 / 5 / 10 / 20 s | 0.172 / 0.422 / 0.828 / 1.641 s | 7.8 / 12.5 / 20.5 / 35.2 MB | 4.6 / 9.5 / 17.5 / 32.1 MB |

Regressione lineare sulle durate: **Live 68.7 ms di CPU per secondo di audio stereo (6.9 % di un core),
Standard 81.5 ms (8.2 %)**, lettura e scrittura WAV incluse; silenzio: 56.0 e 72.8 ms/s, cioè più economico
del canto (nessun rallentamento da denormali). Working set: 4.9 MB d'intercetta più 91.2 MB per minuto di
audio, dovuti ai buffer dell'intero file nel renderer offline (non al motore, la cui memoria è fissata da
`prepare()`). Il tempo reale (wall) non è affidabile in questa sessione: altre compilazioni giravano in
parallelo (Standard, 10 s di audio: 3.70 s wall contro 0.83 s di CPU); per questo la tabella riporta il
tempo CPU. `zygote_tune_perf` (solo `process()`) resta il riferimento per la CPU del plug-in.

## 8. Robustezza

| prova | Live | Standard |
|---|---|---|
| DC +0.05 su vocale G3, transpose 0 / +500 | DC preservato, artefatto ≤ −164 dBFS | DC preservato, artefatto −127.6 / −164.4 dBFS |
| DC +0.05 su vocale G3, **transpose −500** | DC preservato, artefatto −164.6 dBFS | **DC 0.0433, ronzio a 147 Hz −39.6 dBFS** (−13.6 dB rispetto al DC, −24.1 dB rispetto alla vocale) |
| solo DC 0.25 | uscita = DC esatto, ma 99 % dei frame "vocalizzati" | uscita = DC esatto, 97 % dei frame "vocalizzati" |
| ingresso clippato a 0 dBFS, transpose 0 / +500 / −500: picco d'uscita | +0.03 / +0.03 / +0.03 dBFS (~2 % dei campioni oltre 1.0) | +0.07 / +0.00 / **+1.23 dBFS** (0.03 / 0 / **8.5 %** oltre 1.0) |
| stesso, variazione di livello RMS | 0.00 dB | −0.09 / **−2.68** / −1.29 dB |
| taglio brusco a zero (A4): coda dopo il taglio | ≤ 0.15 ms | ≤ 1.04 ms |
| 15 campioni NaN/±Inf nell'ingresso | 0 non finiti; scarto locale −31 dB; a +500 resta uno spostamento di 0.19 ms (similarità 0.99995) | 0 non finiti; scarto locale −29…−31 dB, poi −52…−54 dB |
| A1 55 Hz, voce Bass, +500 | intonazione −2.0 cent, rumore inter-armonico **−40.0 dB** | +0.0 cent, −122.4 dB, livello −2.2 dB |
| A1 55 Hz, voce **Wide** (fuori intervallo) | 25 % dei frame "vocalizzati" a 651 Hz, rumore inter-armonico **−17.5 / −14.2 dB** | 25 % a 627 Hz, **−24.5 / −25.1 dB** |
| 1300 Hz, voce Soprano, 0 / +500 | −69.0 / −59.9 dB | −71.8 / −69.1 dB |
| 1300 Hz, voce **Wide** (max 1200 Hz), 0 / +500 | analisi all'ottava sotto (650 Hz), −69.7 / −65.8 dB | analisi a 650 Hz, **−40.1 / +4.6 dB**, livello **−13.4 dB** a +500 |

Nessun valore non finito in nessuna uscita del benchmark (302 rendering, 96 081 792 campioni).

## Difetti trovati (ordinati per gravità)

Riproduzione: `Research\Tools\zygote_tune_render_quality.exe in.wav out.wav --quality <q> --min <Hz> --max <Hz> --set <k>=<v>`,
con i segnali generati da `run_quality_benchmark.py` (le WAV restano in `Research/Signals/generated/quality/`).

1. **Alta — Live: le giunzioni saltano un numero sbagliato di campioni sotto ~180 Hz.** In
   `LiveShifter::process` (righe 105–109) i candidati del salto sono `k = −search … search` a passo
   `step = max(1, search / 12)`: se `search` non è multiplo di `step`, k = 0 (il salto di un periodo esatto,
   già noto dall'analisi) non viene mai provato e non c'è raffinamento fine né sub-campione. Con Wide e
   48 kHz: 82 Hz (search 58, passo 4) → errore ≥ 2 campioni; 110 Hz (44, passo 3) e 147 Hz (33, passo 2) →
   ≥ 1 campione; 196 Hz (24, passo 2), 262 e 392 Hz contengono k = 0 e sono puliti. Misurato: ogni giunzione
   a 147 Hz produce un salto periodo-periodo di −14 dB rispetto al RMS (−42 dB tra le giunzioni) e bande
   laterali a ±f/4; rumore inter-armonico −42…−53 dB contro −70…−90 dB sopra 196 Hz e −95…−112 dB dello
   Standard; −40 dB a 55 Hz con voce Bass. Riproduzione: vocale /a/ a 110 o 147 Hz, `--quality live --min 65
   --max 1200 --set transpose=100` (o 500). Correzione: griglia simmetrica che parte da k = 0
   (`for (int k = 0; k <= search; k += step)` su entrambi i segni), poi ricerca a passo 1 attorno al migliore e
   interpolazione parabolica come in `PsolaShifter::placeMarks`; finestra di correlazione di almeno un periodo
   (ora 1 ms = 48 campioni) e, opzionale, una penalità per la distanza dal salto nominale.
2. **Alta — Standard: note sopra il massimo dell'intervallo vocale → subarmonica.** Con Wide (max 1200 Hz)
   un 1300 Hz viene analizzato all'ottava sotto (650 Hz, frame vocalizzati 100 %); il PSOLA pone i marker ogni
   due cicli e a +500 cent l'energia tra le armoniche supera quella delle armoniche (+4.6 dB), livello
   −13.4 dB; anche a transpose 0 (correzione di +24 cent) −40.1 dB. Live tollera l'errore (−66…−70 dB). Con voce
   Soprano (max 1300 Hz) è pulito. Riproduzione: vocale /i/ 1300 Hz, `--quality standard --min 65 --max 1200
   --set transpose=500`. Correzione: nell'analisi, valutare il candidato all'ottava sopra anche oltre
   `maxHz` e, se l'evidenza spettrale a F0 è assente e forte a 2·F0, dichiarare "fuori intervallo" (bypass)
   invece di agganciare la subarmonica; nel PSOLA, marker al periodo vero quando l'analisi indica un
   sottomultiplo; valutare un massimo di Wide ≥ 1600 Hz.
3. **Media-alta — Note sotto il minimo dell'intervallo vengono agganciate a un'armonica invece di passare
   intatte.** A1 55 Hz con Wide (min 65 Hz): 25 % dei frame "vocalizzati" a 627–651 Hz (circa la 12ª armonica),
   corretti a intermittenza → rumore inter-armonico −17.5 dB (Live) e −24.5 dB (Standard) contro −125…−128 dB con
   voce Bass. Riproduzione: vocale /o/ 55 Hz con le impostazioni di default del plug-in (`--min 65 --max 1200`).
   Correzione: estendere la ricerca del periodo oltre `tauMax` (es. 1.5×) solo per riconoscere un periodo vero
   più lungo e dichiarare il frame non correggibile; penalizzare i candidati il cui sottomultiplo ha evidenza
   forte.
4. **Media — Standard: offset DC + pitch verso il basso → ronzio alla nuova fondamentale.** Con r < 1 la somma
   delle finestre scende sotto 1 e non viene normalizzata (`g = sum > 1 ? 1/sum : 1`, riga 284) e il guadagno
   `1/sqrt(r)` (riga 244) modula il DC: DC 0.05 → sinusoide a 147 Hz a −39.6 dBFS e DC medio 0.0433. L'effetto
   scala con il DC: un offset di 0.005 darebbe circa −60 dBFS. Riproduzione: vocale G3 + 0.05, `--quality
   standard --set transpose=-500` (nel benchmark L = vocale, R = vocale + DC: R − L è il DC elaborato).
   Correzione: passa-alto anti-DC (1 polo, ~10 Hz) sul solo percorso wet, oppure sottrarre la media locale
   dal grano prima della finestra; il percorso dry resta intatto.
5. **Media — Standard: livello e picchi dipendono dallo shift e da Formant Preserve.** Vocali −1.7…−2.5 dB a
   +500 cent e −0.8…−1.2 dB a −500 cent (preserve 100 %); +1.25 dB a −500 cent con preserve 0 %; seni −2.6 dB a
   ±500 cent; Live 0.00 dB. Con ingresso a 0 dBFS e −500 cent l'uscita arriva a +1.23 dBFS (8.5 % dei campioni
   oltre 1.0). Causa: la normalizzazione corregge solo i grani densi e `1/sqrt(r)` presume sovrapposizione
   incoerente, falsa con preserve 0 % (grani ricampionati che si sommano come in identità). Correzione:
   normalizzazione basata sull'energia (somma di w² o rapporto d'energia per grano) applicata anche quando la
   somma è < 1, con un limite; `1/sqrt(r)` solo per beta = 1.
6. **Media-bassa — Standard: ILD e coerenza stereo alterati quando i canali hanno un ritardo relativo.**
   ITD 0.5 ms e ILD −3 dB: a +500 cent ILD −2.03 dB (scarto per nota fino a 1.36 dB) e coerenza 0.955; a −500 cent
   −2.65 dB (0.81) e 0.951. I marker sono calcolati sul mid e i grani del canale ritardato non sono centrati
   sui suoi impulsi. Correzione: stimare il ritardo tra i canali e spostare di conseguenza la lettura dei grani
   del secondo canale (stessa sintesi), oppure elaborare in M/S. (Live conserva l'ILD ma scala l'ITD di 1/r,
   proprietà fisica del ricampionamento.)
7. **Bassa — Polifonia non rilevata dalla confidenza.** C4 + E4: F0 inesistente 302.2 Hz con confidenza 0.57 →
   correzione di −50 cent applicata all'accordo. Correzione: misura di inarmonicità/polifonia (energia residua
   dopo un pettine armonico sull'F0 deciso, accordo tra stimatori) dentro la confidenza, così il gate la
   attenua.
8. **Bassa — Un DC digitale puro risulta "vocalizzato"** (97–99 % dei frame): nessun effetto udibile misurato
   (uscita = DC esatto), ma la decisione non ha una guardia su varianza nulla. Correzione: richiedere energia
   AC minima per la vocalizzazione.
9. **Informativa — Live: immagini e aliasing del lettore cubico.** Energia sopra 18 kHz da −158 a −95…−107 dB
   (−72.7 dB con /e/ a +500 cent); inudibile qui, possibile su voci con molta aria o sibilanti trasposte in su.
   Correzione opzionale: interpolatore polifase o limitazione di banda quando r > 1.

## Cosa le metriche possono e non possono dire

- **THD+N su seni** misura la linearità del ricampionamento; per il PSOLA che preserva i formanti misura
  soprattutto il modello d'inviluppo, non la distorsione (sez. 1a).
- **Rumore inter-armonico** coglie le modulazioni periodiche (giunzioni, grani) su vocali stazionarie; non si
  applica a vibrato e glissando, conta come "armonica" anche le bande laterali entro ±f0/4 e non dice
  quanto l'artefatto sia udibile.
- **Click**: il rilevatore vede discontinuità isolate e grandi (salti ≥ 10 campioni sempre, impulsi a −40 dB
  dal RMS in metà dei casi), non i difetti piccoli né quelli periodici; "zero eventi nuovi" non significa
  "nessun artefatto".
- **Transitori**: consonanti non vocalizzate e separate dalle vocali; consonanti sonore, coarticolazione e
  sovrapposizione con la voce non sono coperte.
- **Stereo, rumore, robustezza**: segnali costruiti; l'ILD/ITD su microfonaggi reali stereo e il
  comportamento con DC di interfacce reali vanno verificati su registrazioni.
- **CPU/memoria**: includono l'I/O dell'intero file del renderer offline; non sono la misura del plug-in.
- **Nessun test d'ascolto né confronto con Auto-Tune, Waves Tune o MetaTune**: questi numeri dicono dove il
  motore è pulito e dove no, non che sia migliore o peggiore dei concorrenti.

## Riproduzione

```
copy build\release\Tools\zygote_tune_render.exe Research\Tools\zygote_tune_render_quality.exe
.venv\Scripts\python.exe Research\Python\run_quality_benchmark.py --only noise,thdn,imd
.venv\Scripts\python.exe Research\Python\run_quality_benchmark.py --only ihn,clicks
.venv\Scripts\python.exe Research\Python\run_quality_benchmark.py --only transients,stereo
.venv\Scripts\python.exe Research\Python\run_quality_benchmark.py --only robust
.venv\Scripts\python.exe Research\Python\run_quality_benchmark.py --only cpu
```

Ogni passo dura meno di 2–3 minuti; i risultati si accumulano in `Research/Reports/generated/quality_results.json`,
le tabelle in `QUALITY_TABLES.md`, il riepilogo in `Research/Reports/QUALITY_BENCHMARK.json`.
