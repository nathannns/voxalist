#!/bin/zsh
set -euo pipefail

ROOT_DIR="${0:A:h:h}"
BUILD_DIR="$ROOT_DIR/build-installer"
STAGE_DIR="$BUILD_DIR/pkg-stage"
DIST_DIR="${1:-$ROOT_DIR/dist}"

VERSION=$(sed -n 's/^project(Voxalist VERSION \([0-9.]*\).*/\1/p' "$ROOT_DIR/CMakeLists.txt")
if [[ -z "$VERSION" ]]; then
    VERSION="1.0.0"
fi

echo "==> Configuring Voxalist $VERSION Universal (arm64 + x86_64, macOS 13.0+)..."
cmake -S "$ROOT_DIR" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
    -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
    -DVOXALIST_BUILD_TESTS=OFF \
    -DVOXALIST_COPY_PLUGIN_AFTER_BUILD=OFF

JOBS=$(sysctl -n hw.ncpu)
echo "==> Building Standalone, VST3, and AU ($JOBS jobs)..."
cmake --build "$BUILD_DIR" --config Release --target Voxalist_Standalone -j"$JOBS"
cmake --build "$BUILD_DIR" --config Release --target Voxalist_VST3 -j"$JOBS"
cmake --build "$BUILD_DIR" --config Release --target Voxalist_AU -j"$JOBS"

ARTEFACTS="$BUILD_DIR/Voxalist_artefacts/Release"
APP_BUNDLE="$ARTEFACTS/Standalone/Voxalist.app"
VST3_BUNDLE="$ARTEFACTS/VST3/Voxalist.vst3"
AU_BUNDLE="$ARTEFACTS/AU/Voxalist.component"

# CODESIGN_IDENTITY="Developer ID Application: ..." signs for distribution (hardened runtime, secure timestamp,
# JUCE's generated entitlements: the Standalone keeps microphone access); without it the bundles are ad-hoc signed.
ENTITLEMENTS="$BUILD_DIR/Voxalist_artefacts/JuceLibraryCode"
echo "==> Cleaning extended attributes and signing bundles (${CODESIGN_IDENTITY:-ad-hoc})..."
for KIND in Standalone VST3 AU; do
    case $KIND in Standalone) BUNDLE="$APP_BUNDLE" ;; VST3) BUNDLE="$VST3_BUNDLE" ;; AU) BUNDLE="$AU_BUNDLE" ;; esac
    xattr -cr "$BUNDLE"
    if [[ -n "${CODESIGN_IDENTITY:-}" && "$CODESIGN_IDENTITY" != "-" ]]; then
        codesign --force --deep --timestamp --options runtime --entitlements "$ENTITLEMENTS/Voxalist_$KIND.entitlements" \
            --sign "$CODESIGN_IDENTITY" "$BUNDLE"
    else
        codesign --force --deep --sign - "$BUNDLE"
    fi
    codesign --verify --strict "$BUNDLE"
done

echo "==> Verifying Universal architectures..."
for BIN in \
    "$APP_BUNDLE/Contents/MacOS/Voxalist" \
    "$VST3_BUNDLE/Contents/MacOS/Voxalist" \
    "$AU_BUNDLE/Contents/MacOS/Voxalist"
do
    ARCHS=$(lipo -archs "$BIN")
    echo "    ${BIN:t} ($ARCHS)"
    if [[ "$ARCHS" != *"arm64"* || "$ARCHS" != *"x86_64"* ]]; then
        echo "ERROR: $BIN is not a universal binary ($ARCHS)" >&2
        exit 1
    fi
done

echo "==> Staging installer components..."
rm -rf "$STAGE_DIR"
mkdir -p \
    "$STAGE_DIR/au/root" "$STAGE_DIR/au/scripts" \
    "$STAGE_DIR/vst3/root" "$STAGE_DIR/vst3/scripts" \
    "$STAGE_DIR/app/root" "$STAGE_DIR/app/scripts" \
    "$STAGE_DIR/pkgs" "$STAGE_DIR/resources" \
    "$DIST_DIR"

