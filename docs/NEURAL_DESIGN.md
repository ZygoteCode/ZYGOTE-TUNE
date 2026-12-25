# ZYGOTE TUNE — Reti neurali: che cosa possono dare, come sono fatte, come si allenano

Stato, 25 dicembre 2026: il motore esatto, la base ascoltata, READ TAKE e due reti sono **nel plug-in** (0.8.0). Il training ufficiale è stato fatto la sera del 25 dicembre, su ordine del
proprietario: 22.8 minuti di training, 31.6 in tutto (sezione 6). Le reti nel plug-in passano le regole della sezione 8.

**In breve.** Quasi tutto il guadagno viene dalla matematica esatta, che non ha bisogno di training: persone vere, due canzoni intere, contro la 0.7.0, dal vivo +1.7 punti del tempo cantato con la tonalità
impostata e **+16.6 senza**, a ripresa finita +2.9 e **+20.0**. Le reti aggiungono altri 0.2–2 punti in due posti: dal vivo **senza tonalità** e **a ripresa finita**. Dal vivo con la tonalità, e in modalità
normale, non aggiungono niente, e lì non si usano (7.3).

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
- **il riferimento di chi canta si muove** (dopo le prime reti; 25 dicembre). Su 78 registrazioni vere di 39 persone che cantano da sole (`ML/build_people.py`) si sposta di
  0.9 semitoni nel corso di una canzone (mediana; oltre 2.3 in una su dieci). Lo scarto non è più una costante dimenticata piano piano, ma **cammina**: da un tratto al
  prossimo si allarga di 0.07 semitoni, e con probabilità 0.01 (0.002 a ripresa finita) tutto ricomincia. La somma progressiva diventa un passo di filtro di Markov, avanti
  dal vivo e avanti-indietro in studio. Tonalità impostata, persone vere: 91.3 → 94.2 % dal vivo (0.7.0: 92.2), 93.3 → 96.9 in studio (93.7);
- **senza tonalità: la tonalità ha un nome che resta, il cantante un riferimento che cammina** (`_wandering`; 25 dicembre, al posto di due filtri e tre regole scritte a mano).
  Lo stato è (tipo di melodia, nome della tonalità, distanza `x` del riferimento dalla tonalità da −3.4 a +3.4 semitoni, abitudini): 48 × 49 × 21. Che cosa un tratto dice di uno stato
  dipende solo dalla tonalità *come viene cantata* (un semitono più su per ogni semitono di `x`) e dallo scarto entro mezzo semitono: gli stessi 7 056 numeri di prima, letti sette volte.
  Fra un tratto e il prossimo `x` cammina (0.07 semitoni; 0.04 per chi sbaglia poco, che scivola piano); con probabilità 0.01 (0.002 in una ripresa; un decimo per chi è preciso) il
  cantante riprende da un'altra parte, nella stessa tonalità; con 0.002 (0.0007) **la canzone cambia tonalità e il cantante resta dov'è**;
- **chi trova la tonalità è chi sta fermo** (`_standing`): un cantante libero di camminare spiegherebbe qualunque tonalità. È la vecchia somma con memoria 0.993, con la stessa probabilità di
  cambio; i suoi nomi si danno per dove il riferimento è stato, in media, nel tempo che ricorda. Il prodotto dei due decide le note;
- **un nome solo per ogni nota.** Chi canta 55 cent sotto è anche 45 sopra nella tonalità accanto. Si segue il riferimento entro mezzo semitono dal punto più probabile, e lo si lascia solo per
  un altro quattro volte più probabile (`_kept`). Dentro quella finestra ogni scarto ha un nome solo: sette giri di conti diventano uno;
- **la canzone che cambia tonalità** è la prova che ha dato forma al modello: nell'ultimo ritornello molte canzoni salgono di un semitono o di un tono, e chi canta resta intonato. Senza il
  cambio fra gli stati il motore lo prendeva per un cantante diventato crescente e lo riportava nella tonalità vecchia: modo normale, cantanti intonati, ultima parte un semitono più su: 57 % sulla nota giusta, dove la nota più
  vicina ne dà 85. Ora 85 (e 88 contro 85 se la canzone non cambia); in Rescue 80. Nel modo normale, dove del cantante nessuno ha detto niente, una distanza grande conta anche come insolita (`LEASH`), e
  fra «la canzone è salita» e «il cantante è un semitono sopra» vince la prima;
- **quanto vale**, quota del tempo sulla nota giusta senza tonalità, prima e dopo: 39 persone vere che cantano da sole 84.5 → 84.3 % dal vivo, 88.6 → 90.9 in studio; 18 canzoni simulate 71.7 → 72.6 e
  77.9 → 78.8. Senza cambi di tonalità fra gli stati le persone vere arriverebbero a 86 e 92.5: chi canta senza musica scivola di due o tre semitoni, e qualche volta sembra una canzone che
  cambia. Si è scelto di non sbagliare le canzoni che cambiano davvero;
