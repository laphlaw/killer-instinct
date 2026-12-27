#!/usr/bin/env bash
# Pack the PyInstaller folder in an x86-64 AppImage.
set -euo pipefail
cd build/builder/dist
curl --fail --location --retry 3 -o runtime https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64
echo "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d  runtime" | sha256sum --check
ln -sf KI-Builder KI-Builder/AppRun
cat > KI-Builder/ki-builder.desktop <<'EOF'
[Desktop Entry]
Type=Application
Name=KI Builder
Exec=KI-Builder
Icon=ki-builder
Categories=Game;
EOF
cp ../../../tools/ki-builder/ki-builder.svg KI-Builder/
mksquashfs KI-Builder builder.squashfs -noappend -all-root -comp gzip
cat runtime builder.squashfs > KI-Builder.AppImage
chmod +x KI-Builder.AppImage
