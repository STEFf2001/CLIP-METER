# Clip Meter

Plugin Audio Unit per Logic Pro (macOS) dedicato al metering. È **passante**:
l'uscita è identica all'ingresso e la latenza è 0.

Versione attuale: 0.6.0, con le schede Clipping, Loudness, Stereo e Spettro.

## Uso

### Clipping

Il clipping appare come cime piatte nell'onda. Il plugin le cerca a qualsiasi
livello, anche sotto 0 dBFS, per esempio dopo un abbassamento di volume.

- **AUTO** trova da solo il livello di taglio (*ceiling*) di ogni canale. Se le
  cime piatte sono meno di una al secondo mostra "nessun clipping rilevato".
- **MANUAL** usa il ceiling che scegli tu: trascina la barra, oppure doppio clic
  per scrivere il valore. Conta tutte le cime piatte vicine a quel livello.
- **Suggerisci** (in MANUAL) propone il livello più frequente. Serve per
  materiale ricampionato o rielaborato; sui sub puri può sbagliare.
- **RESET** azzera la misura. Usalo quando cambi brano.

I valori sono il **totale di ciò che hai ascoltato dall'ultimo RESET**. Per
misurare un brano intero premi RESET e fallo suonare una volta dall'inizio alla
fine: le parti riascoltate vengono contate di nuovo.

L'onda mostra circa gli ultimi 10 secondi, in rosso dove ci sono campioni
contati nel clip%. Scorre solo a finestra aperta. **Dettagli** apre le misure
più tecniche e lo zoom sull'ultima cima piatta.

| Voce | Significato |
|---|---|
| Clip | campioni sopra il 98,5% del ceiling, sul totale ascoltato |
| Ceiling | livello di taglio, con precisione di 0,025 dB |
| Cime piatte al secondo | quelle entro 0,15 dB dal ceiling |
| Cima piatta più lunga | la più lunga di queste, in campioni e millisecondi |
| Sample peak | campione più alto |

**Limiti:** onde quadre e suoni sintetici a cime piatte sono indistinguibili dal
clipping. Un basso pulito con un suono debole sopra può dare falsi positivi,
soprattutto a 44,1 e 48 kHz.

### Loudness

| Voce | Significato |
|---|---|
| Integrated | volume medio dall'ultimo RESET, con le parti silenziose escluse (LUFS) |
| True peak | picco più alto, anche tra un campione e l'altro (dBTP) |
| Short-term, Momentary | volume degli ultimi 3 e 0,4 secondi |
| LRA | differenza tra le parti piano e forti |
| PLR | true peak meno integrated |
| Crest | sample peak meno volume RMS, per canale |
| DC offset | spostamento medio dell'onda dallo zero |

Le misure seguono ITU-R BS.1770 ed EBU R128 e a ogni build sono confrontate con
ffmpeg (tolleranza 0,2).

### Stereo

| Voce | Significato |
|---|---|
| Correlazione | +1 canali in fase, 0 stereo ampio, sotto 0 controfase |
| Effetto del mono | quanto cambia il volume sommando L e R: -3 dB per canali indipendenti |
| Differenza R-L | sopra 0 è più forte il destro, sotto 0 il sinistro |

La tabella ripete le misure per banda. L'avviso scatta quando la correlazione
dei bassi scende sotto una soglia: di base 0,5 sotto i 120 Hz, modificabile in
fondo alla scheda. Tutto è calcolato dall'ultimo RESET, tranne il goniometro e la
barra sotto, che mostrano il momento attuale. Nel goniometro il verticale è il
mono e l'orizzontale la controfase.

### Spettro e riferimenti

Mostra lo spettro medio dall'ultimo RESET e lo confronta con un brano di
riferimento. Per aggiungerne uno:

- trascina un file sulla finestra, oppure premi **File...** (WAV, AIFF, FLAC,
  MP3 e M4A);
- premi **Cattura** per usare ciò che hai ascoltato dall'ultimo RESET.

Da **Altro** puoi rinominare, esportare o eliminare il riferimento scelto. I
riferimenti si salvano nel progetto Logic; quelli esportati (`.clipref`) si
ricaricano in altri progetti come un normale file. Contengono solo le misure, non
l'audio.

Le bande si confrontano come quote dell'energia totale, quindi il volume non
conta: +2 dB significa che quella banda pesa di più nel tuo brano. I confini si
modificano scrivendoli nel campo; svuotandolo tornano quelli iniziali.

Se il riferimento è in un formato con perdita compare un avviso: la compressione
altera cime e acuti, quindi clip%, true peak e banda alta sono meno affidabili. Un
WAV ricavato da un MP3 ha lo stesso problema ma non si può riconoscere.

## Installazione

1. Su GitHub apri la scheda **Actions**, scegli l'esecuzione più recente con la
   spunta verde e scarica **ClipMeter.zip** dalla sezione *Artifacts* in fondo
   alla pagina. Serve aver fatto l'accesso a GitHub.
2. Se il Mac non l'ha già fatto, apri lo zip con un doppio clic: ottieni
   `ClipMeter.component`.
3. Nel Finder premi **Cmd+Maiusc+G**, incolla questo percorso e copia lì dentro
   `ClipMeter.component`:

   ```
   ~/Library/Audio/Plug-Ins/Components
   ```

   Se la cartella non esiste, creala.
4. Apri il **Terminale** ed esegui:

   ```bash
   xattr -cr ~/Library/Audio/Plug-Ins/Components/ClipMeter.component
   ```

   Il plugin ha una firma "ad-hoc", cioè senza un account sviluppatore Apple.
   macOS mette in quarantena i file scaricati di questo tipo e Logic non li
   caricherebbe: il comando toglie la quarantena solo a questo plugin.
5. Chiudi del tutto Logic (**Cmd+Q**) e riaprilo.

Il plugin si trova tra gli effetti audio, in **Audio Units > steff2001 > Clip Meter**.

Per aggiornare, sostituisci il file e ripeti i passi 4 e 5.

### Se non compare

In Logic apri **Impostazioni > Gestione plug-in**, cerca "Clip Meter" e scegli
di ripetere la scansione. Se ancora non compare, esegui questo comando e
conserva il risultato:

```bash
auval -v aufx Clmt Stef
```

## Compilazione

La build avviene su GitHub Actions a ogni push: non serve Xcode. Il workflow
compila per Apple Silicon e Intel, esegue i test, valida il plugin con `auval`
e pubblica lo zip.

## Licenza

Copyright (C) 2026 steff2001

Clip Meter è software libero: puoi ridistribuirlo e modificarlo secondo i
termini della GNU Affero General Public License, versione 3, pubblicata dalla
Free Software Foundation. È distribuito nella speranza che sia utile, ma **senza
alcuna garanzia**. Il testo completo è in [LICENSE](LICENSE) e dentro il plugin, in
`Contents/Resources`.

In pratica, chi ridistribuisce il plugin, anche modificato, deve mantenere la
stessa licenza e rendere disponibile il codice sorgente.

Il plugin usa [JUCE](https://juce.com) 9 secondo la sua licenza AGPLv3. JUCE
contiene a sua volta componenti di terzi, elencati con le rispettive licenze in
[JUCE.spdx.json](https://github.com/juce-framework/JUCE/blob/9.0.7/JUCE.spdx.json).