- **le canzoni si ripetono**: dove le ultime sei note che hanno riposato erano già andate allo stesso modo, in altezza e ritmo, ci si aspetta di nuovo ciò
  che venne allora (in studio tre prima e tre dopo, contro tutto il resto della ripresa). In forma chiusa: su 100 melodie di training +0.5 punti (da +0.3
  a +0.8) con la tonalità e +0.3 senza; sulle canzoni intere +1.1 dal vivo e +1.3 in studio, per ogni tipo di cantante. Una rete pilota, dopo 1.75
  milioni di tratti, guardava il punto giusto della frase il 4 % del tempo;
- **si decide per costo, non per probabilità**: fra le note possibili si prende quella con il minor costo atteso, dove uno sbaglio oltre i due semitoni conta una
  volta e mezza gli altri; e la nota presa si lascia solo se un'altra costa meno di almeno 0.03 (su 1, il costo più grande) nei primi istanti e di 0.03 + 0.55 ×
  **Syllable Hold** dopo mezzo secondo. Tenerla in base a quanto è più *probabile* l'altra, come fa la 0.7.0, conservava fino alla fine della sillaba note
  lontane prese nei primi istanti (7.5);
- **la stessa nota venti volte non sono venti prove**: con la tonalità impostata una nota ripetuta conta un quarto (un salmo su un tono solo faceva
  sembrare calante chi cantava giusto). Senza tonalità conta per intero: è lei a dire la tonalità;
- **chi pesa la nota in corso**: con la tonalità, 32 stati estratti a passi regolari della cumulata bastano (sommarli tutti non cambia niente); senza,
  48 melodie si dividono quei 32 e sulle registrazioni si perdono 1.5 punti: lì si sommano tutti i 147 cantanti (con una base ascoltata, a ognuno dei sette
  spostamenti da −3 a +3 semitoni), con le note che ci si aspetta da loro in tutte le tonalità insieme. Ciò che si sa del cantante (scarto, intervalli, errore, quanto è intonato) è sempre esatto.

Non impara niente e non ha bisogno di training: **è il motore che il plug-in usa anche senza rete**. A ripresa finita la somma si fa dai due lati
(`SongFilter::readTake`, che tiene lo stato di un tratto ogni 32 e rifà gli altri), e ciò che viene dopo un tratto conta senza il legame con lui, altrimenti la sua stessa altezza tornerebbe indietro per quella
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
- **Filtro e rete rispondono insieme** (25 dicembre): `log p = c·log p_filtro + (1 − c)·log p_rete`, con `c = 0.3 + 0.7·P(chi canta è intonato)`. Da sola la rete, senza tonalità, ogni tanto faceva
  saltare di un semitono il nome di tutte le note a metà canzone (83 % → 54 % su una registrazione vera): il filtro, che i nomi li tiene, conta sempre almeno per 0.3, e quando è sicuro che chi canta è
  intonato conta tutto. La rete impara **dentro** la miscela. Provati `c` da 0.2 a 0.7, con la precisione del cantante al posto dell'intonazione, e senza parte fissa: fra 0.2 e 0.4 non cambia niente,
  fuori si perde.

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

In modalità normale decide il filtro da solo: con la rete live il margine necessario sale da 3 a 3.75 e il risultato non migliora (7.3).

La promessa costa `1/N` del danno permesso: con 600 canzoni se ne mangiava quasi tutto, e il margine diventava così largo che con la tonalità impostata non
si correggeva mai niente. Con 3000 la stessa promessa si mantiene con un margine utile (7.4). La calibrazione segue la regola del motore: dodici istanti
di ogni tratto, in fila, e una nota presa al posto della più vicina che si lascia solo sotto metà margine.

## 4. Simulatore

**Melodie** (`songs.py`): 65 % vere, dalla banca della sezione 6, di cui **un terzo di musica moderna** (pop, rock, colonne sonore, soul, jazz …: nella raccolta è il 4 %, e chi usa un correttore canta quella;
le melodie moderne ripetono di più la stessa nota, 29 contro 24 %, e corrono di più, 2.5 note al secondo contro 2.1); una canzone su cinque **cambia tonalità**; 25 % generate (`melody.py`: canzoni molto ripetitive, pentatoniche); 10 % **esercizi**
(scale, arpeggi, terze, ottave: è ciò che si canta per provare un plug-in).

**Che cosa ha impostato l'utente**: la tonalità giusta; niente (Chromatic, 35 % delle canzoni); la relativa, o una scala con altre note (13 %).

