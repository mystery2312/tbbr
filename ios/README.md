# TBBR iOS

Éditeur TBBR pour iPhone / iPad, en **WKWebView** avec un pont **CoreBluetooth**.
L'app se connecte à la pédale en **Bluetooth LE** (service `0xAE30`) ; un
contrôleur BLE-MIDI peut rester connecté à la pédale en parallèle. Les mises à
jour du firmware restent sur **Windows** (l'installateur USB n'a pas
d'équivalent iOS).

## Compiler sans Mac (GitHub Actions)

Le workflow `.github/workflows/ios.yml` construit un **IPA non signé** sur un
runner macOS :

1. GitHub → onglet **Actions** → **iOS unsigned build** → **Run workflow**.
2. À la fin, télécharger l'artefact **TBBR-unsigned-ipa** (contient
   `TBBR-unsigned.ipa`).
3. Signer et installer avec **Sideloadly** (Windows) ou **AltStore**.

Le workflow se déclenche aussi à chaque modification de `ios/**`,
`interface/app/**` ou `interface/fonts/**`.

## Sideloadly (Windows)

1. Installer Sideloadly et les pilotes Apple (iTunes / Apple Devices).
2. Brancher l'iPhone, faire confiance à l'ordinateur.
3. Glisser `TBBR-unsigned.ipa` dans Sideloadly, entrer l'Apple ID, démarrer.
4. Sur l'iPhone : Réglages → Général → VPN et gestion de l'appareil → faire
   confiance au développeur. iOS 16+ : activer le **mode développeur**
   (Réglages → Confidentialité et sécurité → Mode développeur), puis redémarrer.
5. Autoriser le Bluetooth au premier lancement.

Un **Apple ID gratuit** signe l'app pour **7 jours** ; il faut la re-signer
ensuite. Un compte **Apple Developer payant** donne **1 an**. L'app n'est pas
publiée sur l'App Store (projet GPL-3.0, distribution par sideload).

## Build local sur Mac

```sh
bash ios/stage_web.sh
brew install xcodegen
cd ios && xcodegen generate
open TBBR.xcodeproj
```

## Limites de cette première version

- **BLE uniquement** : pas de Web MIDI / USB MIDI dans WKWebView.
- **Pas de flash firmware** : utiliser l'installateur Windows.
- Export des presets / sauvegardes / IR via la **feuille de partage** iOS.
- L'import passe par le sélecteur de fichiers de WKWebView.
- Écran simulé de la pédale : fenêtre modale avec bouton **Fermer**.

## Structure

| Fichier | Rôle |
|---|---|
| `TBBR/AppDelegate.swift` | Démarrage, orientation paysage |
| `TBBR/WebViewController.swift` | WKWebView, messages natifs, fenêtre écran |
| `TBBR/BleBridge.swift` | CoreBluetooth : scan, connexion, notifications, écritures |
| `TBBR/FileBridge.swift` | Feuille de partage pour les exports |
| `web/ios-native.js` | `window.TBBRBle` → `webkit.messageHandlers` |
| `web/ios-ble.js` | Shim `navigator.bluetooth` (même contrat que l'Android) |
| `web/ios-file.js` | Interception des `<a download>` |
| `project.yml` | Projet XcodeGen |
| `stage_web.sh` | Copie l'éditeur web + les ponts dans le bundle |