ditto "$AU_BUNDLE" "$STAGE_DIR/au/root/Voxalist.component"
ditto "$VST3_BUNDLE" "$STAGE_DIR/vst3/root/Voxalist.vst3"
ditto "$APP_BUNDLE" "$STAGE_DIR/app/root/Voxalist.app"

cat > "$STAGE_DIR/au/scripts/postinstall" <<'EOF'
#!/bin/sh
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/Components/Voxalist.component" 2>/dev/null || true
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
EOF

cat > "$STAGE_DIR/vst3/scripts/postinstall" <<'EOF'
#!/bin/sh
xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/Voxalist.vst3" 2>/dev/null || true
exit 0
EOF

cat > "$STAGE_DIR/app/scripts/postinstall" <<'EOF'
#!/bin/sh
xattr -dr com.apple.quarantine "/Applications/Voxalist.app" 2>/dev/null || true
exit 0
EOF

chmod +x \
    "$STAGE_DIR/au/scripts/postinstall" \
    "$STAGE_DIR/vst3/scripts/postinstall" \
    "$STAGE_DIR/app/scripts/postinstall"

build_component_pkg() {
    local KEY="$1"
    local IDENT="$2"
    local INSTALL_LOC="$3"
    local OUT_PKG="$STAGE_DIR/pkgs/Voxalist-${KEY}.pkg"
    local COMP_PLIST="$STAGE_DIR/${KEY}/component.plist"

    pkgbuild --analyze --root "$STAGE_DIR/${KEY}/root" "$COMP_PLIST"
    python3 - "$COMP_PLIST" <<'PY'
import plistlib, sys
path = sys.argv[1]
with open(path, "rb") as f:
    items = plistlib.load(f)
for item in items:
    item["BundleIsRelocatable"] = False
    item["BundleHasStrictIdentifier"] = True
    item["BundleOverwriteAction"] = "upgrade"
with open(path, "wb") as f:
    plistlib.dump(items, f)
PY

    pkgbuild \
        --root "$STAGE_DIR/${KEY}/root" \
        --component-plist "$COMP_PLIST" \
        --scripts "$STAGE_DIR/${KEY}/scripts" \
        --identifier "$IDENT" \
        --version "$VERSION" \
        --install-location "$INSTALL_LOC" \
        "$OUT_PKG"
}

build_component_pkg "au"   "com.nathanaji.voxalist.pkg.au"   "/Library/Audio/Plug-Ins/Components"
build_component_pkg "vst3" "com.nathanaji.voxalist.pkg.vst3" "/Library/Audio/Plug-Ins/VST3"
build_component_pkg "app"  "com.nathanaji.voxalist.pkg.app"  "/Applications"

cat > "$STAGE_DIR/resources/welcome.html" <<EOF
<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<style>
body { font-family: -apple-system, BlinkMacSystemFont, "Helvetica Neue", sans-serif; font-size: 13px; line-height: 1.55; margin: 16px; }
h2 { font-size: 18px; margin-top: 0; }
ul { padding-left: 20px; }
code { font-family: ui-monospace, Menlo, monospace; font-size: 12px; }
</style>
</head>
<body>
<h2>Voxalist ${VERSION}</h2>
<p>This installer installs <strong>Voxalist</strong> by Signal Foundry (Universal Apple Silicon &amp; Intel, macOS 13.0+):</p>
<ul>
  <li><strong>Audio Unit (AU)</strong> &mdash; <code>/Library/Audio/Plug-Ins/Components/Voxalist.component</code></li>
  <li><strong>VST3 Plug-In</strong> &mdash; <code>/Library/Audio/Plug-Ins/VST3/Voxalist.vst3</code></li>
  <li><strong>Standalone App</strong> &mdash; <code>/Applications/Voxalist.app</code></li>
</ul>
<p>Click <strong>Customize</strong> during installation if you only want specific formats.</p>
</body>
</html>
EOF