**Cantanti** (`singer.py`), da due folle mescolate da Rescue Amount: chiunque (due su cinque precisi) e chi ha bisogno di Rescue (uno su sette). Una canzone
su quattro è in modalità normale, le altre a un Amount qualunque. Scarto, fattore degli intervalli, errore per nota (*t* di Student, 7 gradi), riferimento che vaga, errori che
tornano con la frase (20–90 % della varianza) e, in chi è impreciso, si trascinano; prime note di frase basse; estremi attirati verso il centro; note
sbagliate. Metà canta su una base: scarto piccolo, niente deriva. Chi canta da solo scivola quanto le persone vere (metà dei 39 cantanti di Dai 2015 per regolarlo, l'altra metà per controllare).
 Misure nostre su 40 canzoni di 29 cantanti veri (vocadito, note scritte da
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
| gli stessi in Rescue, nessuna tonalità | filtro esatto e rete live | come sopra | 0 | circa 0.3 % |
| gli stessi in modalità normale | filtro esatto | se lasciare la nota più vicina | 0 | < 0.1 % |
| Pitch Editing Studio | filtro esatto e rete studio, su tutta la ripresa (`TakeReader`) | bersaglio di ogni nota, modificabile a mano | – | in sottofondo |

Ogni file di rete dice per quali canzoni è stata fatta (con la tonalità, senza); altrove il motore fa da sé. Nella ripresa intera i tratti sotto 0.1 s, che non
sono quasi mai note, li legge il filtro: la rete non ne sa di più (7.3).

Dal vivo la rete avanza di un passo quando un tratto comincia (si sa già quanto silenzio c'è stato) e risponde finché dura, un giro per volta fra un frame di analisi e l'altro
([ARCHITECTURE](ARCHITECTURE.md) 8). Misurato nel motore C++ con le reti vere, da 577 mila pesi: 0.16 ms per tratto e 3 µs per sguardo. Ricorda 512 tratti. C++ e PyTorch danno la
stessa nota in 56 836 tratti su 56 849 (480 canzoni simulate, le due reti allenate) e il filtro da solo in 319 260 su 319 265. Gli altri tredici, guardati uno per
uno, sono pareggi: fra le due note (0.46291 contro 0.46283) o fra le due «ultime note vere» da cui la rete conta gli intervalli (0.2253 contro 0.2250). File
`ZTN3`, con pesi, canzoni di prova con le risposte (una con un suono più alto di ogni voce) e firma; un file rovinato viene rifiutato.

- **Rescue** (`rescueMemory`): Amount è il `b` della 3.1; **Learn** mescola la risposta con quella di un cantante mai sentito; accordi e guida come prima.
- **Modalità normale** (`smartNotes`): la nota più vicina, tranne quando un'altra supera il margine; una nota messa al posto della più vicina si lascia
  meno facilmente di quanto si prenda (metà margine), così non sfarfalla.
- **Studio** (`TakeReader`): i tratti che il pianificatore ha davvero tagliato, riletti dai due lati a ripresa finita.

Un interruttore solo, SMART NOTES, acceso nelle istanze nuove e spento nelle sessioni salvate prima: a interruttore spento e con il suono della 0.7.0 l'uscita non cambia di un bit (36 rendering e
546 piani uguali byte per byte).

## 6. Training

**Perché è veloce**: un gettone è un tratto e non un campione; niente disco (la banca, 5 MB, e la tabella dell'ascolto, 2 MB, si caricano una volta); canzoni,
cantanti e ascolto sono poche centinaia di operazioni per un gruppo di qualunque dimensione; nessun ciclo lungo la canzone; il puntatore non scrive
mai la tabella J × J; il tasso di apprendimento segue l'orologio. Il filtro esatto, che non ha gradiente, tocca più della metà dei byte di un passo: è scritto
come prodotti di matrici piccole e poche operazioni sul posto (a 16 bit, come sulla scheda, differisce di 0.0009 nat).

**Quanto è veloce davvero** (RTX 2060, 6 GB). Il 24 dicembre 60–80 mila tratti al secondo. Il filtro nuovo (3.1) ha sette volte gli stati e all'inizio portava il ritmo a 28 mila; ora, con la scheda libera,
**50 mila dal vivo e 43 mila in studio**: nella finestra seguita ogni scarto ha un nome solo (un giro di conti invece di sette), otto tratti per volta, e i gruppi di canzoni già ascoltati dal filtro
aspettano nella memoria del computer (gli ultimi quaranta) e servono sei volte ciascuno, in ordine sparso. Una rete di 577 mila pesi che vede decine di migliaia di canzoni non le impara a memoria.

**Il training si conta in dati, non in minuti**, e non lavora mai con passi sotto 24 576 tratti: il 25 dicembre, con la scheda usata anche da altri programmi, una prova di sei minuti a passi di 8 192 ha
**peggiorato** una rete buona (72.2 → 71.8 % sulle canzoni tenute da parte). Chi usa la scheda insieme ora lo allunga, non lo rovina.

**Si riparte da ciò che si sa.** I pesi di partenza sono quelli del plug-in (`--start`), non il caso: su canzoni mai sentite, sei minuti da zero portano la rete dello studio a 85.2 %, gli stessi sei
minuti dai pesi del 24 dicembre a 87.2 (il filtro da solo: 84.5).

**Il training ufficiale della 0.8.0** (`python -m zt_ml.run_all --wait`), 25 dicembre 2026, dalle 20:33: **31.6 minuti in tutto** (previsti 34), nessuna interruzione, ogni controllo superato. Prima, una prova
generale (`--rehearse`: mezzo minuto di training per rete, poi ogni parte per davvero).

| Parte | Minuti |
|---|---|
| rete live, nessuna tonalità: 20.0 milioni di tratti, 489 passi | **6.0** di training, 8.1 in tutto |
| rete studio: 45.0 milioni di tratti, 1832 passi | **16.8** di training, 18.7 in tutto |
| calibrazione, esportazione, controllo in C++ | 1.5 |
| quindici esami, con gli intervalli | 0.5 |
| pianificatore C++ vero | 3.0 |

**Che cosa ha dato: quasi niente, come previsto.** Sulle canzoni tenute da parte l'entropia incrociata passa da 0.8759 a 0.8582 dal vivo e da 0.4475 a 0.4500 nello studio, la nota giusta da 72.1 a 71.9 % e da 87.2 a
87.1. Negli esami le reti nuove da sole sono alla pari con quelle da cui erano partite: fra −0.4 e +0.3 punti dal vivo, fra −1.3 e +1.3 nello studio (meglio sulle canzoni senza tonalità, peggio sulle
registrazioni brevi). Più dati non servono: il limite è il simulatore.

**La media dei pesi** fra la rete di partenza e quella d'arrivo è una candidata sola, decisa prima di vederne gli esami: due reti che partono dagli stessi pesi stanno nella stessa valle, e il loro mezzo sbaglia
di solito meno di tutte e due. Su canzoni nuove, mai usate per scegliere (cantanti simulati su melodie tenute da parte), dà più note giuste della rete di partenza: +0.22 ± 0.09 punti dal vivo, +0.34 ± 0.14 e +0.18 ± 0.14 nello
studio con la tonalità e senza, da +0.4 a +0.7 sulle canzoni lunghe. Negli esami è la migliore delle tre in media: dal vivo +1.43 punti sul motore senza rete (quella di partenza +1.39, la nuova +1.33), nello
studio +1.46 (+1.35 e +1.37), e non sta mai più di 0.3 punti sotto quella di partenza.
Nel plug-in entra la media, per tutte e due le reti.

**Il training del 24 dicembre 2026**, dalle 20:11 alle 20:42: 30.9 minuti in tutto (previsti 31), nessuna interruzione, nessun numero perso.

| Parte | Minuti |
|---|---|
| rete live, solo canzoni senza tonalità | **10.0** di training, 1105 passi, 36.2 milioni di tratti; 11.3 con la scelta della misura del passo e gli esami da parte |
| rete studio | **15.0** di training, 1759 passi, 57.6 milioni di tratti; 16.1 in tutto |
| calibrazione, esportazione, controllo in C++ | 0.5 |
| esami, sulla scheda | 0.5 |
| pianificatore C++ vero, sul processore | 2.5 |

Canzoni mai sentite, tempo sulla nota giusta prima e dopo: live 75.1 → 76.9 %, studio 82.0 → 85.0 %. **Quanto serviva**: sugli esami veri la rete live era già
arrivata dopo tre minuti (+1.9/+1.9, ora +2.0/+1.9); la studio no (canzoni intere −0.1/+0.1 dopo tre minuti, +1.0/+1.7 dopo quindici). Altri minuti non
servirebbero: nell'ultimo quarto di ogni corsa il guadagno è di 0.1 punti.

**Rispetto per il computer.** Parte solo se la scheda è libera (`--wait` aspetta, senza toccare gli altri programmi), salva ogni due minuti,
riprende dopo uno spegnimento, torna all'ultimo stato buono se un numero smette di essere tale, si ferma se esiste `ML/runs/stop` (e una corsa fermata non
passa per finita).

**Controlli prima di partire** (`ML/tests`), tutti superati:

| Controllo | Che cosa esclude |
|---|---|
| cambiare il futuro non cambia il passato, bit per bit, anche dove nessuna nota si ferma mai | fughe di informazione nella rete live |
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

**Persone vere, lette il 25 dicembre.** Dai, Mauch, Dixon 2015 (39 cantanti, due canzoni intere, tre volte ciascuna): non ha una licenza dichiarata, quindi solo misure, mai training. È l'esame «persone vere» di 7.2, e poche
sue misure su metà dei cantanti (quanto scivola il riferimento, le code dell'errore) hanno regolato il cantante simulato. Belyk, Johnson, Kotz 2018 (CC0): 34 persone comuni imitano 45 melodie di cinque note.
Mediana e, fra parentesi, dal 10 al 90 % delle persone: scarto −0.27 semitoni (da −1.18 a −0.04), fattore degli intervalli 0.97 (da 0.76 a 1.08), errore di nota 0.94 semitoni (0.35–3.74), 0.60 dentro le cinque note;
il 36 % delle note oltre un semitono. Sbagliano molto più di chi canta una canzone che conosce, perché la melodia è nuova: misurate, non usate.

## 7. Risultati

### 7.1 Come si misura
Le domande sono quelle che il pianificatore C++ fa davvero (`ML/build_replay.py`): 91 registrazioni brevi (20 di canzoni vere, 71 di esercizi), 18 canzoni
intere, sei tipi di cantante. Differenze in punti del tempo cantato, appaiate per brano, con l'intervallo al 95 % di un bootstrap sui brani. Il
confronto che conta per una rete è con **il plug-in senza rete**, non con la 0.7.0.

### 7.2 Il motore esatto, nessun training
Rifatti il 25 dicembre con il motore della 0.8.0. Quota del tempo sulla nota intesa; fra parentesi l'intervallo al 95 %.

| | nota più vicina | 0.7.0 | ora | differenza dalla 0.7.0 |
|---|---|---|---|---|
| **78 registrazioni di 39 persone vere**, dal vivo, tonalità | 85.1 | 92.2 | 93.9 | **+1.7** (da +1.1 a +2.4) |
| dal vivo, nessuna tonalità | 68.3 | 67.6 | 84.3 | **+16.6** (da +13.6 a +19.9) |
| ripresa intera, tonalità | 86.6 | 93.6 | 96.6 | **+2.9** (da +2.1 a +3.8) |
| ripresa intera, nessuna tonalità | 71.2 | 70.8 | 90.9 | **+20.0** (da +16.2 a +23.9) |
| **18 canzoni intere**, dal vivo, tonalità | 73.2 | 81.4 | 83.6 | **+2.2** (da +1.4 a +3.0) |
| dal vivo, nessuna tonalità | 56.5 | 59.8 | 72.6 | **+12.9** (da +10.7 a +15.3) |
| ripresa intera, tonalità | 74.2 | 82.7 | 86.0 | **+3.3** (da +2.2 a +4.2) |
| ripresa intera, nessuna tonalità | 57.8 | 61.3 | 78.8 | **+17.5** (da +15.0 a +19.9) |
| **91 registrazioni brevi**, dal vivo, tonalità | 63.5 | 70.1 | 70.1 | −0.1 (da −1.0 a +0.8): pari |
| dal vivo, nessuna tonalità | 54.5 | 55.1 | 59.4 | **+4.3** (da +3.3 a +5.3) |
| ripresa intera, tonalità | 64.4 | 70.6 | 72.2 | **+1.6** (da +0.5 a +2.6) |
| ripresa intera, nessuna tonalità | 57.4 | 57.4 | 66.5 | **+9.1** (da +7.6 a +10.5) |

Le persone vere vengono da Dai, Mauch, Dixon 2015: 39 persone, allenate e no, cantano due canzoni intere come sanno. La raccolta non ha partitura: la melodia è quella su cui i cantanti concordano (97 e
93 % di loro ha ogni nota). È l'esame che ha trovato una regressione invisibile a quelli simulati (il riferimento che si muove, 3.1).

**Nel pianificatore C++ vero**, con la sua isteresi, canzoni intere e registrazioni brevi: [VALIDATION](VALIDATION.md) 8.13.

**Note sbagliate di più di due semitoni.** Fino al 24 dicembre erano più della 0.7.0 con chi canta male (scarso 4.0 % del tempo contro 2.5, in Standard). Non le
sceglieva il motore, le conservava il pianificatore: quasi due terzi di quelle in più stavano oltre i primi 0.2 s di una nota (scarso e instabile, Standard). Con la
tenuta per costo (3.1), le cui soglie sono state scelte su 150 melodie di training e non sugli esami:

| tonalità impostata, contro la 0.7.0 | nota giusta | oltre due semitoni |
|---|---|---|
| 150 canzoni di training, Standard | **+2.6** (da +1.4 a +3.7) | **−0.6** (da −1.1 a −0.1) |
| 150 canzoni di training, Live | **+2.2** (da +0.9 a +3.3) | **−0.5** (da −0.9 a −0.0) |
| 91 registrazioni, Standard | **+1.1** (da +0.2 a +2.1) | +0.1 (da −0.5 a +0.8): pari |
| 91 registrazioni, Live | +0.7 (da −0.5 a +1.7) | +0.1 (da −0.5 a +0.6): pari |

**Il motore sa quanto è sicuro.** Probabilità che dichiara per la nota scelta, e quanto spesso è giusta davvero, sulle 91 registrazioni (Live, tonalità): 0.36 → 0.34,
0.46 → 0.43, 0.55 → 0.55, 0.65 → 0.67, 0.75 → 0.73, 0.85 → 0.84, 0.96 → 0.93. Appiattire le sue risposte le peggiora: gli sbagli che restano non vengono da troppa
sicurezza.

### 7.3 Che cosa aggiungono le reti

**Sul motore della 0.8.0** (25 dicembre). Le reti del 24 dicembre, allenate sul filtro di allora, sulle persone vere senza tonalità toglievano quasi un punto. Quelle nel plug-in ripartono da loro, dentro la miscela
e con un terzo di musica moderna: medie dei pesi di prove brevi e del training ufficiale (sezione 6). Quota del tempo sulla nota giusta, senza rete → con la rete:

| | senza rete | con la rete | differenza |
|---|---|---|---|
| **live**, nessuna tonalità: 78 registrazioni di persone vere | 84.3 | 85.4 | +1.1 (da −0.2 a +2.4) |
| 18 canzoni intere | 72.6 | 74.5 | **+1.8** (da +0.6 a +3.0) |
| 91 registrazioni brevi | 59.4 | 61.0 | **+1.7** (da +1.2 a +2.1) |
| canzoni moderne mai sentite (simulate) | 68.9 | 70.2 | +1.4 |
| **studio**, tonalità: persone vere | 96.6 | 97.1 | **+0.6** (da +0.1 a +1.2) |
| canzoni intere | 86.0 | 87.3 | **+1.3** (da +0.5 a +2.0) |
| registrazioni brevi | 72.2 | 73.0 | +0.8 (da −0.1 a +1.7) |
| canzoni moderne | 79.1 | 80.7 | +1.6 |
| **studio**, nessuna tonalità: persone vere | 90.9 | 91.6 | +0.7 (da −0.1 a +1.6) |
| canzoni intere | 78.8 | 81.0 | **+2.2** (da +0.8 a +3.5) |
| registrazioni brevi | 66.5 | 67.5 | **+1.0** (da +0.2 a +1.9) |
| canzoni moderne | 74.9 | 76.6 | +1.7 |

**Nel pianificatore C++ vero**, 18 canzoni intere, senza rete → con la rete (da preciso, calante, intervalli stretti, dilettante, scarso, perso):

| | senza | con |
|---|---|---|
| Live, Rescue, nessuna tonalità | .973 .911 .804 .813 .507 .362 | .972 .916 .799 **.829 .565 .391** |
| Standard, Rescue, nessuna tonalità | .984 .911 .807 .822 .507 .366 | .983 **.927** .802 **.836 .568 .397** |
| ripresa riletta, tonalità | .973 .964 .959 .914 .758 .509 | .973 .965 .961 **.932 .797 .550** |
| ripresa riletta, nessuna tonalità | .986 .961 .899 .849 .594 .391 | .986 **.971 .914 .882 .636 .450** |

- **Il guadagno è di 0.6–2.2 punti, e c'è in tutti gli esami**: più con chi sbaglia molto, quasi niente con chi è preciso, che non perde niente.
- **Altro training non lo cambia**: i 22.8 minuti di quello ufficiale hanno spostato gli esami di qualche decimo in su e in giù. Il limite è il simulatore, e sulle persone vere con la tonalità (96.6 %) l'esame stesso: il
  3–7 % delle note che cantano non è quella della melodia.
- **Dal vivo con la tonalità impostata** una rete non aggiunge niente nemmeno così (−0.3, −0.1, −0.1): terza volta che si prova.

**Le due reti del 24 dicembre, sul filtro di allora.** Differenza **dal plug-in senza rete**, e sotto dalla 0.7.0:

| Rete | registrazioni, tonalità | canzoni, tonalità | registrazioni, nessuna | canzoni, nessuna |
|---|---|---|---|---|
| **live**, 10 minuti | – | – | **+2.0** (da +1.3 a +2.8) | **+1.9** (da +0.6 a +3.1) |
| **studio**, 15 minuti | +1.1 (da −0.2 a +2.2) | **+1.8** (da +0.9 a +2.7) | **+2.5** (da +1.2 a +4.0) | **+2.0** (da +0.0 a +3.7) |
| live contro la 0.7.0 | – | – | **+5.2** (da +4.3 a +6.2) | **+13.6** (da +11.4 a +15.9) |
| studio contro la 0.7.0 | **+2.8** (da +1.3 a +4.2) | **+4.6** (da +3.2 a +5.7) | **+9.7** (da +8.2 a +11.1) | **+18.1** (da +15.3 a +20.9) |

**Nel pianificatore C++ vero**, canzoni intere, senza rete → con la rete:

| | preciso | calante | stretto | dilettante | scarso | perso |
|---|---|---|---|---|---|---|
| Rescue Live, nessuna tonalità | .974 → .964 | .895 → .907 | .789 → .790 | .784 → .822 | .515 → .559 | .345 → .389 |
| Rescue Standard, nessuna tonalità | .984 → .977 | .918 → .916 | .793 → .797 | .784 → .828 | .518 → .562 | .346 → .394 |
| ripresa riletta, tonalità | .975 → .975 | .960 → .965 | .948 → .957 | .917 → .935 | .758 → .802 | .515 → .555 |
| ripresa riletta, nessuna tonalità | .987 → .987 | .971 → .976 | .901 → .901 | .841 → .878 | .577 → .592 | .374 → .432 |

Sulle 91 registrazioni senza tonalità, contro la 0.7.0: nota giusta **+4.9** punti in Live (da +3.5 a +6.2) e in Standard (da +3.6 a +6.1), note oltre due semitoni pari
(+0.05 e +0.15, zero dentro l'intervallo). Il motore da solo ne ha un po' di più (+0.6): la rete le toglie.

- **Dal vivo con la tonalità impostata una rete non aggiunge niente**, qualunque sia il training (tre piloti: da −1.5 a −0.5 punti): il filtro è già al tetto della
  sezione 2, e ciò che la rete impara in più è il simulatore, non le voci. Lì non si usa.
- **In modalità normale nemmeno**: registrazioni +0.3 in Live e +0.1 in Standard, canzoni −0.4 e −0.8. Lì decide il filtro da solo.
- Aggiunge soprattutto a chi sbaglia molto. A chi è preciso, dal vivo, negli esami toglie un punto sulle canzoni disegnate, tutto nei primi 0.1 s di ogni nota, e ne dà
  quasi uno sulle registrazioni; nel pianificatore resta comunque sopra la 0.7.0 (.964 contro .941 e .977 contro .956).
- **Ripresa intera, frammenti**: sulle canzoni disegnate la rete studio perdeva 1.2 punti sulla 0.7.0 con chi canta giusto, tutti nei tratti sotto 0.1 s (3 % del tempo: giusti
  uno su tre, contro i tre su quattro del filtro); sopra, nessuno. Li legge il filtro: chi canta giusto torna a .991 (0.7.0: .990), il guadagno sulle canzoni sale da +1.0 a +1.8 e sulle
  registrazioni non cambia.
- Sulle 20 canzoni vere cantate da persone vere, il motore esatto senza rete è **pari** alla 0.7.0 con la tonalità (70.4 e 70.4; meglio nei primi 100 ms, 67 contro
  64, appena peggio dopo, 70.7 contro 71.4) e migliore senza (60.0 contro 56.8).

### 7.4 Chi canta giusto
3000 canzoni di cantanti simulati intonati, Live: in Rescue sulla nota giusta 0.4 punti in più della 0.7.0 con la tonalità, 4.8 senza, 6.2 senza e con la rete,
quindi nessuna protezione (`g` = 0); in modalità normale danno dello 0.16 % e dello 0.14 % del tempo con `τ` = 3 (promesso: 0.2 %).

### 7.5 Errori trovati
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
| la tonalità dell'utente rimessa in dubbio al 27 % | −0.35 punti |
| 32 campioni al posto di tutti i cantanti, senza tonalità | −1.5 punti sulle registrazioni |
| una nota lunga simulata prendeva un tratto vero con due note | altezza sentita sbagliata il 7 % del tempo invece dell'1–4 % |
| i nomi delle note saltavano di un semitono con chi canta a metà fra due | fino a −15 punti senza tonalità |
| le note pesate una per una, senza la strada dall'una all'altra | −1.9 punti con la tonalità |
| in modalità normale la nota decisa veniva calcolata e buttata via | nessun effetto, per nessuno |
| la stessa nota ripetuta contata ogni volta come una prova nuova | intonati creduti calanti |
| promessa fatta su 600 canzoni | margine così largo da non correggere mai |
| il programma di training sceglieva un quarto della misura giusta del passo | un terzo della velocità |
| esami sulla scheda a 32 bit senza abbastanza memoria | un errore dopo il training invece che prima |
| canzoni in cui nessuna nota si ferma: il laboratorio lo sapeva dal primo istante, il plug-in non può | 1.7 % delle canzoni simulate sentite in modo diverso |
| frammenti simulati oltre la portata del rilevatore (2500 Hz); per quelli il C++ dava alla rete un numero senza senso | il resto della canzone rovinato, una volta su duemila; mai con una voce |
| C++ e laboratorio confrontati su sei canzoni sempre uguali | i due errori qui sopra, invisibili fino al 24 dicembre |
| *dopo il training:* la nota presa nei primi istanti tenuta per probabilità e non per costo | note oltre due semitoni tenute per tutta la sillaba |
| la rete studio leggeva anche i frammenti fra una nota e l'altra | −1.2 punti sulla 0.7.0 con chi canta giusto, sulle canzoni disegnate |
| oltre 32 frammenti di fila il laboratorio dimenticava l'ultima nota vera, il plug-in no | probabilità un po' diverse in qualche canzone simulata; nessuna nota diversa |

## 8. Quando una rete entra nel plug-in

Deciso prima del training. Il motore esatto entra comunque: non ha bisogno di reti. Una rete entra solo se:

1. sulle registrazioni e sulle canzoni intere (7.1) è migliore **del plug-in senza rete**, con l'intervallo al 95 % sopra lo zero in almeno uno dei due esami e mai
   tutto sotto lo zero nell'altro;
2. nel pianificatore C++ (`run_song_benchmark.py`, Live e Standard) è migliore in media del plug-in senza rete, e di ogni tipo di cantante almeno alla pari
   della 0.7.0;
3. chi è intonato sta sulla nota giusta almeno quanto con la 0.7.0 (3.4); in modalità normale nessun cantante sta peggio della nota più vicina;
4. a interruttore spento l'uscita è identica bit per bit alla 0.7.0;
5. meno dello 0.5 % di un core (misurato con le reti di dimensione vera: 0.4 ms per tratto, 10 µs per sguardo, circa 0.3 %).

Vale per ogni rete e per ogni caso (con la tonalità, senza): dove un punto manca, lì si usa il motore esatto da solo, e lo si scrive.

**Verdetto del 25 dicembre 2026**, sul motore della 0.8.0 e con le reti nel plug-in, dopo il training ufficiale:

| | 1 esami | 2 pianificatore | 3 intonati | 4 spento = 0.7.0 | 5 costo | |
|---|---|---|---|---|---|---|
| live, Rescue, nessuna tonalità | sì: due sopra lo zero, il terzo a cavallo | sì: +1.7 in Live, +1.9 in Standard; nessun cantante oltre mezzo punto sotto, tutti sopra la 0.7.0 | sì: 97.3 contro 97.4 senza rete e 93.0 della 0.7.0 | sì | sì, circa 0.1 %, a rate | **entra** |
| live, con la tonalità, o in modalità normale | no | – | – | – | – | motore da solo |
| studio, con la tonalità | sì: due sopra lo zero, il terzo a cavallo | sì: +1.7, nessuno peggiora | sì: 99.2 contro 98.7 | sì | in sottofondo | **entra** |
| studio, nessuna tonalità | sì: due sopra lo zero, il terzo a cavallo | sì: +2.7, nessuno peggiora | sì: 95.2 e 99.0, contro 94.4 e 99.0 | sì | in sottofondo | **entra** |

Il 24 dicembre, sul filtro di allora, il verdetto era lo stesso: live solo in Rescue senza tonalità, studio in tutti e due i casi. La regola dei frammenti (7.3) è stata aggiunta dopo aver visto gli esami:
toglie la rete da dove perdeva, non sceglie fra reti diverse. Lo stesso vale per la parte fissa del filtro (3.2).

## 9. Limiti

- Il simulatore è il limite delle reti: più training le avvicina a lui, non alle voci vere.
- Note sbagliate di più di due semitoni: con la tonalità pari alla 0.7.0; senza tonalità pari con la rete, 0.6 punti del tempo in più senza (7.2, 7.3).
- Il canto vero di persone comuni con la melodia nota è poco: due canzoni di 39 persone (solo per misurare: la raccolta non ha una licenza) e frasi di cinque note mai sentite prima, imitate da 34 persone (CC0).
- **Senza tonalità e senza base** chi canta molto fuori e stringe gli intervalli può essere letto un semitono più in là per tutta la canzone; e chi è molto fuori resta mal seguito dopo un cambio di tonalità.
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
