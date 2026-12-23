# ZYGOTE TUNE — Reti neurali: che cosa possono dare, come sono fatte, come si allenano

Stato: progetto, simulatore, motore C++ e programma di training pronti; **rete non ancora allenata sul serio**. I numeri della
sezione 7 vengono da reti pilota minuscole (75 mila pesi, 9–12 minuti su un solo thread del processore): dicono se la strada è
giusta, non quanto si arriverà lontano. Nel plug-in pubblicato non è cambiato nulla.

## 1. La domanda

Una rete migliora davvero l'auto-tune, o è solo una parola di moda? Si risponde prima di allenare, misurando per ogni parte del
plug-in quanto resta da guadagnare. Dove il margine non c'è, la rete non si fa.

| Parte | Quanto resta da guadagnare | Decisione |
|---|---|---|
| Misurare l'altezza | canto vero: 98.3 % dei frame entro 50 cent, errori d'ottava 0.19 % (VALIDATION 8.10); quel che resta è ai bordi delle sillabe, dove anche gli annotatori umani non concordano | **no** |
| Timbro che cambia con l'altezza | 20 cantanti, 26 834 coppie di note della stessa vocale: prevedere il nuovo inviluppo su cantanti mai sentiti riduce la distanza dello 0–4 % (4.4 dB a un tono, 5.8 dB a una quinta e oltre; la stessa nota ripetuta dista già 3.3 dB) | **no** |
| Ripulire l'audio trasposto | c'è: il motore Standard cambia il timbro di circa 1.2–1.8 dB oltre a uno spostamento perfetto (in quadratura, tabella sotto). Ma il bersaglio è **noto**, è l'inviluppo dell'ingresso: basta un filtro che lo misura e lo rimette, una rete non saprebbe niente di più | **no**: è lavoro per il DSP (ROADMAP 15) |
| **Capire quale nota si voleva cantare** | cantante scarso: 59 % del tempo sulla nota intesa con Rescue, 96 % quando la melodia è nota (guida) | **sì** |

Timbro dopo un solo passaggio, sei brani vocadito: distanza mediana fra gli inviluppi delle armoniche (300–6000 Hz, livello tolto), in dB.
La stessa voce 10 ms dopo dista già 0.73; anche uno spostamento perfetto dista, perché le armoniche leggono l'inviluppo in altri punti.

| cent | −1200 | −700 | −300 | −100 | −50 | +50 | +100 | +300 | +700 | +1200 |
|---|---|---|---|---|---|---|---|---|---|---|
| perfetto (senza lo 0.73 di fondo) | 0.00 | 0.51 | 0.93 | 0.94 | 0.83 | 0.92 | 1.09 | 1.59 | 1.95 | 2.78 |
| Standard | 1.96 | 2.01 | 1.98 | 2.02 | 1.64 | 1.66 | 1.92 | 2.51 | 2.70 | 2.89 |
| Live | 6.89 | 3.44 | 2.16 | 1.59 | 1.86 | 1.83 | 1.65 | 2.38 | 2.95 | 4.14 |

La rete quindi non tocca mai l'audio e non misura l'altezza: **decide**, e il DSP esegue. Conseguenze: nessun artefatto neurale
possibile, nessuna latenza in più, costo sotto lo 0.2 % di un core, e se la rete non c'è il plug-in funziona come prima.

## 2. Dov'è l'informazione che oggi non usiamo

La ricerca della 0.5.0 concludeva: «il limite è l'informazione, non il metodo». Era vero solo per una nota presa da sola. Tetti su
**300 melodie vere** della banca d'esame (sezione 6), dalla 40ª nota in poi, cantanti simulati, quota di tempo sulla nota intesa per errore
mediano del cantante. Le tre righe «noto» usano ciò che nessun metodo può sapere per intero: chi è il cantante e quali frasi sono la stessa.

