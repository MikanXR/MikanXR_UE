#!/usr/bin/env bash
# Copies the bound MikanXR client SDK into the plugin: its headers and its
# shared libraries. On Linux a shared library is both what the plugin links
# and what it loads, so the SDK's one lib folder fills bin/linux64.
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [[ ! -f "${ROOT_DIR}/SetMikanVars_Linux.sh" ]]; then
	echo "No client SDK bound. Run BindMikan.sh first."
	exit 1
fi
source "${ROOT_DIR}/SetMikanVars_Linux.sh"

PLUGIN_DIR="${ROOT_DIR}/Plugins/MikanXR_UE"
PLUGIN_BIN_DIR="${PLUGIN_DIR}/ThirdParty/MikanXR/bin/linux64"
PLUGIN_INC_DIR="${PLUGIN_DIR}/ThirdParty/MikanXR/include"

if [[ ! -f "${MIKAN_DIST_PATH}/include/MikanAPI.h" ]]; then
	echo "No MikanXR client SDK at ${MIKAN_DIST_PATH}"
	exit 1
fi

# Whole replacement, so a header or library the SDK dropped drops here too
echo "Clear old SDK files"
mkdir -p "${PLUGIN_BIN_DIR}" "${PLUGIN_INC_DIR}"
rm -f "${PLUGIN_INC_DIR}"/*.h "${PLUGIN_BIN_DIR}"/*.so

# Unreal Build Tool copies the libraries beside the plugin's own, so the
# copies from an earlier SDK go too
rm -f "${PLUGIN_DIR}/Binaries/Linux"/libMikan*.so "${PLUGIN_DIR}/Binaries/Linux/libRefureku.so" \
	"${PLUGIN_DIR}/Binaries/Linux/libglad.so"

echo "Copy Mikan libraries"
cp "${MIKAN_DIST_PATH}/lib"/*.so "${PLUGIN_BIN_DIR}/"

echo "Copy Mikan header files"
cp "${MIKAN_DIST_PATH}/include"/*.h "${PLUGIN_INC_DIR}/"
