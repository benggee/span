#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${1:-${ROOT_DIR}/build-release}"
DIST_DIR="${2:-${ROOT_DIR}/dist}"
VERSION="$(sed -n 's/^project(Span VERSION \([^ ]*\)).*/\1/p' "${ROOT_DIR}/CMakeLists.txt")"
ARCH="$(uname -m)"

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="${QT_ROOT_DIR}" \
    -DBUILD_TESTING=ON \
    -G Ninja
cmake --build "${BUILD_DIR}" --parallel

# Run the model and persistence suite before packaging the app bundle.
ctest --test-dir "${BUILD_DIR}" -R span_core_tests --output-on-failure

APP="${BUILD_DIR}/span.app"
"${QT_ROOT_DIR}/bin/macdeployqt" "${APP}" -always-overwrite -qmldir="${ROOT_DIR}/qml"

# Ad-hoc signing keeps the bundle internally consistent. Public distribution
# should replace this with a Developer ID signature and Apple notarization.
codesign --force --deep --sign - "${APP}"
codesign --verify --deep --strict --verbose=2 "${APP}"

mkdir -p "${DIST_DIR}"
DMG="${DIST_DIR}/span-${VERSION}-macOS-${ARCH}.dmg"
rm -f "${DMG}"
hdiutil create -volname "span" -srcfolder "${APP}" -ov -format UDZO "${DMG}"
echo "Created ${DMG}"
