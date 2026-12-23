# ZYGOTE TUNE — Reti neurali: che cosa possono dare, come sono fatte, come si allenano

Stato: filtro esatto, reti, simulatore, motore C++ (dal vivo e su una ripresa intera) e programma di training pronti e provati per intero, anche sulla
scheda; **reti non ancora allenate sul serio**. Nel plug-in pubblicato non è cambiato nulla.

**In breve.** Quasi tutto il guadagno viene dalla matematica esatta, che non ha bisogno di training: sulle canzoni intere, dal vivo, +2.3 punti del tempo
cantato con la tonalità impostata e +11.8 senza, contro la 0.7.0. Le reti aggiungono poco, ma in modo misurabile, in due posti: dal vivo **senza
tonalità** e **a ripresa finita**. Dal vivo con la tonalità non aggiungono niente, e lì non si usano (sezione 7.3).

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

## 2. Dov'è il margine

La ricerca della 0.5.0 concludeva: «il limite è l'informazione, non il metodo». Prima di scrivere una rete si misura quanto resta. Quota del
tempo cantato sulla nota intesa, Live, media di sei tipi di cantante (da preciso a perso), **nelle domande che il pianificatore C++ fa
davvero**: ogni pezzo di nota, dal primo istante, scivolate comprese (sezione 7.1).

| | nota più vicina | 0.7.0, Rescue | tetto onesto | cantante noto in anticipo |
|---|---|---|---|---|
| tonalità impostata, 91 registrazioni brevi | 0.635 | 0.702 | 0.703 | 0.772 |
| tonalità impostata, 18 canzoni intere | 0.732 | 0.815 | 0.836 | 0.847 |
| tonalità impostata, melodie vere tenute da parte | 0.698 | 0.763 | 0.782 | 0.816 |
| **nessuna tonalità** (Chromatic), 91 registrazioni | 0.545 | 0.550 | **0.687** | |
| **nessuna tonalità**, 18 canzoni intere | 0.565 | 0.597 | **0.820** | |
| **nessuna tonalità**, melodie vere | 0.550 | 0.580 | **0.773** | |

Il *tetto onesto* impara il cantante solo dalle note già cantate, ma ne conosce il nome vero; senza tonalità, conosce anche quella.

