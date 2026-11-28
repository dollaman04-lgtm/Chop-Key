#!/bin/bash
# Makes a ChopKey installer you can give to other people:
#   dist/ChopKey-<version>.dmg  (contains ChopKey Installer.pkg + Read Me First.txt)
#
# The installer puts:
#   ChopKey.component -> /Library/Audio/Plug-Ins/Components   (Logic, GarageBand)
#   ChopKey.vst3      -> /Library/Audio/Plug-Ins/VST3         (MPC software, Ableton, FL...)
#   ChopKey.clap      -> /Library/Audio/Plug-Ins/CLAP         (Bitwig, Reaper, FL Studio...)
#   ChopKey.app + "Set Up Stems" + "Uninstall ChopKey" -> /Applications/ChopKey
#
# Optional signing (removes the "unidentified developer" warning). Set these before running:
#   export DEV_ID_APP="Developer ID Application: Your Name (TEAMID)"
#   export DEV_ID_INSTALLER="Developer ID Installer: Your Name (TEAMID)"
#   export NOTARY_PROFILE="chopkey-notary"   # made once with: xcrun notarytool store-credentials
set -e
cd "$(dirname "$0")"
ROOT="$(pwd)"

VERSION=$(sed -n 's/^project(ChopKey VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
VERSION=${VERSION:-1.0.0}
ART="$ROOT/build/ChopKey_artefacts/Release"
DIST="$ROOT/dist"
WORK="$ROOT/build/installer"
ID=com.jraudio.chopkey

say() { echo; echo "==> $*"; }

#-- 1. build if needed --------------------------------------------------------
if [ ! -d "$ART/AU/ChopKey.component" ] || [ ! -d "$ART/VST3/ChopKey.vst3" ] || [ ! -d "$ART/Standalone/ChopKey.app" ]; then
  say "Building ChopKey first"
  ./build_mac.sh
fi
for f in "$ART/AU/ChopKey.component" "$ART/VST3/ChopKey.vst3" "$ART/Standalone/ChopKey.app"; do
  [ -d "$f" ] || { echo "Missing $f - the build didn't finish."; exit 1; }
done

rm -rf "$WORK" && mkdir -p "$WORK"/{au,vst3,clap,app,extras,scripts-au,pkgs} "$DIST"
HAS_CLAP=0
[ -e "$ART/CLAP/ChopKey.clap" ] && HAS_CLAP=1

#-- 2. stage files ------------------------------------------------------------
say "Staging files"
ditto "$ART/AU/ChopKey.component"   "$WORK/au/ChopKey.component"
ditto "$ART/VST3/ChopKey.vst3"      "$WORK/vst3/ChopKey.vst3"
[ "$HAS_CLAP" = 1 ] && ditto "$ART/CLAP/ChopKey.clap" "$WORK/clap/ChopKey.clap"
ditto "$ART/Standalone/ChopKey.app" "$WORK/app/ChopKey/ChopKey.app"

# Double-clickable helpers that end up in /Applications/ChopKey
cp install_stems.sh "$WORK/app/ChopKey/Set Up Stems.command"
cat > "$WORK/app/ChopKey/Uninstall ChopKey.command" <<'EOF'
#!/bin/bash
echo "This removes ChopKey (you'll be asked for your Mac password)."
read -r -p "Continue? [y/N] " a
[ "$a" = "y" ] || [ "$a" = "Y" ] || exit 0
sudo rm -rf /Library/Audio/Plug-Ins/Components/ChopKey.component \
            /Library/Audio/Plug-Ins/VST3/ChopKey.vst3 \
            /Library/Audio/Plug-Ins/CLAP/ChopKey.clap \
            /Applications/ChopKey
for p in au vst3 clap app; do sudo pkgutil --forget com.jraudio.chopkey.$p >/dev/null 2>&1 || true; done
read -r -p "Also remove stems and stem cache (~/Library/Application Support/ChopKey)? [y/N] " b
if [ "$b" = "y" ] || [ "$b" = "Y" ]; then rm -rf "$HOME/Library/Application Support/ChopKey"; fi
killall -9 AudioComponentRegistrar 2>/dev/null || true
echo "ChopKey removed."
EOF
cp README.md "$WORK/app/ChopKey/ChopKey Manual.md"
chmod +x "$WORK/app/ChopKey/"*.command

# Logic only notices a new Audio Unit after its registry restarts
cat > "$WORK/scripts-au/postinstall" <<'EOF'
#!/bin/bash
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOF
chmod +x "$WORK/scripts-au/postinstall"

#-- 3. code signing -----------------------------------------------------------
if [ -n "$DEV_ID_APP" ]; then
  say "Signing with $DEV_ID_APP"
  for b in "$WORK/au/ChopKey.component" "$WORK/vst3/ChopKey.vst3" "$WORK/app/ChopKey/ChopKey.app" $( [ "$HAS_CLAP" = 1 ] && echo "$WORK/clap/ChopKey.clap" ); do
    codesign --force --deep --timestamp --options runtime --sign "$DEV_ID_APP" "$b"
  done
else
  say "No Developer ID set - using an ad-hoc signature (people will see an 'unidentified developer' warning once)"
  for b in "$WORK/au/ChopKey.component" "$WORK/vst3/ChopKey.vst3" "$WORK/app/ChopKey/ChopKey.app" $( [ "$HAS_CLAP" = 1 ] && echo "$WORK/clap/ChopKey.clap" ); do
    codesign --force --deep --sign - "$b"
  done
fi

#-- 4. component packages -----------------------------------------------------
say "Building packages"
# Stop the installer from "relocating" a bundle to some other copy it finds on the Mac
make_plist() {
  pkgbuild --analyze --root "$1" "$2" >/dev/null
  /usr/libexec/PlistBuddy -c "Set :0:BundleIsRelocatable false" "$2" 2>/dev/null || true
  /usr/libexec/PlistBuddy -c "Set :0:BundleOverwriteAction upgrade" "$2" 2>/dev/null || true
}
make_plist "$WORK/au"   "$WORK/au.plist"
make_plist "$WORK/vst3" "$WORK/vst3.plist"
make_plist "$WORK/app"  "$WORK/app.plist"
[ "$HAS_CLAP" = 1 ] && make_plist "$WORK/clap" "$WORK/clap.plist"

pkgbuild --root "$WORK/au" --component-plist "$WORK/au.plist" --scripts "$WORK/scripts-au" \
         --identifier "$ID.au" --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/Components" "$WORK/pkgs/ChopKeyAU.pkg"
pkgbuild --root "$WORK/vst3" --component-plist "$WORK/vst3.plist" \
         --identifier "$ID.vst3" --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/VST3" "$WORK/pkgs/ChopKeyVST3.pkg"
if [ "$HAS_CLAP" = 1 ]; then
pkgbuild --root "$WORK/clap" --component-plist "$WORK/clap.plist" \
         --identifier "$ID.clap" --version "$VERSION" \
         --install-location "/Library/Audio/Plug-Ins/CLAP" "$WORK/pkgs/ChopKeyCLAP.pkg"
fi
pkgbuild --root "$WORK/app" --component-plist "$WORK/app.plist" \
         --identifier "$ID.app" --version "$VERSION" \
         --install-location "/Applications" "$WORK/pkgs/ChopKeyApp.pkg"

#-- 5. the installer people double-click --------------------------------------
mkdir -p "$WORK/resources"
cat > "$WORK/resources/welcome.txt" <<EOF
ChopKey $VERSION

Sample a record, stretch it to your tempo, split stems, chop it, and play the chops
on colour pads, MPC-style pads (banks A-H) and the keys.

This installs:
  - ChopKey Audio Unit (Logic, GarageBand)
  - ChopKey VST3 (MPC software, Ableton, FL Studio, Studio One...)
  - ChopKey CLAP (Bitwig, Reaper, FL Studio)
  - ChopKey standalone app, in Applications > ChopKey

Stem separation is optional: after installing, open Applications > ChopKey and
double-click "Set Up Stems" (one time, about 2 GB download).
EOF
cat > "$WORK/resources/conclusion.txt" <<'EOF'
ChopKey is installed.

  - In Logic or the MPC software, rescan plugins if ChopKey doesn't show up straight away.
  - For stems, open Applications > ChopKey and double-click "Set Up Stems".
  - The manual is in Applications > ChopKey > "ChopKey Manual.md".
EOF

CLAP_LINE=""; CLAP_CHOICE=""; CLAP_REF=""
if [ "$HAS_CLAP" = 1 ]; then
  CLAP_LINE='        <line choice="clap"/>'
  CLAP_CHOICE="    <choice id=\"clap\" title=\"CLAP (Bitwig, Reaper, FL Studio)\" description=\"ChopKey.clap in /Library/Audio/Plug-Ins/CLAP\"><pkg-ref id=\"$ID.clap\"/></choice>"
  CLAP_REF="    <pkg-ref id=\"$ID.clap\" version=\"$VERSION\">ChopKeyCLAP.pkg</pkg-ref>"
fi
cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>ChopKey $VERSION</title>
    <organization>$ID</organization>
    <welcome file="welcome.txt"/>
    <conclusion file="conclusion.txt"/>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_localSystem="true"/>
    <os-version min="11.0"/>
    <choices-outline>
        <line choice="au"/>
        <line choice="vst3"/>
$CLAP_LINE
        <line choice="app"/>
    </choices-outline>
    <choice id="au" title="Audio Unit (Logic, GarageBand)" description="ChopKey.component in /Library/Audio/Plug-Ins/Components">
        <pkg-ref id="$ID.au"/>
    </choice>
    <choice id="vst3" title="VST3 (MPC software and other DAWs)" description="ChopKey.vst3 in /Library/Audio/Plug-Ins/VST3">
        <pkg-ref id="$ID.vst3"/>
    </choice>
$CLAP_CHOICE
    <choice id="app" title="Standalone app + stem setup" description="ChopKey.app, Set Up Stems and Uninstall in /Applications/ChopKey">
        <pkg-ref id="$ID.app"/>
    </choice>
    <pkg-ref id="$ID.au" version="$VERSION">ChopKeyAU.pkg</pkg-ref>
    <pkg-ref id="$ID.vst3" version="$VERSION">ChopKeyVST3.pkg</pkg-ref>
$CLAP_REF
    <pkg-ref id="$ID.app" version="$VERSION">ChopKeyApp.pkg</pkg-ref>
</installer-gui-script>
EOF

PKG="$WORK/ChopKey Installer.pkg"
SIGN_ARGS=()
[ -n "$DEV_ID_INSTALLER" ] && SIGN_ARGS=(--sign "$DEV_ID_INSTALLER" --timestamp)
productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" \
             --package-path "$WORK/pkgs" "${SIGN_ARGS[@]}" "$PKG"

if [ -n "$DEV_ID_INSTALLER" ] && [ -n "$NOTARY_PROFILE" ]; then
  say "Notarizing the installer with Apple (takes a few minutes)"
  xcrun notarytool submit "$PKG" --keychain-profile "$NOTARY_PROFILE" --wait
  xcrun stapler staple "$PKG"
fi

#-- 6. the .dmg you send ------------------------------------------------------
say "Making the disk image"
DMGSRC="$WORK/dmg"
mkdir -p "$DMGSRC"
cp "$PKG" "$DMGSRC/"
if [ -n "$DEV_ID_INSTALLER" ]; then
cat > "$DMGSRC/Read Me First.txt" <<EOF
ChopKey $VERSION

1. Double-click "ChopKey Installer.pkg" and follow the steps.
2. Open your DAW / MPC software and rescan plugins if needed.
3. Optional: for stem separation, open Applications > ChopKey and double-click "Set Up Stems".
EOF
else
cat > "$DMGSRC/Read Me First.txt" <<EOF
ChopKey $VERSION

1. Double-click "ChopKey Installer.pkg".
   If your Mac says it "can't be opened because it is from an unidentified developer":
     - Click Done / OK,
     - open System Settings > Privacy & Security,
     - scroll down and click "Open Anyway" next to ChopKey Installer, then confirm.
   (On older macOS you can instead right-click the installer and choose Open.)
2. Follow the installer steps.
3. Open your DAW / MPC software and rescan plugins if ChopKey doesn't show up.
4. Optional: for stem separation, open Applications > ChopKey and double-click "Set Up Stems"
   (one time, about 2 GB download).

To remove ChopKey later: Applications > ChopKey > "Uninstall ChopKey".
EOF
fi

DMG="$DIST/ChopKey-$VERSION.dmg"
rm -f "$DMG"
for attempt in 1 2 3 4 5; do
  if hdiutil create -volname "ChopKey $VERSION" -srcfolder "$DMGSRC" -ov -format UDZO "$DMG" >/dev/null; then break; fi
  echo "hdiutil failed (attempt $attempt), retrying..."; sleep 5
  [ "$attempt" = 5 ] && exit 1
done
[ -n "$DEV_ID_APP" ] && codesign --force --sign "$DEV_ID_APP" --timestamp "$DMG"

cp "$PKG" "$DIST/ChopKey-$VERSION.pkg"
say "Done"
echo "  Send this:  $DMG"
echo "  (or just the installer: $DIST/ChopKey-$VERSION.pkg)"
