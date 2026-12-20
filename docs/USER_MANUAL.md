# ZYGOTE TUNE — Manuale d'uso

## Avvio rapido
1. Inserisci ZYGOTE TUNE sulla traccia vocale (mono o stereo).
2. Scegli **Voice** in base all'estensione del cantante (riduce latenza ed errori d'ottava) e
   **Quality** (Live per registrare, Standard/High in mix).
3. Imposta **Key** e **Scale**, oppure lascia cantare qualche frase: il pannello **AUTO KEY** mostra
   la tonalità più probabile con le alternative; **APPLY KEY** si attiva solo quando la stima è
   affidabile (probabilità ≥ 60 %, margine ≥ 15 % sulle tonalità non imparentate, ≥ 16 note).
4. Scegli una **modalità** o un preset e regola **Retune**.

## Modalità (impostazioni consigliate applicate con un clic; Ctrl+clic cambia solo l'etichetta)
| Modalità | Definizione tecnica |
|---|---|
| Natural | Retune 60 ms Smooth, Strength 80 %, Flex 15 cent, vibrato e micro-variazioni intatti, Natural Sustain 60 %, Humanize 30 %, Quality High |
| Studio | Retune 25 ms Smooth, Strength 100 %, Flex 5 cent, Pitch Sustain 30 %, Quality High |
| Live | Retune 20 ms, Stabilizer 40 %, Quality Live (≈ 3 ms) |
| Modern | Retune 10 ms, transizioni Quantize, vibrato 60 %, micro 50 %, Natural Sustain 50 %, Pitch Sustain 50 % |
| Classic | Retune 5 ms Exponential, transizioni Quantize, vibrato e micro 30 % |
| Hard Tune | Retune 0, Quantize, vibrato e micro 0, Pitch Sustain 100 %, Stabilizer 70 % |
| Robot | come Hard Tune con Stabilizer 90 % |
| Electronic | Retune 0, transizioni Steps 60 ms, vibrato artificiale quadro 35 cent, formanti +200 cent |
| Natural Vibrato | Retune 30 ms, vibrato 100 %, Natural Sustain 100 %, Pitch Sustain 50 % (centro bloccato, vibrato vivo) |
| Manual | tutto neutro: nessuna intelligenza di durata, Stabilizer 0 |

## Controlli principali
- **Retune** (−200…+1000 ms): positivo = tempo per arrivare al 90 % della nota; 0 = istantaneo;
  negativo = anticipazione (la correzione arriva esattamente all'attacco della nota successiva;
  limite: Standard −20, High −100, Ultra −200 ms, Live nessuno). Trascina con Shift per la
  regolazione fine, con Ctrl+Shift per la super-fine; doppio clic azzera; il valore si può digitare.
- **Retune Curve**: Exponential, Smooth (nessuno scatto iniziale), Linear (tempo esatto).
- **Strength**: percentuale dell'errore rimosso. **Flex Tune**: zona in cent lasciata intatta attorno
  al target (con **Flex Knee** per il bordo morbido).
- **Stabilizer**: isteresi e persistenza prima di cambiare nota; elimina il "flutter" tra due note.
- **Transition** + stile: Natural (mantiene i glissandi), Quantize (gradino), Glide, Steps.
- **Vibrato** e **Micro** (−100…200 %): quanto del vibrato e delle micro-variazioni originali
  resta, indipendentemente dal Retune. 0 % appiattisce, valori negativi invertono, > 100 % esagera.
- **Humanize**: correzione progressivamente più morbida sulle note lunghe e micro-variazione
  naturale riproducibile dove è stata tolta.
- **Nat. Sustain**: riporta vibrato e micro-variazioni sulle note sostenute.
- **Pitch Sustain**: blocca il centro delle note sostenute sul target (meno deriva) senza toccare
  il vibrato. Natural Sustain e Pitch Sustain sono indipendenti.
- **Formant**: spostamento dei formanti in cent, indipendente dal pitch.

## Pannelli avanzati
- **EXPRESSION**: Micro, Short Notes (correzione più rapida di attacchi e note brevi), Sustain
  Threshold, Release (preserva le cadute di fine nota), Confidence Gate, Flex Knee.
- **VIBRATO SYNTH**: vibrato artificiale (Depth, Rate, Delay, Attack, Variation riproducibile, forma).
- **FORMANT & OUTPUT**: Preserve (100 % = formanti fermi quando il pitch si muove), Transpose, Fine,
  riferimento A4, Input, Output, Mix (allineato in latenza).

## Tastiera e scale
La tastiera mostra le note consentite (scala sulla tonalità), la nota cantata (contorno blu), il
target (barra verde) e le note MIDI tenute (punto). Un clic su un tasto passa alla scala **Custom**
partendo dalla scala corrente.

## MIDI
**MIDI Mode**: Target (nota tenuta più vicina, qualsiasi ottava), Target (Octave) (nota tenuta
esatta), Scale (le note tenute definiscono la scala). Invia la traccia MIDI al plugin dal tuo host.

## Display e analisi
Display: curva originale (grigio), corretta (blu), target e banda Flex (verde), righe della scala;
rotella del mouse = zoom verticale. Pannello: nota target, deviazione in cent, confidenza, voicing,
fase della nota e durata, vibrato (frequenza ed estensione), correzione applicata, latenza.

## Scorciatoie e interfaccia
Tab/Shift+Tab tra i controlli, frecce per regolare, Ctrl+Z / Ctrl+Y annulla e ripeti, finestra
ridimensionabile (interfaccia vettoriale scalata), tooltip su ogni controllo.

## Limiti noti (0.1.0)
- Materiale monofonico: armonizzazioni e rientri di altre voci riducono la confidenza.
- Motore Live: i formanti seguono il pitch sugli spostamenti grandi; usa Standard o superiore per
  la preservazione dei formanti e per le funzioni che richiedono lookahead.
- Pitch Editing Studio offline, ARA2, pannello di visualizzazione dei formanti e build macOS non
  sono inclusi in questa versione.