- **Con la tonalità impostata il margine è piccolo**: 0–2 punti. La 0.7.0 fa già quasi tutto quello che si può fare dal vivo. Chi promette di
  più misura male (l'avevamo fatto anche noi: vedi 7.5).
- **Senza tonalità il margine è enorme**: 14–22 punti. Ed è il caso di partenza: il plug-in si apre su Chromatic, e nessun correttore fa
  altro che il semitono più vicino.
- **A registrazione finita** (Pitch Editing Studio) si conosce anche ciò che viene dopo: altri 1–6 punti.
- **Le frasi che tornano**: una memoria perfetta varrebbe 5 punti ad amatori e scarsi ogni volta che la frase torna (un terzo del tempo nelle melodie
  vere, di più nelle canzoni a strofe), con la tonalità impostata (Pfordresher et al. 2010: gli imprecisi, che sbagliano ogni volta in modo diverso,
  sono la maggioranza).

Senza tonalità e senza accompagnamento, una canzone cantata mezzo semitono sotto **è** la stessa canzone in un'altra tonalità: dalla sola voce
non si può sapere quale delle due. Si chiede allora che tutta la melodia resti in *una*: gli esami senza tonalità valgono a meno di una
trasposizione fissa per tutta la canzone.

## 3. Formulazione

Un *tratto* è un pezzo di canto fra due mosse dell'altezza: altezza media `y_j` (semitoni sopra una tonica), durata, quanto di essa ha riposato,
silenzio prima. Sono 4–6 al secondo; un terzo sono ritagli di scivolate e attacchi. Si cerca la nota intesa `n_j`.

### 3.1 Il filtro esatto — `SongFilter`, `ML/zt_ml/filter.py`
Un cantante è uno scarto, un fattore degli intervalli e un errore tipico; una canzone ha una di 24 tonalità ed è di uno di due tipi (canzoni;
triadi, cioè arpeggi e vocalizzi). Dati questi, una nota dipende da quella che la precede e da nient'altro, e quale fosse quella precedente si giudica
dalla sua altezza. Quanto bene uno stato spiega la canzone è allora una **somma sui tratti**, e la posteriore in ogni punto è il softmax di una somma
progressiva. Nessun ciclo lungo la canzone, quindi tutto insieme sulla scheda e un passo per tratto dal vivo:

```
log P(stato | y_1 … y_{j−1}) = log prior + Σ_{i<j} 0.993^(j−i) w_i log( 0.94 · Σ_n E_k(n) f(y_i | n, cantante) + 0.06/12 ) + cost
E_k(n) = ½ s D_k(n) + ½ √s Σ_m P(m | y_l, stato) T_k(n | m)          m: la nota di l, l'ultimo tratto prima di i che ha riposato
```

- 2 × 609 stati con la tonalità impostata (29 scarti × 7 fattori × 3 errori); 2 × 3528 senza (7 × 7 × 3 × 24 tonalità, scarto entro mezzo semitono);
- `f` è una *t* di Student, più larga sulle note corte; `w_i` cresce con il tempo di riposo; il 6 % dei tratti può essere qualunque cosa;
- `D`: quanto spesso compare ogni grado. Contato su 21 918 melodie vere e mescolato col profilo che Rescue usa dalla 0.5.0: sulle canzoni i due si
  equivalgono, su frammenti ed esercizi il secondo vale 2–5 punti. Il secondo tipo di melodia, le triadi, è raro (7 %). Quale dei due è, lo decidono le
  note cantate;
- **`T`: dove vanno le melodie da ogni grado** (passi contati sulle stesse melodie, `steps.py`, `MelodyTables.h`). Pesarli **insieme** a cantante e
  tonalità, e non dopo, è ciò che distingue «canta 55 cent sotto» da «45 sopra un'altra nota»: +1.9 punti (da +1.1 a +2.9) su 145 melodie di training
  con la tonalità, +0.7 senza;
- **`s`, il fattore degli intervalli, davanti al profilo è lo jacobiano**: con intervalli stretti ci sono più note per semitono cantato, e senza quel
  fattore un cantante «strettissimo» spiega qualunque cosa. I passi, che sono già una probabilità completa, in teoria non ne vorrebbero; ma i tratti
  veri si portano dietro pezzi di strada che accorciano ciò che si sente, e la sua radice va meglio (misurato, non dedotto);
- **il prior dice com'è un cantante prima che canti**, ed è ciò che l'utente ha detto con **Rescue Amount** (`b`, da 0 a 1): `(1 − b)·chiunque + b·chi ha
  bisogno di Rescue`. Nella seconda folla gli intonati sono metà, gli scarti ovunque, gli errori più grandi. I cantanti simulati vengono dalle stesse
  due folle e la rete legge `b`: in modalità normale (`b = 0`) nessuno ha detto niente, e si presume che chi canta canti bene;
- **senza tonalità ogni nota tiene un nome solo.** Lo scarto si conosce solo su un cerchio: chi canta 55 cent sotto è anche 45 sopra nella tonalità
  accanto, e i nomi delle note saltavano dall'una all'altra. Entro 25 cent, e finché del cantante si sa poco, vale il nome più vicino; oltre, si tiene il
  lato da cui il cantante ci è arrivato, fino a 75 cent. Chi è a metà fra due semitoni guadagna fino a 19 punti; nessuna canzone su 240 di cantanti
  intonati viene chiamata un semitono più in là (con la prima regola provata, senza la seconda condizione, erano 6);
- **le canzoni si ripetono**: dove le ultime sei note che hanno riposato erano già andate allo stesso modo, in altezza e ritmo, ci si aspetta di nuovo ciò
  che venne allora (in studio tre prima e tre dopo, contro tutto il resto della ripresa). In forma chiusa: su 100 melodie di training +0.5 punti (da +0.3
  a +0.8) con la tonalità e +0.3 senza; sulle canzoni intere +1.1 dal vivo e +1.3 in studio, per ogni tipo di cantante. Una rete pilota, dopo 1.75
  milioni di tratti, guardava il punto giusto della frase il 4 % del tempo;
- **la stessa nota venti volte non sono venti prove**: con la tonalità impostata una nota ripetuta conta un quarto (un salmo su un tono solo faceva
  sembrare calante chi cantava giusto). Senza tonalità conta per intero: è lei a dire la tonalità;
- **chi pesa la nota in corso**: con la tonalità, 32 stati estratti a passi regolari della cumulata bastano (sommarli tutti non cambia niente); senza,
  48 melodie si dividono quei 32 e sulle registrazioni si perdono 1.5 punti: lì si sommano tutti i 147 cantanti, ognuno con le note che ci si
  aspetta da lui in tutte le tonalità insieme. Ciò che si sa del cantante (scarto, intervalli, errore, quanto è intonato) è sempre esatto.

Non impara niente e non ha bisogno di training: **è il motore che il plug-in usa anche senza rete**. A ripresa finita la somma si fa dai due lati
(`SongFilter::readTake`), e ciò che viene dopo un tratto conta senza il legame con lui, altrimenti la sua stessa altezza tornerebbe indietro per quella
strada. Le costanti sono state riviste su melodie di training con il simulatore corretto: ottimo piatto, nessuna sposta più di 0.3 punti.

### 3.2 La rete — `IntentNet`, `ML/zt_ml/intent.py`
È **propagazione delle credenze srotolata**: ogni strato è un giro completo dello stesso ragionamento, esatto dove si può, imparato dove no.

| Pezzo | Che cosa decide | Come |
|---|---|---|
| 0 | prima credenza: singole note, cantante e tonalità insieme | il filtro 3.1 |
| G | questo tratto è una nota o la strada verso la prossima? | piccola rete su durata, riposo, silenzi, passo |
| K | la tonalità | somma progressiva di quanto ogni tonalità spiega le note credute, da ciò che l'utente ha impostato (creduto all'88 %, la relativa al 12 %) o da niente |
| M | le abitudini di questo cantante | minimi quadrati pesati in forma chiusa su note credute e altezze: scarto, fattore, errore; memoria lunga e corta |
| – | che cosa conta, qui | un blocco di trasformatore causale legge tratti, abitudini e credenze del giro prima |
| P | che cosa viene dopo | miscela di: ciò che si aspetta il filtro; gradi della tonalità di questo giro; passi delle melodie vere dall'ultima nota **vera** (i ritagli si saltano); puntatore che copia ciò che si è creduto dove la canzone andava allo stesso modo |
| E | la nota | regola di Bayes; la nuova credenza va al giro seguente |

