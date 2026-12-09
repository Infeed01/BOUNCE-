# BOUNCE

Il plugin del palleggio di INFEED: per ogni kick crea una copia del punch senza sub, accorciata e filtrata con un passa basso che si apre, e la piazza a tempo tra punch e sub. VST3 e AU per macOS (Apple Silicon e Intel).

**Interfaccia (Fase 3):** pagina web nel plugin (WebView, come FORGE KICK): schermo con kick e palleggio sulla griglia del progetto (trascinabile), sequencer a LED, manopole Blender in pannelli (Groove, Timing, Filter, Drive, Bounces, Output), artwork del cuore meccanico (Nano Banana 2) che batte a ogni kick riconosciuto, a tempo con i BPM del progetto (contrazione, tenuta, rilascio; animazione Kling a 60 fotogrammi), con la spiegazione del controllo sotto il mouse, logo INFEED, scintille piccole. Font: licenze OFL in ui/licenses.

## Pagina FX

Effetti solo sul palleggio (il kick resta intatto, latenza zero), tutti a tempo coi BPM: Pitch Dive (il palleggio frena come un vinile; viene per primo), Reverse Swell, Echo, Gated Space. Mix 0 = spento.

## Display

Mostra l'ultimo kick (grigio) con il suo palleggio (arancio), fermi, sulla griglia del progetto; a ogni nuovo kick l'immagine cambia con una dissolvenza e una linea scorre in tempo reale. Griglia (BPM di Ableton): 1/64, 1/32, 1/16, 1/8 e terzine (blu tratteggiate). La linea arancio è dove cadrà il prossimo palleggio. Trascinandola si sposta: si aggancia alla griglia (a tempo: alla divisione più vicina), con Cmd si sposta libero, doppio clic azzera l'Offset.

## Garanzie

- Il segnale dry passa **intatto**, con latenza zero: il kick originale non cambia di un campione.
- Il palleggio non ha sub (Low Cut a 48 dB/ottava, minimo 100 Hz), quindi il low end resta in fase con l'originale.
- I colpi si riconoscono anche su loop interi, kick distorti e con rumble.

## Preset

Tre gruppi: KICK, CREATIVE e USER. SAVE salva il suono attuale nella cartella Musica/INFEED/BOUNCE/Presets (un file .bouncepreset per preset); salvando col nome di un preset di fabbrica lo si sostituisce con la propria versione (segnata con *). DEL cancella i propri preset o riporta quello di fabbrica all'originale.

- **INFEED Classic** (suono di partenza): il palleggio a mano di Matteo, misurato sul suo kick: sulla nota del punch, scuro, lungo, che cresce col filtro che si apre al 14%, a 1/8.
- **INFEED Classic Up**: più chiaro e più lungo.
- **Double Tap**: due palleggi a 1/16, il secondo più piano.
- **Rubber Ball**: 4 rimbalzi che accelerano, ognuno un po' più acuto e più piano.
- **Metal Heart**: Driven Metal Lock sulla tonalità, passa-banda risonante: sporco ma intonato.
- **Formant Ghost**: filtro formante che segue il colpo, una vocale fantasma.
- **Triplet Drop**: un'ottava sotto, in terzina di 1/8.
- **Reverse Rush**: il Classic con un riverbero al contrario che risucchia verso il kick dopo (pagina FX).
- **Dub Drop**: eco dub a 1/8 puntato, ogni ripetizione più scura e un'ottava sotto (pagina FX).
- **Gated Room**: palleggio passa-banda in una stanza che si chiude secca prima del kick (pagina FX).
- **Vinyl Brake**: ogni palleggio frena come un vinile, un'ottava giù in 200 ms (pagina FX).
- **Hat Ghost** (hi-hat): nota fantasma a 1/32 dietro ogni hat, passa-alto arioso.
- **Hat Roll** (hi-hat): rullata trap, 4 rimbalzi a 1/32 che salgono di un semitono.
- **Hat Shuffle** (hi-hat): eco a 1/16 in swing, passa-banda metallico, un po' umano.

- **Gallop Drive**: il Classic che galoppa: Double sul terzo quarto, Octave sul quarto, fill Roll ogni 4 battute.
- **Ghost Train**: palleggi Ghost a 1/16 sotto la cassa, fill Octave ogni 8 battute.
- **Brake Room**: il palleggio frena di una quinta (Pitch Dive) in una stanza a gate.
- **Tunnel Rush**: Reverse Swell verso il kick più un'eco scura a 1/16.
- **Hat Rise**: (hi-hat) ghost a 1/32, eco che sale di una quarta a ogni ripetizione, fill Roll ogni 2 battute.
- **Hat Laser**: (hi-hat) ogni palleggio cade di due ottave in 60 ms.
- **Hat Room**: (hi-hat) sedicesimi in swing, ghost e accenti in una stanza a gate.
- **Perc Reverse**: (clap, rim, percussioni) risucchio al contrario corto ed eco puntata.

