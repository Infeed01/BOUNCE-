#!/bin/bash
# Compila BOUNCE (ultima versione da GitHub) su questo Mac e lo installa in Plug-Ins (VST3 + AU).
# Log completo: build-mac.log nella stessa cartella di questo file.
HERE="$(cd "$(dirname "$0")" && pwd)"
LOG="$HERE/build-mac.log"
exec > >(tee "$LOG") 2>&1
set -e
echo "== BOUNCE: compilazione su Mac $(date)"
W="$HOME/Library/Caches/INFEED-BOUNCE-build"
mkdir -p "$W" && cd "$W"

# Xcode completo (non solo i Command Line Tools)
if [ -d /Applications/Xcode.app ]; then export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer; fi
xcodebuild -version || { echo "ERRORE: Xcode non trovato"; exit 1; }

# CMake: quello installato, altrimenti una copia locale
CMAKE="$(command -v cmake || true)"
if [ -z "$CMAKE" ]; then
  if [ ! -x "$W/cmake/CMake.app/Contents/bin/cmake" ]; then
    echo "== Scarico CMake"
    curl -fL -o cmake.tgz https://github.com/Kitware/CMake/releases/download/v3.31.6/cmake-3.31.6-macos-universal.tar.gz
    rm -rf cmake && mkdir cmake && tar xzf cmake.tgz -C cmake --strip-components=1
  fi
  CMAKE="$W/cmake/CMake.app/Contents/bin/cmake"
fi
"$CMAKE" --version | head -1

echo "== Scarico il codice di BOUNCE"
rm -rf src src.tgz && mkdir src
curl -fL -o src.tgz https://github.com/Infeed01/BOUNCE-/archive/refs/heads/main.tar.gz
tar xzf src.tgz -C src --strip-components=1
cd src
grep -m1 "project(BOUNCE VERSION" CMakeLists.txt

echo "== Configuro (Apple Silicon + Intel)"
"$CMAKE" -B build -G Xcode -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
echo "== Compilo (ci vuole qualche minuto)"
"$CMAKE" --build build --config Release --target Bounce_VST3 Bounce_AU --parallel 8 -- -quiet

echo "== Impacchetto e firmo"
ART="build/Bounce_artefacts/Release"; D="$W/dist"; rm -rf "$D" && mkdir -p "$D"
cp -R "$ART/VST3/BOUNCE.vst3" "$ART/AU/BOUNCE.component" "$D/"
for b in BOUNCE.vst3 BOUNCE.component; do mkdir -p "$D/$b/Contents/Resources/licenses"; cp ui/licenses/* "$D/$b/Contents/Resources/licenses/"; codesign --force --deep --sign - "$D/$b"; done
VER=$(sed -n 's/.*project(BOUNCE VERSION \([0-9.]*\)).*/\1/p' CMakeLists.txt)
(cd "$D" && ditto -c -k --sequesterRsrc --keepParent BOUNCE.vst3 "$HERE/BOUNCE-$VER-VST3.zip" && ditto -c -k --sequesterRsrc --keepParent BOUNCE.component "$HERE/BOUNCE-$VER-AU.zip")

echo "== Installer Mac (.pkg): VST3 + AU in /Library/Audio/Plug-Ins e cartella dei preset"
P="$W/pkg"; rm -rf "$P" && mkdir -p "$P/vst3root" "$P/auroot" "$P/scripts"
cp -R "$D/BOUNCE.vst3" "$P/vst3root/"; cp -R "$D/BOUNCE.component" "$P/auroot/"
cp installer/mac/postinstall "$P/scripts/"; chmod +x "$P/scripts/postinstall"
export COPYFILE_DISABLE=1
xattr -cr "$P/vst3root" "$P/auroot" "$P/scripts"   # niente file ._ (AppleDouble) dentro i bundle: romperebbero la firma
for k in vst3 au; do
  pkgbuild --analyze --root "$P/${k}root" "$P/$k.plist" >/dev/null
  plutil -replace 0.BundleIsRelocatable -bool NO "$P/$k.plist"   # installa sempre in Plug-Ins, mai "dentro" copie che stanno altrove
done
pkgbuild --root "$P/vst3root" --component-plist "$P/vst3.plist" --identifier com.infeed.bounce.vst3 --version "$VER" --install-location /Library/Audio/Plug-Ins/VST3 --scripts "$P/scripts" "$P/vst3.pkg"
pkgbuild --root "$P/auroot" --component-plist "$P/au.plist" --identifier com.infeed.bounce.au --version "$VER" --install-location /Library/Audio/Plug-Ins/Components --scripts "$P/scripts" "$P/au.pkg"
productbuild --distribution installer/mac/distribution.xml --resources installer/mac --package-path "$P" "$HERE/BOUNCE-$VER-Mac-Installer.pkg"
ls -la "$HERE/BOUNCE-$VER-Mac-Installer.pkg"

echo "== Installo in Plug-Ins"
mkdir -p ~/Library/Audio/Plug-Ins/VST3 ~/Library/Audio/Plug-Ins/Components
rm -rf ~/Library/Audio/Plug-Ins/VST3/BOUNCE.vst3 ~/Library/Audio/Plug-Ins/Components/BOUNCE.component
cp -R "$D/BOUNCE.vst3" ~/Library/Audio/Plug-Ins/VST3/
cp -R "$D/BOUNCE.component" ~/Library/Audio/Plug-Ins/Components/
killall -9 AudioComponentRegistrar 2>/dev/null || true
sleep 2
auval -v aufx IfBc Infd | tail -3 || true
echo "== FATTO: BOUNCE $VER installato"