```
log q(n) = a·log[ Σ_k K(k) ( v₀ D_k(n) + v₁ Σ_i G(i) Σ_m q'_i(m) T_k(n | m) ) + v₂ Σ_i A(i) q'_i(n) + v₃ E(n) ] + m(n) + b·log f(y | n) − log Z
```

- **L'ultima nota vera** prima di ogni punto, `Σ_i g_i q_i Π_{i<k<j}(1 − g_k)`, si calcola in cinque raddoppi invece che nota per nota.
- `f` è una miscela di *t* di Student (com'è di solito, com'è ultimamente, intonato, qualunque cosa) più ciò che dice il filtro; il gradiente è scritto a
  mano, in un passaggio invece di trenta.
- La domanda porta con sé l'altezza sentita **finora**, da quanti secondi e quanto ha riposato: la rete sa quanto fidarsi di 20 ms.
- **Prima di qualunque training risponde come il filtro**: si parte da lì e si impara solo la differenza.
- Versione studio: gli stessi giri, prima e dopo ogni nota.

### 3.3 Che cosa si insegna
Entropia incrociata della nota che si sta cantando, pesata col tempo cantato, in momenti qualunque di ogni tratto: il minimo è la posteriore vera
del simulatore. In più, **il simulatore sa tutto ciò che un giro deve scoprire per strada**, e a ogni pezzo si insegna il suo mestiere: quali
tratti sono note (G), la tonalità (K), dove il cantante mirava senza l'incidente del momento (M), quanto sbaglia, quale nota della frase già cantata sta
tornando (A). Sono bersagli con molto meno rumore della risposta finale; a parità di passi il pilota impara di più (0.760 contro 0.752
dopo 400 passi). Senza tonalità vale qualunque trasposizione, purché la stessa per tutta la canzone.

### 3.4 Non nuocere a chi canta giusto — `ML/zt_ml/calibrate.py`
Due numeri, ognuno con la tonalità e senza, trovati su cantanti simulati intonati e sentiti come li sente il pianificatore, in ogni momento di
ogni nota.

