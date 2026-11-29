#!/usr/bin/env bash
# stage_web.sh : prépare l'éditeur web pour l'app iOS (assets + ponts BLE/fichiers).
# À lancer avant xcodegen/xcodebuild, sur macOS (ou dans GitHub Actions).
set -euo pipefail
cd "$(dirname "$0")/.."

python3 interface/app/make_static.py

rm -rf ios/TBBR/Web
mkdir -p ios/TBBR/Web/js ios/TBBR/Web/css ios/TBBR/Web/fonts
cp interface/app/index.html interface/app/ecran.html interface/app/icon.svg ios/TBBR/Web/
if [ -f interface/app/manifest.webmanifest ]; then cp interface/app/manifest.webmanifest ios/TBBR/Web/; fi
cp interface/app/css/*.css ios/TBBR/Web/css/
cp interface/app/js/*.js ios/TBBR/Web/js/
cp ios/web/ios-native.js ios/web/ios-ble.js ios/web/ios-file.js ios/TBBR/Web/js/
cp interface/fonts/* ios/TBBR/Web/fonts/

python3 - <<'PY'
from pathlib import Path
root = Path("ios/TBBR/Web")
for name in ("index.html", "ecran.html"):
    p = root / name
    h = p.read_text(encoding="utf-8")
    i = h.index("<script src=")
    inject = ('<script src="js/ios-native.js"></script>\n'
              '<script src="js/ios-ble.js"></script>\n'
              '<script src="js/ios-file.js"></script>\n')
    h = h[:i] + inject + h[i:]
    fonts = ("<style>@font-face{font-family:Inter;font-weight:400;"
             "src:url(fonts/Inter-400.woff2) format('woff2')}"
             "@font-face{font-family:Inter;font-weight:500 700;"
             "src:url(fonts/Inter-700.ttf)}"
             "@font-face{font-family:Inter;font-weight:800 900;"
             "src:url(fonts/Inter-800.ttf)}"
             "@font-face{font-family:'JetBrains Mono';"
             "src:url(fonts/JetBrainsMono-700.ttf)}</style>\n</head>")
    h = h.replace("</head>", fonts, 1)
    p.write_text(h, encoding="utf-8")
print("iOS web assets staged")
PY
