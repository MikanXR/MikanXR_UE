#!/usr/bin/env bash
# Copies the bound MikanXR client SDK into the plugin: its headers and its
# shared libraries. On Linux and macOS a shared library is both what the
# plugin links and what it loads, so the SDK's one lib folder fills
# bin/linux64 or bin/macarm64.
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# The engine's name for this platform, which names its build scripts, its binaries folder,
# and the files the Bind scripts write
case "$(uname -s)" in
	Darwin) UE_PLATFORM="Mac" ;;
	*) UE_PLATFORM="Linux" ;;
esac

if [[ ! -f "${ROOT_DIR}/SetMikanVars_${UE_PLATFORM}.sh" ]]; then
	echo "No client SDK bound. Run BindMikan.sh first."
	exit 1
fi
source "${ROOT_DIR}/SetMikanVars_${UE_PLATFORM}.sh"

PLUGIN_DIR="${ROOT_DIR}/Plugins/MikanXR_UE"
if [[ "${UE_PLATFORM}" == "Mac" ]]; then
	SDK_BIN_FOLDER="macarm64"
	LIB_EXT="dylib"
else
	SDK_BIN_FOLDER="linux64"
	LIB_EXT="so"
fi
PLUGIN_BIN_DIR="${PLUGIN_DIR}/ThirdParty/MikanXR/bin/${SDK_BIN_FOLDER}"
PLUGIN_INC_DIR="${PLUGIN_DIR}/ThirdParty/MikanXR/include"

if [[ ! -f "${MIKAN_DIST_PATH}/include/MikanAPI.h" ]]; then
	echo "No MikanXR client SDK at ${MIKAN_DIST_PATH}"
	exit 1
fi

# Whole replacement, so a header or library the SDK dropped drops here too
echo "Clear old SDK files"
mkdir -p "${PLUGIN_BIN_DIR}" "${PLUGIN_INC_DIR}"
rm -f "${PLUGIN_INC_DIR}"/*.h "${PLUGIN_BIN_DIR}"/*."${LIB_EXT}"

# Unreal Build Tool copies the libraries beside the plugin's own, so the
# copies from an earlier SDK go too
PLUGIN_OUT_DIR="${PLUGIN_DIR}/Binaries/${UE_PLATFORM}"
rm -f "${PLUGIN_OUT_DIR}"/libMikan*."${LIB_EXT}" "${PLUGIN_OUT_DIR}/libRefureku.${LIB_EXT}" \
	"${PLUGIN_OUT_DIR}/libglad.${LIB_EXT}"

echo "Copy Mikan libraries"
cp "${MIKAN_DIST_PATH}/lib"/*."${LIB_EXT}" "${PLUGIN_BIN_DIR}/"

echo "Copy Mikan header files"
cp "${MIKAN_DIST_PATH}/include"/*.h "${PLUGIN_INC_DIR}/"