**Modalità normale: il margine `τ`.** La rete cambia la nota più vicina solo se la propria è almeno `e^τ` volte più probabile. Il danno (tempo in cui la nota
più vicina era giusta e la rete la lascia) può solo scendere al crescere di `τ`, quindi vale il controllo conforme del rischio
(Angelopoulos et al. 2022): il più piccolo `τ` con `(N·danno medio + 1)/(N + 1) ≤ α` garantisce danno atteso ≤ `α` sulla prossima canzone di
un cantante intonato, qualunque sia la rete. `α = 0.2 %` del tempo. L'ipotesi è che quella canzone somigli a quelle di calibrazione: è una garanzia
statistica, non assoluta. Se nessun valore basta, il programma si ferma invece di promettere.

**Rescue: la guardia `g`.** La nota più vicina vale `e^(g·c)` volte di più, dove `c` è la probabilità che questo cantante sia intonato (errore piccolo, scarto
sotto 0.3 semitoni, intervalli giusti). Ogni briciola di guardia è tolta a chi ha bisogno di Rescue, quindi si prende la più piccola con cui gli intonati
stanno sulla nota giusta **quanto con la 0.7.0** (non mezzo punto di meno, con il 95 % di sicurezza, canzone per canzone). Prima si chiedeva un danno sotto
il 2.5 %: la 0.7.0 stessa ne fa il 3.3 % con la tonalità e il 2.5 % senza, e obbedire costava 0.9 punti a tutti gli altri.

La promessa costa `1/N` del danno permesso: con 600 canzoni se ne mangiava quasi tutto, e il margine diventava così largo che con la tonalità impostata non
si correggeva mai niente. Con 3000 la stessa promessa si mantiene con un margine utile (7.4). La calibrazione segue la regola del motore: dodici istanti
di ogni tratto, in fila, e una nota presa al posto della più vicina che si lascia solo sotto metà margine.

## 4. Simulatore

**Melodie** (`songs.py`): 65 % vere, dalla banca della sezione 6; 25 % generate (`melody.py`: canzoni molto ripetitive, pentatoniche); 10 % **esercizi**
(scale, arpeggi, terze, ottave: è ciò che si canta per provare un plug-in).

**Che cosa ha impostato l'utente**: la tonalità giusta; niente (Chromatic, 35 % delle canzoni); la relativa, o una scala con altre note (13 %).

**Cantanti** (`singer.py`), da due folle mescolate da Rescue Amount: chiunque (due su cinque precisi) e chi ha bisogno di Rescue (uno su sette). Una canzone
su quattro è in modalità normale, le altre a un Amount qualunque. Scarto, fattore degli intervalli, errore per nota (*t* di Student, 7 gradi), riferimento che vaga, errori che
tornano con la frase (20–90 % della varianza) e, in chi è impreciso, si trascinano; prime note di frase basse; estremi attirati verso il centro; note
sbagliate. Metà canta su una base: scarto piccolo, niente deriva. Misure nostre su 40 canzoni di 29 cantanti veri (vocadito, note scritte da
due musicisti):

| durata della nota | < 0.15 s | 0.15–0.3 | 0.3–0.6 | > 0.6 |
|---|---|---|---|---|
| errore mediano (semitoni) | 0.35 | 0.27 | 0.20 | 0.11 |

Correlazione fra errori vicini −0.03; intervalli 2 % più piccoli; semitoni cantati 0.15–0.26 troppo larghi e toni 0.22–0.25 troppo stretti. Oltre i buoni
cantanti, misure pubblicate su circa 2000 persone:

| | valore | chi | fonte |
|---|---|---|---|
| errore d'intervallo, canzone nota | mediana 48 cent; 14 % oltre 100 | 1189 | Yeom 2022 |
| idem; dispersione della stessa altezza | 48 ± 21; 36–41 | 50 | Berkowska, Dalla Bella 2013 |
| errore di nota, dilettanti | 19 ± 5 cent | 24 | Mauch 2014 |
| note oltre 50 cent, altezza data | 21 % volontari, 44 % studenti | 1046 | Pfordresher 2021 |
| scarto medio, imitazione | −48 cent; oltre 50 nel 31 % | 45 | Pfordresher 2010 |
| intervalli cantati / dovuti | 0.88; scarsi 0.69 | 79 | Pfordresher, Brown 2007 |
| deriva in 50 note | 17 cent | 24 | Mauch 2014 |
| quota dell'errore che si ripete | 0.49, 0.87, 0.37 | 3 | Dai 2015 |