| Che cosa si sa | 0–20 cent | 20–40 | 40–70 | 70–110 | 110–300 |
|---|---|---|---|---|---|
| nota più vicina | 0.983 | 0.907 | 0.705 | 0.482 | 0.248 |
| plug-in 0.7.0 con Rescue | 0.967 | 0.895 | 0.765 | 0.633 | 0.610 |
| + memoria delle frasi, senza rete | 0.965 | 0.903 | 0.791 | 0.652 | 0.589 |
| *rete live pilota (sezione 7)* | *0.983* | *0.931* | *0.817* | *0.695* | *0.619* |
| *rete studio pilota* | *0.990* | *0.944* | *0.833* | *0.703* | *0.622* |
| cantante noto alla perfezione | 0.989 | 0.958 | 0.876 | 0.738 | 0.733 |
| + le volte in cui la frase è già stata cantata | 0.995 | 0.968 | 0.903 | 0.781 | 0.771 |
| + anche le volte successive (studio) | 0.995 | 0.970 | 0.911 | 0.789 | 0.782 |

Il margine c'è, e ha due parti.

- **Il cantante**, la più grande: conoscerlo alla perfezione vale 6–12 punti sopra la 0.7.0. Il filtro di oggi lo impara, ma usa ciò che
  impara sempre allo stesso modo; Rescue peggiora chi è quasi intonato (0.967 contro 0.983 della nota più vicina).
- **Le frasi che tornano**: altri 1–4 punti. Chi canta quattro volte la stessa frase la sbaglia in modi diversi, e insieme dicono qual era
  la nota. Chi non ha studiato è più impreciso (errori diversi a ogni tentativo) che inaccurato (sempre lo stesso errore), e gli
  imprecisi sono la maggioranza (Pfordresher et al. 2010, 45 persone). Quanto vale dipende dalla canzone: nella banca, fatta soprattutto di
  inni, corali e polifonia, fra la 40ª e la 96ª nota il 46 % è già passato almeno una volta; nelle melodie popolari da ballo il 71–73 % ha una
  battuta identica nelle ~20 precedenti (arXiv 2610.02837). Con le melodie generate, che si ripetevano troppo, avevamo stimato 7–9 punti.

Nessuno dei lavori sulla correzione dell'intonazione che abbiamo trovato usa le ripetizioni dal vivo: leggono la canzone intera, avanti e
indietro, con reti da 12 strati.

## 3. Formulazione

Un *tratto* è un pezzo di canto in cui l'altezza riposa: altezza media `y_j` (semitoni), durata, silenzio prima. Sono 3–5 al secondo.
Si cerca la nota intesa `n_j`.

### 3.1 Il cantante — `MelodyDecoder` (0.5.0), `ML/zt_ml/bayes.py`
Filtro bayesiano esatto su 336 stati (scarto, intervalli stretti, errore tipico): MATHEMATICAL_MODEL 5.12. Dà `p(y_j | n)`: dove *questo*
cantante mette ogni nota.

### 3.2 La memoria delle frasi — `PhraseMemory`, `ML/zt_ml/motif.py`
Un puntatore cammina sui tratti già cantati. A ogni tratto indica `0` («qualcosa di nuovo») o un tratto precedente `i` («è di nuovo
quella nota»). È un modello di Markov nascosto e il suo filtro è esatto:

```
A(j, i) = (1 − ℓ)[(1 − 2σ) A'(j−1, i−1) + σ A'(j−1, i) + σ A'(j−1, i−2)] + ℓ α / (j−1)
P(n | passato) = A(j, 0) ν(n) + Σ_i A(j, i) [(1 − v) q(n; i) + v ν(n)]
q(n; j) = p(y_j | n) P(n | passato) / Z
A'(j, i) = A(j, i) · Σ_n [(1 − v) q(n; i) + v ν(n)] p(y_j | n) · p(durata_j | durata_i) / Z
```

`ℓ = 0.2` abbandono della frase, `α = 0.35` salto altrove, `v = 0.08` nota variata, `σ = 0.06` un tratto in più o in meno (nota spezzata o
persa), `ν(n)` una melodia nuova: passi piccoli dentro la tonalità, a partire da quello che si crede della nota prima.
`q(·; i)` è ciò che si è **finalmente creduto** la volta precedente: quello che si impara passa di volta in volta e conta una volta sola.

