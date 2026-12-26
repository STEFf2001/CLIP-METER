# Clip Meter

Plugin Audio Unit per Logic Pro (macOS) dedicato al metering. È **passante**:
l'uscita è identica all'ingresso e la latenza è 0.

Versione attuale: 0.1.0, solo lo scheletro. Mostra nome e versione, non misura
ancora nulla.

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

## Licenza di JUCE

Il plugin usa [JUCE](https://juce.com) 9, che ha una doppia licenza: AGPLv3
oppure licenza commerciale JUCE. **Prima di distribuire il plugin ad altri,
controlla i [termini di licenza](https://juce.com/legal/juce-9-licence/)** e
scegli quale delle due applicare.