**Che cosa sente il plug-in** (`hearing.py`, `ML/build_hearing.py`). Non è modellato: è **copiato**. Venti canzoni vere, fuori da ogni esame, passano nel
pianificatore C++ a otto intonazioni diverse, Live e Standard, con la tonalità e senza. Ogni nota simulata prende poi un tratto vero che portava **una** nota,
di durata simile e alla stessa distanza dal confine fra due note della scala; ogni passo prende un passo vero di ampiezza, pausa e durate simili, con
i suoi ritagli; ogni domanda è un momento vero, dopo altrettanti secondi: una voce si assesta nel suo tempo, per quanto lunga sia la nota. Due note
vengono sentite come una sola con la frequenza misurata, per intervallo, pausa e durata della più breve (un semitono legato fra note brevi: 26–48 %;
oltre 0.4 s mai). Le pause fra le note vengono dalle voci: gli spartiti sono legati al 91 %, le voci al 38 %.

Quanto spesso l'altezza sentita dista più di mezzo semitono dalla nota, dopo tanti secondi:

| | 0–0.05 s | 0.05–0.1 | 0.1–0.2 | 0.2–0.4 | oltre |
|---|---|---|---|---|---|
| le voci copiate | 0.385 | 0.164 | 0.064 | 0.006 | 0.003 |
| simulatore, cantante preciso | 0.412 | 0.218 | 0.119 | 0.043 | 0.023 |
| registrazioni d'esame, intonato | 0.225 | 0.180 | 0.057 | 0.032 | 0.039 |
| simulatore prima della correzione (7.5) | 0.401 | 0.247 | 0.154 | 0.100 | 0.074 |

## 5. Nel plug-in