Ogni preset parte dai valori di default e cambia solo quello che lo distingue.

## Controlli

| Controllo | Cosa fa |
|---|---|
| Sync | Delay a tempo con Ableton (On) o in millisecondi (Off) |
| Delay (Sync) | Divisione: 1/64, 1/32T, 1/32, 1/16T, 1/32D, 1/16, 1/8T, 1/16D, 1/8 |
| Delay (ms) | Distanza dall'inizio del kick, 8–600 ms (con Sync Off) |
| Offset | Spostamento fine del palleggio a orecchio, ±20 ms (vale anche a tempo) |
| Length | Durata della copia del punch, 5–250 ms |
| Source | Clean = punch pulito, Driven = punch saturato |
| Drive Type | I modelli di FORGE KICK con oversampling 4x: Soft, Hard, Fold, Metal (Key), Tri Fold, Laser, Diode, Rectify, Fuzz, Crush, Ring Metal, Metal Lock |
| Character | Colore del modello di distorsione |
| Key | Tonalità del Metal (nota da C a B) |
| Drive | Quantità di saturazione del solo palleggio (con Source = Driven); nel Metal anche quanto risuona |
| Low Cut | Sotto questa frequenza il palleggio è vuoto, 120–500 Hz (24 dB/ott Linkwitz-Riley, niente rimbombo) |
| Filter Type | Low Pass, Band Pass, High Pass risonante, Formant (vocale che passa da O ad A con l'envelope) |
| Slope | 12 o 24 dB/ottava (24 = più rotondo e analogico) |
| Env Mode | Follow = si apre sul colpo e richiude (come l'envelope di Auto Filter); Open = si apre e basta |
| Cutoff | Frequenza di partenza del filtro (filtro chiuso) |
| Env Amount | Quanto si apre il filtro (100% = 8 ottave) |
| Env Time | In quanto tempo si apre |
| Resonance | Risonanza del passa basso |
| Bounce Level | Volume del palleggio |
| Sensitivity | Sensibilità del rilevamento colpi |
| Bounce Solo | Ascolta solo il palleggio, per tararlo |
| Bounces | 1–4 rimbalzi per kick (il 1° sul Delay, gli altri dopo) |
| Decay | Quanto scende ogni rimbalzo (i successivi sono anche più corti e più chiusi) |
| Ball | 0% = rimbalzi equidistanti, 100% = si avvicinano come una pallina che si ferma |
| Pitch | Pitch di tutto il palleggio, in semitoni |
| Pitch Step | Semitoni aggiunti a ogni rimbalzo successivo |
| Swing | Ritarda i rimbalzi che cadono sui sedicesimi in levare (100% = terzina) |
| Variation | Micro-variazioni per colpo (pitch, livello, tono): mai due rimbalzi identici |
| Tail Shape | Forma del volume del palleggio: 0% = piatto come una clip tagliata, più alto = sfuma prima |
| Humanize | Spostamento casuale del timing, ±ms |
| BOUNCE Macro | 50% neutra; sopra = più rimbalzi, più forte, filtro più aperto; sotto = il contrario |
| Steps (16) | Sequencer sui sedicesimi della battuta. Clic = tipo di passo (OFF, B Bounce, 2X Double, 8VB Octave, G Ghost, R Roll; clic destro indietro), trascina = Chance. Con il trasporto fermo suona sempre un palleggio normale |
| Pattern | Pattern pronti per i 16 passi (Straight, INFEED Drive, Half Time, Ghost Gallop, Rolling, Octave Swap, Sparse 60%, Hat Groove, Chaos, Clear) |
| Fill / Fill Type | Ogni 2, 4 o 8 battute l'ultimo quarto suona il Fill Type su tutti i passi |
| Reverse (Mix, Size) | Pagina FX. Riverbero del palleggio al contrario, che finisce esattamente su un kick |
| Echo (Mix, Time, Feedback, Tone, Pitch) | Pagina FX. Ping-pong a tempo; ogni ripetizione passa da Tone (passa basso, sotto 150 Hz sempre tagliato) e Pitch |
| Dive (Mix, Depth, Time) | Pagina FX. Il palleggio frena come un vinile: parte intonato e scende di Depth semitoni in Time |
| Space (Mix, Size, Gate) | Pagina FX. Riverbero che si apre col palleggio e si chiude prima del kick dopo; Gate = quanto resta aperto |

## Test

```
clang++ -std=c++17 -O2 -o /tmp/et tests/engine_test.cpp && /tmp/et /tmp/bounce && python3 tests/analyze.py /tmp/bounce
cmake -B build -DBOUNCE_TESTS=ON && cmake --build build --target BouncePluginTest
```

GitHub Actions esegue i test e compila a ogni push su `main`; gli zip finiscono nel ramo `bin`.

Basato su JUCE (licenza AGPLv3 per uso non commerciale/open source).