cat > "$STAGE_DIR/resources/conclusion.html" <<EOF
<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<style>
body { font-family: -apple-system, BlinkMacSystemFont, "Helvetica Neue", sans-serif; font-size: 13px; line-height: 1.55; margin: 16px; }
h2 { font-size: 18px; margin-top: 0; }
</style>
</head>
<body>
<h2>Voxalist ${VERSION} Installed</h2>
<p>All selected plug-in formats and the Standalone app are ready to use.</p>
<p>If your DAW was already open during installation, restart it or rescan plug-ins so Voxalist appears in your plug-in list.</p>
</body>
</html>
EOF

cat > "$STAGE_DIR/Distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Voxalist ${VERSION}</title>
    <organization>com.nathanaji</organization>
    <domains enable_anyone="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <os-check script="pm_install_check();"/>
    <script>
    function pm_install_check() {
        if (system.compareVersions(system.version.ProductVersion, '13.0') &lt; 0) {
            my.result.title = 'macOS 13.0 or Newer Required';
            my.result.message = 'Voxalist requires macOS 13.0 (Ventura) or newer.';
            my.result.type = 'Fatal';
            return false;
        }
        return true;
    }
    </script>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <choices-outline>
        <line choice="choice_au"/>
        <line choice="choice_vst3"/>
        <line choice="choice_app"/>
    </choices-outline>
    <choice id="choice_au" visible="true" title="Audio Unit (AU)" description="Installs Voxalist.component to /Library/Audio/Plug-Ins/Components for Logic Pro, GarageBand, and AU hosts.">
        <pkg-ref id="com.nathanaji.voxalist.pkg.au"/>
    </choice>
    <choice id="choice_vst3" visible="true" title="VST3 Plug-In" description="Installs Voxalist.vst3 to /Library/Audio/Plug-Ins/VST3 for Ableton Live, Reaper, Cubase, Studio One, FL Studio, and VST3 hosts.">
        <pkg-ref id="com.nathanaji.voxalist.pkg.vst3"/>
    </choice>
    <choice id="choice_app" visible="true" title="Standalone Application" description="Installs Voxalist.app to /Applications.">
        <pkg-ref id="com.nathanaji.voxalist.pkg.app"/>
    </choice>
    <pkg-ref id="com.nathanaji.voxalist.pkg.au" version="${VERSION}" onConclusion="none">Voxalist-au.pkg</pkg-ref>
    <pkg-ref id="com.nathanaji.voxalist.pkg.vst3" version="${VERSION}" onConclusion="none">Voxalist-vst3.pkg</pkg-ref>
    <pkg-ref id="com.nathanaji.voxalist.pkg.app" version="${VERSION}" onConclusion="none">Voxalist-app.pkg</pkg-ref>
</installer-gui-script>
EOF

FINAL_PKG="$DIST_DIR/Voxalist-${VERSION}-Installer.pkg"
rm -f "$FINAL_PKG"

PRODUCTBUILD_ARGS=(
    --distribution "$STAGE_DIR/Distribution.xml"
    --resources "$STAGE_DIR/resources"
    --package-path "$STAGE_DIR/pkgs"
)
if [[ -n "${INSTALLER_SIGN_IDENTITY:-}" ]]; then
    PRODUCTBUILD_ARGS+=(--sign "$INSTALLER_SIGN_IDENTITY")
fi

productbuild "${PRODUCTBUILD_ARGS[@]}" "$FINAL_PKG"

# NOTARY_PROFILE = a `xcrun notarytool store-credentials` profile: notarize + staple (needs both signing identities).
if [[ -n "${NOTARY_PROFILE:-}" ]]; then
    echo "==> Notarizing (profile $NOTARY_PROFILE)..."
    xcrun notarytool submit "$FINAL_PKG" --keychain-profile "$NOTARY_PROFILE" --wait
    xcrun stapler staple "$FINAL_PKG"
    spctl --assess --type install -v "$FINAL_PKG"
fi

# The pkg holds its own copies: remove the staged/built bundles so macOS lists only one Voxalist.app.
rm -rf "$STAGE_DIR" "$ARTEFACTS/Standalone" "$ARTEFACTS/AU" "$ARTEFACTS/VST3"

echo "==> Done: $FINAL_PKG ($(du -h "$FINAL_PKG" | awk '{print $1}'))"
