# BOUNCE

Il plugin del palleggio di INFEED: per ogni kick crea una copia del punch senza sub, accorciata e filtrata con un passa basso che si apre, e la piazza a tempo tra punch e sub. VST3 e AU per macOS (Apple Silicon e Intel).

**Interfaccia provvisoria:** display del palleggio sulla griglia + controlli. La grafica INFEED arriva nella Fase 3.

## Display

Mostra l'ultimo kick (grigio) con il suo palleggio (arancio) sulla griglia del progetto (BPM di Ableton): 1/64, 1/32, 1/16, 1/8 e terzine (blu tratteggiate). La linea arancio è dove cadrà il prossimo palleggio. Trascinandola si sposta: si aggancia alla griglia (a tempo: alla divisione più vicina), con Cmd si sposta libero, doppio clic azzera l'Offset.

## Garanzie

- Il segnale dry passa **intatto**, con latenza zero: il kick originale non cambia di un campione.
- Il palleggio non ha sub (Low Cut a 48 dB/ottava, minimo 100 Hz), quindi il low end resta in fase con l'originale.
- I colpi si riconoscono anche su loop interi, kick distorti e con rumble.

## Controlli

| Controllo | Cosa fa |
|---|---|
| Sync | Delay a tempo con Ableton (On) o in millisecondi (Off) |
| Delay (Sync) | Divisione: 1/64, 1/32T, 1/32, 1/16T, 1/32D, 1/16, 1/8T, 1/16D, 1/8 |
| Delay (ms) | Distanza dall'inizio del kick, 8–600 ms (con Sync Off) |
| Offset | Spostamento fine del palleggio a orecchio, ±20 ms (vale anche a tempo) |
| Length | Durata della copia del punch, 5–250 ms |
| Source | Clean = punch pulito, Driven = punch saturato |
| Drive Type | Soft (morbida), Hard (clip), Fold (ripiegata), Metal (piega + risuonatore accordato su Key: metallico ma sempre in tonalità) |
| Key | Tonalità del Metal (nota da C a B) |
| Drive | Quantità di saturazione del solo palleggio (con Source = Driven); nel Metal anche quanto risuona |
| Low Cut | Sotto questa frequenza il palleggio è vuoto, 100–500 Hz |
| Filter Type | Low Pass, Band Pass, High Pass risonante, Formant (vocale che passa da O ad A con l'envelope) |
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
| Humanize | Spostamento casuale del timing, ±ms |
| BOUNCE Macro | 50% neutra; sopra = più rimbalzi, più forte, filtro più aperto; sotto = il contrario |
| Steps (16) | Sequencer sui sedicesimi della battuta: clic acceso/spento, trascina = probabilità. Con il trasporto fermo suona sempre |

## Test

```
clang++ -std=c++17 -O2 -o /tmp/et tests/engine_test.cpp && /tmp/et /tmp/bounce && python3 tests/analyze.py /tmp/bounce
cmake -B build -DBOUNCE_TESTS=ON && cmake --build build --target BouncePluginTest
```

GitHub Actions esegue i test e compila a ogni push su `main`; gli zip finiscono nel ramo `bin`.

Basato su JUCE (licenza AGPLv3 per uso non commerciale/open source).
