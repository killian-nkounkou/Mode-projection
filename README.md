# NERA pour OBS Studio

**NERA** affiche les versets de la Bible et les paroles des chants dans OBS Studio.
Il est pensé pour les églises et les associations : un petit panneau, un clic pour
choisir, un clic pour projeter. Il remplace Bible Song Pro, directement dans OBS,
sans logiciel supplémentaire.

![OBS avec le panneau NERA](docs/images/obs-vue.png)

## Ce que fait NERA

- **Bible** : importe tes Bibles au format XML (Zefania), recherche par référence
  ou par mots, affiche la version (par exemple « LS » pour Louis Segond) et montre le verset suivant.
- **Chants** : bibliothèque, paroles découpées en pages, import de fichiers
  .txt, OpenLyrics et OpenSong, recherche de paroles en ligne.
- **Liste du culte** : l'ordre du programme, réorganisable en glissant.
- **Aperçu avant projection** : tu vérifies, puis tu projettes.
- **Surligneur** : met des mots en valeur, avec la couleur de ton choix.
- **Live ou Projection** : un bandeau pour la diffusion en ligne, ou le plein écran pour la salle.
- **Styles et thèmes** : polices, couleurs, fond image ou vidéo, et des thèmes prêts à l'emploi.
- **Écran de scène** pour le prédicateur : texte en cours et suivant, heure, chrono, message, miroir du programme.
- **Téléphone** : télécommande et écran de scène sur un téléphone, avec des QR codes. Rien à installer sur le téléphone.
- **Chants depuis Google Drive** : dépose des paroles depuis un autre ordinateur ou un téléphone,
  NERA les importe tout seul. Les fichiers sont supprimés après 7 jours, 30 jours ou jamais, au choix.
- **NDI**, raccourcis clavier, export et import de tous les réglages.

NERA suit la langue d'OBS (français ou anglais) et fonctionne sous Windows, macOS et Linux.

## Installer

Il faut **OBS Studio 31.1 ou plus récent**. Télécharge le fichier de ton ordinateur sur la page
[Releases](https://github.com/killian-nkounkou/mode-projection/releases), ferme OBS, puis installe :

| Ordinateur | Fichier | Installation |
| --- | --- | --- |
| Windows | `…windows-x64-setup.exe` | Double-clic, puis Suivant. NERA est copié dans `C:\ProgramData\obs-studio\plugins`. |
| macOS | `….pkg` | Double-clic. Si macOS refuse : clic droit, **Ouvrir**. |
| Linux | paquet de ta distribution | Installe-le avec ton gestionnaire de paquets. |

Rouvre OBS : le panneau se trouve dans le menu **Docks → NERA**, et les outils dans le menu **Outils → NERA**.

## Premiers pas

1. Dans le panneau NERA, onglet **Bible**, clique sur **Importer XML…** et choisis ta Bible.
2. Clique sur **Ajouter à la scène** pour placer l'affichage dans la scène OBS courante.
3. Choisis un verset ou un chant, puis clique sur **Projeter**. **Effacer** vide l'écran.

![Le panneau NERA](docs/images/dock-bible.png)

Le **guide utilisateur** illustré explique tout le reste pas à pas : styles, écran de scène,
téléphone, Google Drive, NDI et dépannage.

<p>
  <img src="docs/images/ecran-nuit.jpg" width="48%" alt="Verset avec surligneur">
  <img src="docs/images/ecran-live.jpg" width="48%" alt="Mode Live, bandeau en bas de l'image">
</p>

## Téléphone et écran de scène

**Outils → NERA - Contrôle par téléphone…** : coche *Activer l'accès par téléphone*, clique sur
*Appliquer*, puis scanne le QR code voulu avec le téléphone, qui doit être sur le même Wi-Fi.

![Contrôle par téléphone](docs/images/telephones.png)

Sécurité : seules les personnes qui ont le code d'accès et sont sur ton réseau peuvent
commander NERA. La connexion n'est pas chiffrée, évite les Wi-Fi publics. *Nouveau code*
rend les anciens QR codes inutilisables.

## Compiler depuis les sources

NERA est un plugin OBS en C++ avec Qt 6, basé sur
[obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate). Les builds
Windows, macOS et Linux sont faits par GitHub Actions à chaque envoi. Pour publier une version,
crée un tag de la forme `0.30.0` : la Release est publiée avec les installateurs.

```
cmake --preset ubuntu-x86_64
cmake --build --preset ubuntu-x86_64
```

## Licence

GPL-2.0 ou ultérieure. Ce projet n'est pas affilié à OBS Project.
Il ne modifie ni ne contient aucun fichier de Bible Song Pro.

## Écoute vocale (mise de côté, désactivée par défaut)

Cette fonction est présente dans le code mais désactivée dans les versions publiées (option `-DNERA_VOICE=ON` pour la reconstruire). Dans l'onglet Bible, **Écouter** capte une entrée audio d'OBS (le micro du prédicateur) et propose les versets annoncés à voix haute, par exemple « Jean trois seize ». Le verset n'est jamais affiché tout seul : tu cliques sur **Afficher** ou **Ignorer**.

1. Clique sur **Réglages voix**, choisis l'entrée audio et la précision.
2. Télécharge le modèle (une seule fois, 570 Mo en version précise).
3. Clique sur **Écouter**.

La reconnaissance (Whisper) est gratuite et tourne sur l'ordinateur, sans envoi sur internet. Sur un ordinateur sans carte graphique, compte quelques secondes de délai.

## Écran de scène à la carte, recherche et notes depuis le téléphone

- **Écran de scène** : le bouton « Écran de scène » > **Éléments affichés…** te laisse cocher ce que tu veux voir (texte à l'écran, texte suivant, programme, heure, chrono, message). La disposition s'ajuste seule et la scène est créée ou mise à jour dans OBS automatiquement, dès le démarrage.
- **Téléphone, recherche** : une carte « Chercher un verset » (référence comme `Jean 3:16`, ou des mots). Un appui sur un résultat l'affiche à l'écran.
- **Téléphone, notes du culte** : une carte « Notes du culte », avec la date du culte. Elles sont enregistrées tout de suite et visibles aussi sur l'ordinateur, dans Liste > Historique.