| Dove | Chi decide | Che cosa decide | Latenza in più | Costo |
|---|---|---|---|---|
| Live, Standard, High, Ultra, tonalità impostata | filtro esatto | nota intesa, dal primo istante (col lookahead che c'è già, con più nota già sentita) | 0 | < 0.1 % di un core |
| gli stessi, nessuna tonalità | filtro esatto e rete live | come sopra | 0 | < 0.3 % |
| Pitch Editing Studio | filtro esatto e rete studio, su tutta la ripresa (`TakeReader`) | bersaglio di ogni nota, modificabile a mano | – | in sottofondo |

Ogni file di rete dice per quali canzoni è stata fatta (con la tonalità, senza); altrove il motore fa da sé.

Dal vivo la rete avanza di un passo quando un tratto comincia (si sa già quanto silenzio c'è stato) e risponde finché dura. Misurato nel motore C++ su un
computer occupato: filtro 117 µs per tratto; rete da 36–85 mila pesi 180 µs per tratto e 6 µs per sguardo. Ricorda 512 tratti. C++ e PyTorch danno la
stessa nota in 720 tratti su 720 (718 con una delle tre reti a caso), e il filtro da solo differisce di 0.00001. File `ZTN2`, con pesi, canzoni di
prova con le risposte e firma; un file rovinato viene rifiutato.

- **Rescue** (`rescueMemory`): Amount è il `b` della 3.1; **Learn** mescola la risposta con quella di un cantante mai sentito; accordi e guida come prima.
- **Modalità normale** (`smartNotes`): la nota più vicina, tranne quando un'altra supera il margine; una nota messa al posto della più vicina si lascia
  meno facilmente di quanto si prenda (metà margine), così non sfarfalla.
- **Studio** (`TakeReader`): i tratti che il pianificatore ha davvero tagliato, riletti dai due lati a ripresa finita.

Tutto è dietro interruttori di ricerca spenti, senza parametri nel plug-in: l'uscita pubblicata non cambia di un bit (36 rendering e 546 piani uguali
byte per byte alla 0.7.0).

## 6. Training

**Perché è veloce**: un gettone è un tratto e non un campione; niente disco (la banca, 5 MB, e la tabella dell'ascolto, 2 MB, si caricano una volta); canzoni,
cantanti e ascolto sono poche centinaia di operazioni per un gruppo di qualunque dimensione; nessun ciclo lungo la canzone; il puntatore non scrive
mai la tabella J × J; il tasso di apprendimento segue l'orologio. Il filtro esatto, che non ha gradiente, tocca più della metà dei byte di un passo: è scritto
come prodotti di matrici piccole e poche operazioni sul posto (a 16 bit, come sulla scheda, differisce di 0.0009 nat).

**Quanto è veloce davvero** (RTX 2060, 6 GB). La scheda non è mai stata usata: la velocità non è misurata, è **contata**. Un passo vero su una scheda
immaginata: 32 768 tratti, 11 mila operazioni, 85 GB letti e scritti, 380 miliardi di operazioni in virgola mobile. Con memoria e calcolo fra il 40 e il
75 % di quanto dichiarato dal costruttore: 0.41–0.74 s, cioè **45–80 mila tratti al secondo**. (La stima precedente, 150–300 mila, era a occhio, ed era
sbagliata.) `ML/tests/on_card.py` la misura in due minuti quando la scheda è libera, senza tenere niente.

| Parte | Minuti | Che cosa la decide |
|---|---|---|
| rete live | 25 | l'orologio: il programma si ferma al minuto stabilito, a qualunque velocità; 65–120 milioni di tratti, 40–70 volte il pilota |
| rete studio | 20 | l'orologio; 55–95 milioni |

I minuti di training quindi sono esatti; **quanto migliora la rete no**, quello si sa solo dopo. Memoria: 100–120 KB per tratto; nel primo mezzo minuto il
programma prova gruppi da 16 a 65 mila tratti e tiene il più veloce che ci sta. Il resto (attesa della scheda, calibrazione, esportazione, controllo in
C++, esami, pianificatore) è provato per intero con `run_all --rehearse` (7.6).

**Rispetto per il computer.** Parte solo se la scheda è libera (`--wait` aspetta, senza toccare gli altri programmi), salva ogni due minuti,
riprende dopo uno spegnimento, torna all'ultimo stato buono se un numero smette di essere tale, si ferma se esiste `ML/runs/stop` (e una corsa fermata non
passa per finita).

**Controlli prima di partire** (`ML/tests`), tutti superati:

| Controllo | Che cosa esclude |
|---|---|
| cambiare il futuro non cambia il passato, bit per bit | fughe di informazione nella rete live |
| cambiare ciò che sta oltre la fine non cambia nulla; una canzone non dipende dalle altre del gruppo | riempimento letto come musica |
| sei canzoni imparate a memoria (0.99 di tempo giusto) | pezzi che non imparano |
| gradiente scritto a mano contro differenze finite; catena delle note vere contro la definizione | errori di matematica |
| un passo intero su una scheda **immaginata** (tensori finti) | dispositivi e precisioni sbagliati, attese inutili, senza occupare la scheda |
| mezza precisione contro intera, per i blocchi e per il filtro | perdite numeriche |
| C++ contro PyTorch, pesi a caso, con e senza tonalità, dal vivo e su una ripresa intera | un plug-in che non fa ciò che si è allenato |
| fermata a metà e ripresa; un peso avvelenato a metà corsa | corse perse, o corse a metà prese per finite |

**La banca di melodie vere** (`corpus.py`, `ML/build_corpus.py`). Da PDMX, versione 9 (CC BY 4.0; spartiti messi nel pubblico dominio dai loro
autori), solo il MIDI e la tabella, 440 MB, scaricati da `scripts/fetch_datasets.ps1 -Only pdmx` con le impronte verificate:

1. solo spartiti senza conflitto di licenza e con una voce (testo cantato, o strumento «coro»/«voce»): 30 948; letti tutti, nessun file rovinato;
2. la traccia cantata si riconosce dal nome o dallo strumento; negli inni stampati per pianoforte è la voce più alta del primo pentagramma;
3. tonalità da armatura, basso finale e profilo; fuori le linee che nessuna voce canta così (estensione, salti, durate);
4. edizioni diverse dello stesso canto riunite (almeno il 35 % degli intervalli in comune): 27 590 canzoni, 23 546 melodie;
5. **via tutto ciò che sta negli esami**: 984 canzoni, trovate dalle note, dal titolo e dalle loro altre edizioni;
6. il 4 % delle melodie resta da parte per gli esami (860; altre 27, note a metà da una linea di training, sono passate di là).

Restano 33 577 linee di 22 805 melodie, 4.3 milioni di note, 4.8 MB. L'archivio non viene mai estratto e i file sono trattati come non fidati:
lettore MIDI proprio, controllato con 20 000 file rovinati apposta. La banca resta su questo computer; nel repository c'è il programma che la
rifà. **Limite**: molta musica sacra e corale, poco pop.

Facoltativo, non scaricato: Belyk, Johnson, Kotz 2018 (CC0, 3.4 GB), persone vere che imitano cantando melodie note, e la tabella pubblica di Dai
2015 (39 cantanti, tre ripetizioni, 21 762 note): direbbero quanto degli errori si ripete.

## 7. Risultati, prima del training vero

### 7.1 Come si misura
Le domande sono quelle che il pianificatore C++ fa davvero (`ML/build_replay.py`): 91 registrazioni brevi, 18 canzoni intere, sei tipi di cantante, Live. Differenza
dalla 0.7.0 in punti del tempo cantato, appaiata per brano, con l'intervallo al 95 % di un bootstrap sui brani.

### 7.2 La matematica da sola, nessun training (versione attuale, protezione spenta)

| | nota più vicina | 0.7.0 | adesso | differenza dalla 0.7.0 |
|---|---|---|---|---|
| tonalità impostata, registrazioni brevi | 0.635 | 0.701 | 0.693 | −0.8 (da −1.7 a −0.0) |
| tonalità impostata, canzoni intere | 0.732 | 0.814 | 0.822 | +0.8 (da +0.1 a +1.5) |
| **nessuna tonalità**, registrazioni brevi | 0.545 | 0.551 | 0.585 | **+3.4** (da +2.4 a +4.4) |
| **nessuna tonalità**, canzoni intere | 0.565 | 0.598 | 0.703 | **+10.6** (da +8.0 a +13.3) |

### 7.3 Reti pilota
Versione precedente (senza i due tipi di melodia e senza protezione), 121 mila pesi, 17 minuti su un thread, 1.75 milioni di tratti: −0.8 (da −1.9 a +0.2), **+1.5** (da +0.4 a
+2.3), **+4.3**, **+11.2** nello stesso ordine; il punto di partenza di allora era −1.9, +0.9, +2.9, +11.0. Il training quindi aggiunge, ma poco: con la tonalità
impostata il tetto è a 1–2 punti. Nel pianificatore C++ chi canta preciso passava da 0.957 a 0.951: per questo ora due cantanti simulati su cinque sono
precisi e c'è la protezione della 3.4. **Il pilota della versione attuale non è ancora stato fatto.**

### 7.4 Protezione per chi è intonato (senza training)

| forza | 0 | 1 | 2 | 4 |
|---|---|---|---|---|
| registrazioni, intonato | 0.965 | 0.968 | 0.972 | 0.972 |
| registrazioni, media dei sei | 0.693 | 0.689 | 0.687 | 0.683 |
| canzoni, media dei sei | 0.822 | 0.822 | 0.821 | 0.821 |

### 7.5 Errori trovati prima del training
I numeri dei primi piloti, in questo documento fino al 23 dicembre, venivano da esami troppo gentili e sono stati tolti.

| Errore | Effetto |
|---|---|
| le note brevi non arrivavano mai alla rete (40–46 % delle note vere) | melodia spezzata a ogni seconda nota |
| durate dette a metà, silenzi persi | allenata su un mondo, usata in un altro |
| primi istanti di una nota simulati 2–4 volte troppo puliti | sicura troppo presto, proprio in Live |
| pause e deriva dei cantanti inventate | note unite che nessuno unisce |
| Chromatic, la scala di partenza del plug-in, mai vista | peggio della nota più vicina |
| jacobiano mancante nel filtro | «intervalli strettissimi» spiegavano tutto |
| profilo dei gradi inadatto a frammenti ed esercizi | −1.5 punti sulle registrazioni brevi |
| futuro e riempimento visibili, gradienti infiniti | esami falsi, corse perse |
| 27 melodie d'esame presenti anche nel training | esami troppo facili |
| una corsa fermata passava per finita; garanzia stampata anche se impossibile | risultati falsi |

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