Un primo tentativo trattava ogni ripetizione come un testimone indipendente e andava molto peggio della 0.7.0 (0.75 contro 0.96 sui
cantanti intonati): quattro frasi che cominciano uguali e finiscono diverse schiacciavano la nota giusta. Le copie sono **una**
ipotesi, non molte prove.

Questa ricorsione è un'attenzione: i pesi `A(j, i)` sono derivati invece che imparati, e legge le proprie uscite passate. È importante
per il training: una rete che deve scoprire la copia da sola la trova solo in circa metà delle prove (arXiv 2610.02837); qui parte già
sapendola fare.

### 3.3 La rete — `IntentNet`, `ML/zt_ml/intent.py`
Tre esperti esatti, ognuno giusto per la propria idea semplice del canto: `e₁` cantante, `e₂` tonalità, `e₃` frasi. La rete legge i tratti
già cantati e ciò che gli esperti ne hanno detto, e decide quanto fidarsi di ciascuno, che cos'altro sa della melodia e dove questo
cantante metterebbe ogni nota:

```
log p(n | y, passato) = Σ_k a_k log e_k(n) + m(n | passato) + c log f(y | n, passato) − log Z
```

- `a_k` fiducia negli esperti (parte da 1, 1, 0: **il plug-in com'è**), `m` termine melodico (intervalli e gradi), `f` miscela di tre
  *t* di Student (scarto, allargamento, larghezza) con peso `c` che parte da ~0;
- trasformatore causale: 128 canali, 4 strati, 4 teste, posizione rotante, 546 mila pesi;
- gira **una volta per tratto**; la formula sopra costa pochi microsecondi e si ricalcola mentre la nota è ancora in corso, con
  l'altezza e il tempo ascoltati fin lì;
- la versione **studio** legge tutta la ripresa, con altri due esperti che la leggono all'indietro.

Perché può solo migliorare, sui dati per cui è allenata: il plug-in di oggi è un punto dello spazio delle soluzioni, ed è quello di
partenza.

**Che cosa impara.** Con dati `(n, y)` estratti dal simulatore, l'entropia incrociata media è `H + E[KL(p ‖ q)]`: il minimo è la
posteriore vera del simulatore, cioè la decisione migliore possibile. Il training è inferenza bayesiana pagata una volta sola.

### 3.4 Tonalità non impostata — `ML/zt_ml/keys.py`
Contare le note cantate non trova la tonalità di chi canta calante, e lo scarto non si trova senza la tonalità. Insieme sì: 24 tonalità ×
336 stati del cantante, filtro esatto; le densità non dipendono dalla tonalità, quindi costa poco più di uno solo. La rete lavora
così sempre con una tonalità nota. Senza accompagnamento «tutto un semitono sotto» è la stessa canzone: vince lo scarto più piccolo.

### 3.5 Modalità normale: garanzia di non nuocere — `ML/zt_ml/calibrate.py`
Fuori da Rescue la rete cambia la nota più vicina solo se la propria è almeno `e^τ` volte più probabile. Il danno (tempo in cui la nota
più vicina era giusta e la rete la lascia) può solo scendere al crescere di `τ`, quindi vale il controllo conforme del rischio
(Angelopoulos et al. 2022): il più piccolo `τ` con `(N·danno medio + 1)/(N + 1) ≤ α` garantisce danno atteso ≤ `α` sulla prossima canzone di
un cantante intonato, qualunque sia la rete. `α = 0.2 %` del tempo. L'ipotesi è che quella canzone somigli a quelle di calibrazione:
è una garanzia statistica, non assoluta.

## 4. Simulatore

- **Melodie vere** (`corpus.py`, 65 %): la banca della sezione 6.
- **Melodie generate** (`melody.py`, 35 %): dieci scale, frasi su una scala di gradi con passi piccoli e ritorno dopo un salto, inizi su tonica,
  quinta e terza, cadenze, frasi e strofe che tornano, scale e arpeggi. Servono per ciò che la banca non ha: canzoni molto ripetitive,
  pentatoniche, esercizi.

| | unisono | semitono | tono | terza min. | terza magg. | quarta | inizio su tonica / quinta / terza | note già sentite (dalla 40ª) |
|---|---|---|---|---|---|---|---|---|
| vere | 0.24 | 0.17 | 0.32 | 0.09 | 0.05 | 0.07 | 0.35 / 0.35 / 0.21 | 0.46 |
| generate, come per i piloti | 0.25 | 0.10 | 0.26 | 0.13 | 0.09 | 0.09 | 0.42 / 0.22 / 0.14 | 0.91 |
| generate, adesso | 0.24 | 0.11 | 0.31 | 0.11 | 0.07 | 0.07 | 0.43 / 0.22 / 0.12 | 0.73 |

- **Cantanti** (`singer.py`): scarto, intervalli stretti, errore per nota con code larghe, riferimento che vaga, errori che si trascinano,
  errori che tornano con la frase (0–80 % della varianza), salti corti, acuti calanti, note sbagliate.
- **Che cosa sente il plug-in** (`hearing.py`): note spezzate, perse, attacchi e passaggi. Misurato col pianificatore C++ su 91
  registrazioni: 2–19 % delle note escono in più pezzi, e il 72 % dei tratti in più sono scivolate. Una rete allenata su sequenze pulite
  impara a contare su uno spartito che non vedrà mai.

I cantanti del banco di prova (`run_rescue_benchmark.py`) vengono da un altro simulatore, apposta.

## 5. Nel plug-in

| Dove | Rete | Che cosa decide | Latenza in più | Costo |
|---|---|---|---|---|
| Live | tempo reale | nota intesa, dal primo istante | 0 | < 0.2 % di un core |
| Standard, High, Ultra | la stessa, col lookahead che c'è già | come sopra, con più nota già sentita | 0 | < 0.2 % |
| Pitch Editing Studio | studio, su tutta la ripresa | bersaglio di ogni nota, modificabile a mano | – | in sottofondo |

Misurato nel motore C++ (`zygote_tune_render --check-model`): rete da 546 mila pesi 217 µs per tratto e 7 µs per ogni sguardo alla nota,
un core. PyTorch e C++ danno la stessa nota in 60 tratti su 60, `log p` entro 0.02. File: `ZTN1`, con pesi, prova incorporata e firma; un
file rovinato viene rifiutato e il plug-in resta quello di prima.

Nel codice c'è già tutto dietro un interruttore di ricerca spento (`rescueMemory`), senza parametro nel plug-in: l'uscita pubblicata
non cambia.

## 6. Training

**Perché è veloce.** Non per trucchi sulla scheda, ma perché c'è poco da calcolare:

1. un gettone è una **nota**, non un campione: tre minuti di canto sono ~600 gettoni invece di 8 milioni di campioni;
2. niente disco: la banca di melodie (5 MB) si carica una volta; cantanti, esperti e il resto delle canzoni nascono sulla scheda, sempre nuovi;
3. gli esperti costano uguale per 200 o per 2000 canzoni: se ne fanno molte insieme e servono sei passi;
4. il trasformatore gira una volta per tratto, la testa viene allenata su tre «tentativi» della stessa nota (altezze e tempi d'ascolto diversi);
5. si parte dal plug-in e non da zero, con la memoria delle frasi già derivata;
6. il tasso di apprendimento segue l'orologio: la corsa finisce sempre assestata, qualunque sia la velocità.

**Piano** (RTX 2060, 6 GB): rete live 25 minuti, rete studio 20, calibrazione e prove 5. Velocità **stimata** 0.5–1 milione di tratti al
secondo, cioè 0.7–1.5 miliardi di tratti per la rete live (fra 80 e 160 mila ore di canto simulato); si misura nel primo minuto. Il
pilota ne ha visti da 5 a 12 milioni.

**Rispetto per il computer.** Parte solo se la scheda è libera (`--wait` aspetta, senza toccare gli altri programmi), salva ogni due minuti,
riprende dopo uno spegnimento, si ferma se esiste `ML/runs/stop`.

**La banca di melodie vere** (`corpus.py`, `ML/build_corpus.py`). Da PDMX, versione 9 (CC BY 4.0; spartiti messi nel pubblico dominio dai loro
autori), solo il MIDI e la tabella, 440 MB, scaricati da `scripts/fetch_datasets.ps1 -Only pdmx` con le impronte verificate:

1. solo spartiti senza conflitto di licenza e con una voce (testo cantato, o strumento «coro»/«voce»): 30 948; letti tutti, nessun file rovinato;
2. la traccia cantata si riconosce dal nome o dallo strumento; negli inni stampati per pianoforte è la voce più alta del primo pentagramma;
3. tonalità da armatura, basso finale e profilo; fuori le linee che nessuna voce canta così (estensione, salti, durate);
4. edizioni diverse dello stesso canto riunite (almeno il 35 % degli intervalli in comune): 27 590 canzoni, 23 546 melodie;
5. **via tutto ciò che sta negli esami**: 984 canzoni, trovate dalle note, dal titolo e dalle loro altre edizioni;
6. il 4 % delle melodie (887) resta da parte per gli esami, con tutte le sue edizioni: la rete non le vedrà mai.

Restano 33 577 linee di 22 805 melodie, 4.3 milioni di note, 4.8 MB. L'archivio non viene mai estratto e i file sono trattati come non fidati:
lettore MIDI proprio, controllato con 20 000 file rovinati apposta. La banca resta su questo computer; nel repository c'è il programma che la
rifà. **Limite**: molta musica sacra e corale, poco pop.

Facoltativo, non scaricato: Belyk, Johnson, Kotz 2018 (CC0, 3.4 GB), persone vere che imitano cantando melodie note, per controllare il
simulatore dei cantanti su errori veri.

## 7. Risultati del pilota

Rete live pilota: 75 709 pesi (64 canali, 2 strati), **9 minuti su un solo thread del processore**, 8.5 milioni di tratti: circa un
centesimo di quello che vedrà la rete vera. Nessuna registrazione né melodia delle prove è stata usata per allenarla.

### 7.1 Melodie vere mai viste (livello di nota)
160 melodie della banca d'esame, 128 note, tagliate in tratti come fa il plug-in. I piloti hanno sentito solo melodie generate. Quota di tempo
sulla nota intesa:

| | preciso | calante | stretti | amatore | scarso | perso |
|---|---|---|---|---|---|---|
| nota più vicina | 0.993 | 0.772 | 0.717 | 0.832 | 0.610 | 0.440 |
| 0.7.0, Rescue | 0.961 | 0.933 | 0.827 | 0.804 | 0.632 | 0.467 |
| + memoria delle frasi, senza rete | 0.960 | 0.935 | 0.807 | 0.806 | 0.634 | 0.466 |
| **rete live pilota** | **0.990** | **0.950** | 0.849 | **0.851** | **0.679** | **0.498** |
| rete studio pilota | 0.987 | 0.956 | **0.886** | 0.853 | 0.661 | 0.485 |
| *solo la prima volta:* 0.7.0, Rescue | 0.955 | 0.927 | 0.814 | 0.798 | 0.625 | 0.459 |
| *solo la prima volta:* rete live pilota | 0.989 | 0.946 | 0.836 | 0.846 | 0.669 | 0.492 |

Il pilota supera Rescue con ogni cantante, anche la prima volta che la melodia viene cantata. **Su queste melodie la sola memoria delle frasi
vale quasi niente**: il guadagno viene dalla rete, che sa quanto fidarsi di ogni esperto e lascia stare chi canta giusto.

### 7.2 Canzoni intere nel pianificatore C++ (`run_song_benchmark.py`)
18 canti tradizionali con le loro strofe, contorno d'altezza disegnato (scivolate, attacchi, vibrato, consonanti, vagare). Quota del tempo
cantato sulla nota intesa:

| Standard | preciso | calante (−55 ct) | intervalli stretti | amatore | scarso | perso |
|---|---|---|---|---|---|---|
| 0.7.0, nota più vicina | 0.955 | 0.752 | 0.746 | 0.814 | 0.600 | 0.441 |
| 0.7.0, Rescue | 0.967 | 0.937 | 0.895 | 0.868 | 0.677 | 0.491 |
| + memoria delle frasi, senza rete | 0.969 | 0.945 | 0.878 | 0.892 | 0.698 | **0.507** |
| **+ rete pilota** | **0.972** | **0.948** | **0.898** | **0.895** | **0.711** | 0.504 |

| Live | preciso | calante | stretti | amatore | scarso | perso |
|---|---|---|---|---|---|---|
| 0.7.0, Rescue | 0.957 | 0.926 | 0.878 | 0.863 | 0.673 | 0.488 |
| **+ rete pilota** | **0.963** | **0.938** | **0.892** | **0.885** | **0.699** | **0.506** |

Dalla seconda strofa in poi, Standard: 0.967 / 0.945 / 0.913 / 0.881 / 0.694 / 0.484 → 0.974 / 0.957 / 0.929 / 0.909 / 0.735 / 0.525. I
cambi di nota dentro una nota calano per ogni cantante (0.63–0.97 → 0.55–0.95 al secondo).

### 7.3 Le 91 melodie registrate (`run_rescue_benchmark.py`, 7–25 note l'una)

| Standard | intonato | sempre calante | stretti | irregolare | scarso | disperato |
|---|---|---|---|---|---|---|
| 0.7.0, Rescue | 0.938 | 0.855 | 0.716 | 0.613 | 0.589 | 0.381 |
| + rete pilota | 0.937 | 0.842 | 0.690 | 0.609 | 0.579 | 0.381 |

**Qui il pilota è peggiore della 0.7.0**, di 0.9 punti in media. Sono brani troppo corti perché una frase torni, e la rete perde nelle prime
sei note, quando il cantante è ancora sconosciuto. La causa è stata isolata incrociando melodie e cantanti: con le melodie generate la
rete vince contro gli stessi cantanti, con queste perde. Rendere più veri gli inizi e le note ripetute ha tolto due terzi del divario
sul caso peggiore (stretti: da −5.0 a −1.6 punti a livello di nota); le melodie vere di PDMX servono a questo. Paracadute misurato: lasciare
le prime 12 note al filtro della 0.7.0 riduce il divario a livello di nota da 1.8 a 0.6 punti senza togliere nulla sulle canzoni intere.

### 7.4 Rete studio pilota (livello di nota, tratti come li sente il plug-in, 12 minuti su un thread)

| | preciso | calante | stretti | amatore | scarso | perso |
|---|---|---|---|---|---|---|
| 0.7.0, Rescue | 0.998 | 0.965 | 0.876 | 0.847 | 0.639 | 0.507 |
| rete live | 0.998 | 0.973 | 0.885 | 0.882 | 0.676 | 0.530 |
| rete studio | 1.000 | 0.980 | 0.890 | 0.887 | 0.667 | 0.472 |

La studio è migliore per i primi quattro e peggiore della live per chi è molto fuori: con poche canzoni impara in parte a memoria.

### 7.5 Tonalità non impostata (livello di nota, a meno di una trasposizione fissa)

| | preciso | calante | stretti | amatore | scarso | perso |
|---|---|---|---|---|---|---|
| nota più vicina | 0.978 | 0.640 | 0.506 | 0.621 | 0.460 | 0.332 |
| 0.7.0, Rescue | 0.941 | 0.664 | 0.578 | 0.624 | 0.471 | 0.336 |
| **tonalità e cantante insieme**, senza rete | **0.993** | **0.877** | **0.724** | **0.780** | **0.504** | **0.379** |

### 7.6 Modalità normale con garanzia (livello di nota, `α = 0.2 %`, margine 2.75)

| | preciso | calante | stretti | amatore | scarso | perso |
|---|---|---|---|---|---|---|
| nota più vicina | 0.992 | 0.760 | 0.734 | 0.812 | 0.578 | 0.448 |
| rete calibrata | **0.996** | **0.917** | **0.823** | **0.833** | **0.584** | **0.449** |

Sulle 91 melodie: intonati 0.979 → 0.979, sempre calanti 0.735 → 0.754, gli altri uguali. Nessuna riga peggiora.

### 7.7 Che cosa resta da dimostrare
Su melodie vere il pilota live chiude il 38–49 % del divario fra la 0.7.0 e il tetto dal vivo fra 20 e 110 cent, il 6 % oltre 110. Che cento
volte più dati, e melodie vere, portino la rete oltre il pilota è un'aspettativa ragionevole, non un risultato: lo dirà la sezione 8.

## 8. Quando la rete entra nel plug-in

Deciso prima del training. La rete live entra solo se, **nel pianificatore C++**:

1. sulle canzoni intere (`run_song_benchmark.py`, Live e Standard) è migliore della 0.7.0 per ogni tipo di cantante, e del pilota in media;
2. sulle melodie vere tenute da parte (7.1) è migliore della 0.7.0 per ogni tipo di cantante, anche contando solo la prima volta;
3. sulle 91 melodie registrate non è peggiore della 0.7.0 per nessun cantante (tolleranza 0.5 punti) e migliore in media;
4. in modalità normale, calibrata, nessun cantante sta peggio della nota più vicina e chi è intonato non perde nulla;
5. a interruttore spento l'uscita è identica bit per bit alla 0.7.0;
6. meno dello 0.5 % di un core.

La rete studio: il punto 2 contro la rete live. Se un punto manca, quella parte resta fuori e lo si scrive.

## 9. Limiti

- Cantanti **simulati**: il canto vero di persone stonate con la melodia nota è stato cercato e, libero, quasi non esiste.
- «Sbaglia in modo diverso ogni volta» è vero in media; chi sbaglia sempre uguale non verrà corretto dalla memoria (e nemmeno peggiorato).
- La prima volta che una frase viene cantata non c'è nulla da ricordare: lì contano solo cantante e tonalità.
- Oltre un semitono e mezzo di errore casuale nessun metodo indovina: serve la guida, che resta la strada migliore quando c'è.
- Nessuna prova d'ascolto.

## 10. Fonti

- Pfordresher, Brown, Meier, Belyk, Liotti 2010, *Imprecise singing is widespread*, JASA 128(4) ([scheda](https://experts.mcmaster.ca/scholarly-works/1422233), letto il riassunto)
- *How Far Back Should a Transformer Look? Repetition and Copying in Music Sequence Models*, 2026 ([arXiv 2610.02837](https://arxiv.org/abs/2610.02837))
- Kim, Na, Choi, Kim 2025–2026, *BERT-APC* ([arXiv 2511.20006](https://arxiv.org/abs/2511.20006)): il contesto musicale vale 18 punti sui cantanti molto stonati, 0.8 su quelli moderati; 12 strati, 768 canali, non causale
- *Reference-Free Singing Pitch Correction via Music-Constrained Sequence Editing*, 2026 ([arXiv 2610.11524](https://arxiv.org/abs/2610.11524)): coppie vere dilettante/professionista, da 73.3 a 83.4 %
- *MIDIBack*, 2026 ([arXiv 2609.28008](https://arxiv.org/abs/2609.28008)): l'accompagnamento vale 45 punti a chi è fuori tonalità, meno di 2 a chi stona nota per nota
- Liu, Akama 2026, *Self-supervised restoration of singing voice degraded by pitch shifting* ([arXiv 2601.10345](https://arxiv.org/abs/2601.10345)): una rete a diffusione migliora le distanze statistiche, ma resta sopra il PSOLA in distanza spettrale
- Angelopoulos, Bates, Fisch, Lei, Schuster 2022, *Conformal Risk Control* ([arXiv 2208.02814](https://arxiv.org/abs/2208.02814))
- Radev et al. 2023, inferenza bayesiana ammortizzata: minimizzare la log-verosimiglianza negativa equivale a minimizzare la divergenza KL dalla posteriore ([PMLR 216](https://proceedings.mlr.press/v216/radev23a/radev23a-supp.pdf))
- Smith, Waterman 1981, allineamento locale di sequenze
- Dati: PDMX (Long, Novack, Berg-Kirkpatrick, McAuley 2025, [arXiv 2409.10831](https://arxiv.org/abs/2409.10831), [Zenodo 15571083](https://zenodo.org/records/15571083)), Belyk et al. ([Zenodo 5001716](https://zenodo.org/records/5001716))
