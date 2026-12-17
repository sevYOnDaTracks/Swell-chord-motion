<p align="center">
  <img src="docs/main.png" alt="Swell Chord Motion" width="820">
</p>

<h1 align="center">Swell Chord Motion</h1>

<p align="center">
  Générateur de progressions d'accords — <b>Standalone</b>, <b>VST3</b> (Windows / Mac) et <b>AU</b> (Mac)<br>
  par <b>Swell-audio</b> · <a href="https://github.com/sevYOnDaTracks">@sevyondatracks</a>
</p>

---

## Le principe

Tu choisis une gamme, tu cliques sur les accords pour les écouter, tu les glisses dans ta progression, tu choisis un style d'accompagnement… et tu glisses le résultat en MIDI directement dans ton DAW.

Le fonctionnement s'inspire du [Chord Player de OneMotion](https://www.onemotion.com/chord-player/), en version plugin.

## Fonctionnalités

| | |
|---|---|
| **Palette d'accords** | Tous les accords de la gamme choisie, sur 4 lignes : sus2, accords de base, sus4 et 7e. Un clic pour écouter, un glisser-déposer pour ajouter à la progression. Chaque accord affiche son degré |
| **17 écritures de tonalité × 49 modes** | Les 8 gammes de base et leurs modes, avec des choix distincts pour C#/Db, D#/Eb, F#/Gb, G#/Ab et A#/Bb |
| **Progression** | Glisser-déposer, réorganisation des blocs, Undo / Redo. Durée par demi-temps (0,5 à 16 temps) : tirer le bord droit d'un accord, **DURÉE − / +** ou le menu **MODIFIER**. **OCTAVE** (−2 à +2) et **RENV.** (0 à 3) règlent l'accord choisi |
| **57 styles OneMotion** | Les mêmes styles que le Chord Player de OneMotion (Once, Basic 1-4, Pop 1-4, Dance, Rock 1-4, Swing, Waltz, Jazz Waltz, Reggae, Salsa, Bossa Nova, Samba, Merengue, Cumbia, Reggaeton, Tango, Flamenco 1-3, Ragtime, Country, Polyrhythm, Straddle run, Strumming, Boogie, Funk 1-5, Melodic 1-8, Mod 1-4), joués avec les mêmes règles : swing, sustain, anticipations, 3/4 et 6/8. Vérifiés note par note contre le site |
| **Arpèges** | 21 patterns façon OneMotion (`Arp 1-3-2-4`, `Arp x-1-2`, `Arp 1-2-3-4-3-2`, `Split 13-2`…) et 7 picking de guitare (`Guitare 1-3-4-5-6-5-4-3`…), step 1/4 → 1/16T, option Mirror. Remplace la partie accords du style, la basse du style est gardée |
| **VOICING** | **Serré** (le voicing de référence), **Enchaîné** (chaque accord prend le renversement le plus proche du précédent), **Ouvert** (voicing écarté), **Guitare** (formes d'accords d'une guitare en accordage standard, de Mi2 à Mi4 : la progression entière est revoicée d'un coup, fichier MIDI compris, et les arpèges jouent corde par corde). Dans **Edit**, chaque accord a aussi son renversement et son octave |
| **HUMAIN et STRUM** | **HUMAIN** décale un peu le placement et la vélocité de chaque note, comme un vrai musicien, toujours de la même façon (la lecture et le fichier MIDI sont identiques). **STRUM** égrène les notes de l'accord du grave à l'aigu |
| **PRESETS** | 41 progressions toutes prêtes, chargées dans ta tonalité : Trap & Drill, R&B & Néo-soul, Lo-fi & Jazz, Afro & Amapiano, Pop & EDM, Émotion, Latino & Dancehall, Gospel & Soul. **Enregistrer comme preset** garde la progression et les réglages du son dans `Documents/Swell Chord Motion/Presets` |
| **Degrés** | Chaque accord de la palette et de la progression affiche son degré (I, ii, bVI, vii°…) |
| **Supprimer des notes** | Dans **Résultat**, un clic sur une note la supprime (lecture et MIDI) ; elle reste en pointillés, un autre clic la remet. Cmd+Z marche aussi, **REMETTRE** les ramène toutes. La suppression suit l'accord quand on le déplace ou qu'on change de tonalité |
| **Raccourcis** | Dans la progression : Cmd+Z / Cmd+Maj+Z, Suppr, Cmd+D pour dupliquer, flèches gauche et droite |
| **Fenêtre et thème** | Redimensionnable de 700 à 1600 pixels de large, la taille est gardée avec le projet. Le bouton ⚙ choisit la couleur du thème (Orange Swell, Cyan océan, Ultra violet, Rose néon, Émeraude, Or), gardée pour tous les projets, et la taille (80 à 150 %) |
| **Langue** | Anglais, français ou espagnol : ⚙ → **Langue**. Le choix fait dans le plugin s'applique tout de suite, à toutes ses fenêtres, et prend le pas sur celui de l'app Swell Audio ; *Comme l'app Swell Audio* revient au réglage de l'app (anglais par défaut). Les noms des paramètres vus par le DAW changent au prochain chargement du plugin |
| **Tutoriel** | Au premier lancement, une visite guidée en 6 étapes montre la palette, la progression, Résultat, Capture, GLISSER MIDI et les paramètres (**Suivant** / **Passer**, ou Entrée / Échap). ⚙ → **Revoir le tutoriel** la relance |
| **Accords et registre** | Les accords, leurs altérations et les cases vides suivent la palette OneMotion. Les plages de notes suivent la tonalité. Chaque accord est joué autour de sa fondamentale, la quinte en dessous (en Do : Am = Mi–La–Do, G = Ré–Sol–Si, F = Do–Fa–La), et sa hauteur suit son degré : de la tonique (I) au VII, accords et basse montent toujours, dans toutes les gammes, et un accord sonne à la même hauteur à chaque fois qu’il revient. Avec **Once**, le réglage initial reprend le projet de référence : en Fa♯ majeur, l’accord **B** joue **Fa♯3–Si3–Ré♯4** sur une basse **Si1**. **Ranges** permet de choisir séparément le début de la plage des accords ou de la basse et de revenir au réglage de référence. **Edit** donne accès à 82 types d’accords, dont add9, mmaj7 et 13#11 |
| **Instruments intégrés** | Piano, E-Piano, Organ, Pad, Pluck, Strings + reverb (Room, Hall, Church) |
| **MIDI Out** | Pilote tes propres VST avec la progression |
| **Synchro DAW** | Interrupteur **DAW SYNC**, à côté du bouton lecture, allumé par défaut : la progression démarre et s'arrête avec ton DAW, sur sa mesure, et joue en entier même quand le DAW boucle (pattern d'1 mesure dans FL Studio, boucle d'Ableton). Le bouton lecture s'allume quand le DAW joue. Éteint, la progression ne joue qu'avec le bouton lecture, toujours au tempo du DAW |
| **DRAG MIDI** | Exporte la progression en MIDI avec la vélocité de chaque note. Le bouton ▾ choisit ce qui est déposé : accords et basse sur une piste, sur deux pistes, accords seuls ou basse seule. Un accord glissé de la palette ou de la progression vers le DAW s'y dépose seul. **VEL** règle la force des attaques de 1 à 127 pour la lecture et le fichier. **Result** affiche les notes, en ambre pour les accords et en bleu pour la basse |
| **LINK TO SWELL KEY** | Un clic règle KEY et SCALE sur la gamme trouvée par le plugin Swell Key |
| **CAPTURE (IA)** | Transforme un sample ou l'audio d'une piste en notes MIDI avec le modèle Basic Pitch de Spotify, directement dans le plugin et sans connexion. Les notes s'écoutent avec les instruments du plugin, se nettoient au clic et se glissent dans le DAW. **ACCORDS → PROGRESSION** en tire la tonalité et les accords. Voir [CAPTURE](#capture--de-laudio-au-midi) |

## Utilisation

> Au premier lancement, la visite guidée montre tout cela en 6 étapes ; ⚙ → **Revoir le tutoriel** pour la refaire.

1. **SCALE** : choisis la tonalité et la gamme. La palette se met à jour.
2. **Clic sur un accord** : tu l'entends tout de suite.
3. **Glisse-le** dans *Chord Progression*, ou **double-clique** dessus pour l'ajouter à la fin.
4. Dans la progression :
   - **glisse un bloc** pour le déplacer ;
   - **Edit** ou **clic droit** sur un bloc pour changer sa fondamentale, son type ou sa durée, le dupliquer ou le supprimer ;
   - **- / +** pour changer la durée de l'accord sélectionné.
5. **STYLE** et **INSTR** : choisis le rythme et le son, puis **PLAY**.
   - **ARP** : choisis un arpège (`1` = note la plus grave de l'accord, `x` = silence ; au-delà du nombre de notes on monte d'une octave). **STEP** règle la durée de chaque note, **MIRROR** compte les notes depuis le haut. `Off (style)` revient aux accords du style.
6. **DRAG MIDI** : glisse le bouton dans ton DAW. Un simple clic ouvre le dossier des exports (`Documents/Swell Chord Motion`).

> Astuce FL Studio : mets **INSTR** sur `MIDI Out`, puis route la sortie MIDI du plugin vers n'importe quel instrument.
> Comme l'export de OneMotion, les accords sortent sur le canal MIDI 1 et la basse sur le canal 2.
> En 3/4 et 6/8 (Waltz, Jazz Waltz, Flamenco 1-2, Polyrhythm), une durée de 4 vaut une mesure, comme sur OneMotion.

## CAPTURE : de l'audio au MIDI

<p align="center">
  <img src="docs/capture.jpg" alt="Onglet CAPTURE" width="820">
</p>

L'onglet **Capture** écoute un audio et écrit les notes qu'il entend. La détection tourne dans le plugin (modèle [Basic Pitch](https://github.com/spotify/basic-pitch) de Spotify, 230 Ko), sans internet et sans rien envoyer.

1. **Amène l'audio** :
   - **glisse un fichier** (WAV, AIFF, MP3, FLAC, OGG ; M4A et CAF sur Mac) sur le plugin, ou **OUVRIR...** ;
   - ou **REC** : envoie une piste dans l'entrée side-chain du plugin. Si le DAW joue, la prise démarre à la mesure suivante et dure le nombre de mesures choisi ; DAW arrêté, elle démarre au premier son. Arrêter le DAW ou **STOP** termine la prise. Elle est gardée en WAV dans `Documents/Swell Chord Motion/Captures`.
2. **Choisis le passage** : **MESURES** 1, 2, 4 (par défaut) ou 8 au tempo, ou **LIBRE** pour tirer la sélection à la souris. Un clic sur la forme d'onde déplace le début ; molette pour défiler, Cmd + molette pour zoomer. Le **TEMPO** est lu dans le nom du fichier (« 92bpm ») ou repris du DAW.
3. **Règle le résultat** :
   - **TYPE** (en haut) : ce qu'est le sample. *Auto* et *Piano* gardent toute la tessiture du piano. *Guitare* garde de Mi2 à Mi6. *Basse* (La0 à Do4) et *Mélodie* (Do2 à Do7) gardent **une note à la fois**. *Basse* trouve aussi les 808 plus graves que le La0 du piano (Sol♯0 à 26 Hz, courant en trap et drill), que le modèle rendait à l'octave ou à la quinte au-dessus ;
   - **GRILLE** : quantification 1/4 à 1/32, triolets, ou **OFF** pour garder le jeu tel quel (1/16 par défaut) ;
   - **NOTES** : *Moins de notes* garde les notes nettes, *Plus de notes* va aussi chercher les notes faibles (et fait plus d'erreurs). *Moins* et *Normal* enlèvent les fausses notes qu'ajoute souvent le modèle une octave au-dessus d'une note jouée ; *Plus* les garde. Dans tous les cas, le plugin mesure le niveau réel de chaque note dans l'audio. Il retire les notes beaucoup plus faibles que les notes fortes du fichier, ou cachées sous une note forte : ce sont les restes d'autres instruments dans un stem séparé ;
   - **un clic sur une note** la supprime (elle reste en pointillés, un autre clic la remet ; Cmd+Z marche aussi).
4. **Écoute** avec ▶ : les notes jouent avec l'instrument choisi (**INSTR**), en boucle sur la sélection. **SOURCE** ajoute l'audio d'origine pour comparer.
5. **GLISSER MIDI** dépose les notes dans le DAW (fichier MIDI, canal 1, au tempo de la capture).
6. **ACCORDS → PROGRESSION** (bonus) : détecte la tonalité, règle **SCALE** et remplit la progression avec un accord par demi-mesure, fusionné quand il se répète.

> **Ce qu'il faut savoir** : la détection est très bonne sur **un instrument seul** (piano, guitare, voix, basse, synthé). Sur **un morceau complet** (batterie, voix et instruments mélangés), les notes sont approximatives : c'est un point de départ à nettoyer, pas une partition. Les sons très brillants peuvent encore donner quelques notes fantômes à l'octave ou à la douzième.
>
> **Stems séparés** (piano, basse, instruments tirés d'un morceau) : ils gardent des restes des autres instruments. Basic Pitch ramène chaque fenêtre de 2 s à pleine échelle, donc il entend ces restes comme des notes. Le plugin les retire en mesurant le niveau réel de chaque note. Sur une basse ou un 808, choisis **TYPE → Basse**.

Limites de cette version :

- la capture side-chain dépend du DAW (il faut pouvoir envoyer une piste vers l'entrée d'un instrument) et n'a pas encore été essayée dans chaque DAW : le dépôt de fichier marche partout ;
- dans le **Standalone**, JUCE coupe l'entrée audio par défaut : décocher **Mute audio input** dans *Options → Audio/MIDI Settings* (le Mac demande aussi l'autorisation du micro) ;
- mesures en 4/4 ; 3 minutes d'audio au plus (au-delà, les 3 premières minutes) ;
- pas de séparation des instruments : pour un morceau complet, isole d'abord la partie voulue (stem).

Le modèle Basic Pitch (© 2022 Spotify AB) est sous licence Apache 2.0 ; son texte est dans `ThirdParty/basic-pitch/LICENSE` et dans le plugin (⚙ → *Licences tierces*). Il est lu par un petit moteur ONNX écrit pour le plugin (`Source/Capture/OnnxLite`), sans bibliothèque externe : le plugin ne grossit que d'environ 0,3 Mo.

## Lancer le Standalone

**Windows** : double-clique sur

```
build\SwellChordMotion_artefacts\Release\Standalone\Swell Chord Motion.exe
```

Au premier lancement, clique sur **Options** (en haut à gauche) puis **Audio/MIDI Settings** pour choisir ta carte son.

**Mac** : ouvre `build-mac/SwellChordMotion_artefacts/Release/Standalone/Swell Chord Motion.app`.

## Installer le plugin

| Format | Fichier généré | Où le copier |
|---|---|---|
| VST3 Windows | `build\SwellChordMotion_artefacts\Release\VST3\Swell Chord Motion.vst3` | `C:\Program Files\Common Files\VST3\` |
| VST3 Mac | copié automatiquement | `~/Library/Audio/Plug-Ins/VST3/` |
| AU Mac | copié automatiquement | `~/Library/Audio/Plug-Ins/Components/` |

Relance ensuite un scan des plugins dans ton DAW.

## Compiler depuis les sources

Le projet utilise [JUCE 8](https://juce.com), téléchargé automatiquement par CMake.

### Windows

Prérequis : [Visual Studio Build Tools 2022](https://visualstudio.microsoft.com/downloads/) (charge « Développement Desktop en C++ »), CMake et Git.

```powershell
winget install Kitware.CMake
winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
.\build.ps1
```

### Mac (Standalone + VST3 + AU, Apple Silicon et Intel)

```bash
xcode-select --install
brew install cmake
chmod +x build-mac.sh && ./build-mac.sh
```

## Structure du code

```
Source/
├── ChordEngine.h        théorie musicale, palette, noms d'accords
├── StyleEngine.h        les 57 styles OneMotion (notation, voicings, moteur de lecture)
├── SwellSynth.h         instruments intégrés
├── PluginProcessor.*    paramètres, progression (undo/redo), synchro DAW, export MIDI
├── PluginEditor.*       interface : palette, progression, clavier
├── TutorialOverlay.h    visite guidée du premier lancement
├── SwellLang.h          langue de l'interface (choix du plugin, sinon celui de l'app) et retraduction
├── CapturePanel.*       interface de l'onglet CAPTURE (forme d'onde, sélection, notes)
├── Capture/
│   ├── OnnxLite.*       lecteur ONNX minimal (les 23 opérations du modèle Basic Pitch)
│   ├── BasicPitch.*     modèle Basic Pitch : prédiction et création des notes
│   ├── CaptureTools.h   sélection, quantification, nettoyage, tonalité, accords, fichier MIDI
│   └── CaptureEngine.*  chargement, enregistrement side-chain, transcription en tâche de fond
└── SwellLookAndFeel.h   charte graphique Swell (couleurs, logo, boutons)
```

## Roadmap

- [ ] Instruments samplés (piano, Rhodes, guitare, cordes…)
- [ ] Onglet Melody
- [ ] Bibliothèque de progressions prêtes à l'emploi
- [ ] Sauvegarde / chargement de projets

---

<p align="center"><sub>Swell-audio · Chord Motion v1.7.0 · by @sevyondatracks</sub></p>
