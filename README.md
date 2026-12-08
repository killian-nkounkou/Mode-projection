# Mode Projection — Plugin C++ pour OBS Studio

**Mode Projection** est un plugin natif développé en C++ pour **OBS Studio (`>= 31.1`)**, basé sur le SDK officiel (`libobs`) et le modèle `obs-plugintemplate`. Conçu pour les besoins de diffusion en direct d'églises et d'associations, il centralise la gestion de scènes, le rendu dynamique de textes (Bible, chants) et le contrôle d'overlays HTML/CSS en temps réel.

---

## 🏗️ Architecture & Choix techniques

* **Core & Interface native :** Exploitation de l'API `libobs` et du framework graphique **Qt** (intégré à OBS) pour la création des docks et boîtes de dialogue modales.
* **Parsing de données structurées :** Intégration d'un parseur XML pour l'ingestion et l'indexation locale de corpus bibliques au schéma **Zefania XML**.
* **Consommation d'API REST :** Requêtage asynchrone de l'API ouverte [LRCLIB](https://lrclib.net) pour la récupération dynamique de paroles de chants.
* **Rendu Web & Overlays (Lower Thirds) :** Génération et pilotage d'une vue web (`1920 × 1080`) injectée via le moteur Chromium embarqué d'OBS (*Browser Source*), assurant le découplage entre la logique métier et la couche de présentation.
* **Automatisation du graphe de scènes :** Manipulation programmatique des scènes, sources et transitions via l'API OBS (activation forcée du mode Studio, gestion des projecteurs).

---

## ✨ Fonctionnalités implémentées

### 1. Régie & Automatisation OBS
* **Bascule de contexte :** Commutation rapide entre les modes **Live** et **Projection** depuis la barre supérieure.
* **Mode Studio :** Activation automatique de la double prévisualisation (*Aperçu* / *Programme*), des transitions et de la *T-Bar* (barre de transition manuelle).
* **Écran de scène (Retour orateur) :** Scène dédiée et persistante affichant une horloge système, un timer dégressif configurable avec incréments rapides (`+5`, `+10`, `+15 min`) et un système de messagerie instantanée vers le pupitre.

### 2. Module NERA (Moteur de recherche & Diffusion)
* **Gestionnaire biblique :**
  * Importation et parsing de fichiers **Zefania XML** (aucun jeu de données propriétaire inclus).
  * Moteur de recherche hybride : par référence exacte avec validation clavier rapide (`Jn 3 16` + `Entrée` × 2) ou recherche plein texte par mots-clés (`car Dieu`).
  * Injection dans la scène courante en mode **Plein écran** ou **Bandeau** (affichage au clic, purge via le bouton *Effacer*).
* **Gestionnaire de chants :** CRUD sur la bibliothèque locale, pagination dynamique (paramétrage du nombre de lignes par page) et import distant via l'API `lrclib.net`.
* **Séquenceur (Onglet Liste) :** Construction du conducteur (déroulé de l'événement) avec réorganisation des éléments par *Drag & Drop*.
* **Moteur de rendu (Onglet Style) :** Personnalisation à chaud des feuilles de style et paramètres d'affichage en plein écran.

### 3. Contrôleur de Lower Thirds (Intégration Bible Song Pro)
* Interface de configuration dédiée permettant le positionnement et le paramétrage des éléments graphiques.
* Mise à jour en temps réel (*Hot-reload* / injection d'état) vers la source navigateur via le déclencheur **Appliquer au direct**.

---

## 📋 Prérequis environnement

* **OBS Studio :** Version `31.1` ou supérieure (architecture 64-bit).
* **Dépendance tierce :** **Bible Song Pro** (pour le rendu des sources d'affichage et l'intégration des Lower Thirds).
* **Jeu de données :** Fichier de traduction biblique conforme au standard **Zefania XML**.

---

## 🚀 Déploiement et Configuration

### 1. Installation des binaires
1. Récupérez les binaires compilés (`.dll` / `.so` / `.plugin`) depuis l'onglet *Releases* ou compilez les sources via **CMake**.
2. Déployez les fichiers dans le répertoire `obs-plugins` de votre installation OBS Studio.

### 2. Initialisation de la scène de retour
1. Sélectionnez la scène générée **`Écran de scène`**.
2. Ajoutez la source **Bible Song Pro** via le sélecteur de sources (`+`).
3. Déportez le flux vidéo vers l'écran de salle via le projecteur natif : **Clic droit sur le Programme → Projecteur plein écran**.

> ⚠️ **Contrainte d'intégrité :** Les identifiants de la scène **`Écran de scène`** et des sources préfixées par **`Scène - …`** sont référencés en dur par le plugin. Ne les renommez pas sous peine de lever des exceptions de pointeurs nuls lors de la mise à jour des états.

### 3. Intégration des Lower Thirds
1. Copiez le template `lower-thirds/lower-thirds.html` dans le répertoire racine de **Bible Song Pro**.
2. Dans OBS, instanciez une source **Navigateur** (selon la même configuration que `BSP_display.html`).
3. Définissez le *viewport* de la source à **`1920 × 1080`**.

---

## 📖 Utilisation

* **Dock NERA (`Docks → NERA`) :** Point d'entrée principal pour l'importation XML (`Importer XML…`), la recherche de versets, la gestion des chants, l'édition du conducteur (`Liste`) et le stylage (`Style`).
* **Outil Lower Thirds (`Outils → Lower Thirds`) :** Fenêtre de paramétrage spatial des bandeaux avec synchronisation immédiate vers le flux de sortie (`Appliquer au direct`).

---

## 🤖 Méthodologie de développement (AI-Assisted)

Ce projet a été développé selon une approche de **programmation assistée par IA** (*Vibe Coding* avec **Claude** d'Anthropic) :
* **Conception & Spécifications :** Définition des besoins fonctionnels (régie cultuelle), de l'ergonomie des docks et des contraintes d'intégration avec Bible Song Pro.
* **Génération & Itération :** Prototypage rapide du code natif C++ (`libobs` / Qt) et des vues web (HTML/JS) par prompt engineering itératif.
* **Intégration & Recette :** Compilation, débogage des accès mémoire/sources OBS, tests fonctionnels en conditions réelles et packaging.


## 📄 Licence

Distribué sous licence libre **GPL-2.0 ou ultérieure**. Voir le fichier `LICENSE` pour les conditions de redistribution et de modification.

