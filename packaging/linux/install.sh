#!/usr/bin/env bash
set -euo pipefail

PREFIX="${PREFIX:-$HOME/.local}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo "Installing LeeOsDAW to ${PREFIX}..."

install -d "${PREFIX}/bin"
install -d "${PREFIX}/share/applications"
install -d "${PREFIX}/share/icons/hicolor/scalable/apps"
install -d "${PREFIX}/share/doc/LeeOsDAW"

install -m 755 "${SCRIPT_DIR}/bin/LeeOsDAW" "${PREFIX}/bin/LeeOsDAW"
install -m 755 "${SCRIPT_DIR}/bin/leeos_plugin_scanner" "${PREFIX}/bin/leeos_plugin_scanner"
install -m 755 "${SCRIPT_DIR}/bin/leeos_plugin_host" "${PREFIX}/bin/leeos_plugin_host"

install -m 644 "${SCRIPT_DIR}/share/applications/leeos-daw.desktop" \
    "${PREFIX}/share/applications/leeos-daw.desktop"
install -m 644 "${SCRIPT_DIR}/share/icons/hicolor/scalable/apps/leeos-daw.svg" \
    "${PREFIX}/share/icons/hicolor/scalable/apps/leeos-daw.svg"
install -m 644 "${SCRIPT_DIR}/share/doc/LeeOsDAW/LICENSE" "${PREFIX}/share/doc/LeeOsDAW/LICENSE"
install -m 644 "${SCRIPT_DIR}/share/doc/LeeOsDAW/THIRD_PARTY_LICENSES.md" "${PREFIX}/share/doc/LeeOsDAW/THIRD_PARTY_LICENSES.md"
install -m 644 "${SCRIPT_DIR}/share/doc/LeeOsDAW/README.md" "${PREFIX}/share/doc/LeeOsDAW/README.md"

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "${PREFIX}/share/applications" >/dev/null 2>&1 || true
fi

echo "Installed! Make sure ${PREFIX}/bin is on your PATH, then run: LeeOsDAW"
