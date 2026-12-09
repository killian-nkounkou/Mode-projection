# Mode Projection

Plugin pour OBS Studio (31.1 ou plus récent) destiné aux églises et aux associations.

- En haut de la fenêtre : **Live** ou **Projection**.
- Le mode Studio est activé : Aperçu, Programme, transitions et barre à glisser.
- **Écran de scène** : heure, compte à rebours avec titre (+5, +10, +15 min) et messages au prédicateur, dans une scène OBS
  modifiable. Ajoutez-y la source Bible Song Pro avec « + » dans Sources.
- La salle s'ouvre avec le projecteur habituel d'OBS (clic droit sur le Programme).

## NERA : Bible

1. Menu **Docks → NERA**, puis **Importer XML…** (format Zefania ; aucune Bible n'est fournie).
2. **Ajouter à la scène** : plein écran ou bandeau.
3. Tapez `Jn 3 16` puis Entrée (une seconde Entrée projette), ou des mots comme `car Dieu`.
4. Un clic sur un verset le projette ; **Effacer** le retire.

Onglets **Chants** (bibliothèque, lignes par page, recherche en ligne sur lrclib.net),
**Liste** (déroulé du culte, à réordonner par glisser) et **Style** (plein écran, en direct).

## Lower Thirds (Bible Song Pro)

1. Copiez `lower-thirds/lower-thirds.html` dans le dossier de Bible Song Pro.
2. Ajoutez-le dans OBS comme source Navigateur, de la même façon que `BSP_display.html`,
   en 1920 × 1080.
3. Menu **Outils → Lower Thirds** : placez les éléments, réglez-les, puis **Appliquer au direct**.

Ne renommez pas la scène « Écran de scène » ni ses sources « Scène - … ».

Licence : GPL-2.0 ou ultérieure. Ce projet n'est pas affilié à OBS Project.
Basé sur le modèle officiel obs-plugintemplate.
