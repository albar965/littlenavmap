#!/bin/bash

# Creates a single file Flatpak bundle from the files deployed by build_release.sh. Use it like create_deb.sh.
# No compiling is done here. The shared Qt libraries in "deploy/Little Navmap/lib" are used.
#
# Needs packages flatpak, flatpak-builder, appstream and librsvg2-common (reads the SVG icon).
# The runtime is downloaded on the first run.
#
# Install the resulting file with: flatpak install --user LittleNavmap-linux-x86_64-VERSION.flatpak

# Echo all commands and exit on failure
set -euxo pipefail

# Error checking for required variable APROJECTS
if [ -z "${APROJECTS:-}" ] ; then echo APROJECTS environment variable not set ; exit 1 ; fi
if [ ! -d "${APROJECTS}" ]; then echo "${APROJECTS}" does not exist ; exit 1 ; fi

APP_ID="org.littlenavmap.littlenavmap"
RUNTIME_VERSION="26.08"
FLATHUB="https://dl.flathub.org/repo/flathub.flatpakrepo"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DEPLOY_DIR="${APROJECTS}/deploy"
VERSION=$(head -n1 "${DEPLOY_DIR}/Little Navmap/version.txt")
# File time is the build time - do not use the current date to get the same result for the same files
RELEASE_DATE=$(date -u -r "${DEPLOY_DIR}/Little Navmap/version.txt" +%Y-%m-%d)

# clean setup workdir - flatpak-builder needs a file system supporting Linux permissions
WORKDIR="${DEPLOY_DIR}/flatpak"
rm -rf "${WORKDIR}"
mkdir -p "${WORKDIR}/files"

# copy navmap, navcon and xpcon release into one package like in create_deb.sh
cp -a "${DEPLOY_DIR}/Little Navmap/." "${WORKDIR}/files/"
rm -rf "${WORKDIR}/files/Little Navconnect" "${WORKDIR}/files/Little Xpconnect"
cp -a "${DEPLOY_DIR}/Little Navconnect" "${DEPLOY_DIR}/Little Xpconnect" "${WORKDIR}/files/"

cp "${SCRIPT_DIR}/flatpak/${APP_ID}.yml" "${SCRIPT_DIR}/flatpak/"*.desktop "${WORKDIR}/"
sed -e "s/@VERSION@/${VERSION}/g" -e "s/@DATE@/${RELEASE_DATE}/g" \
  "${SCRIPT_DIR}/flatpak/${APP_ID}.metainfo.xml" > "${WORKDIR}/${APP_ID}.metainfo.xml"

flatpak --user remote-add --if-not-exists flathub "${FLATHUB}"

cd "${WORKDIR}"
flatpak-builder --user --install-deps-from=flathub --default-branch=stable --disable-rofiles-fuse \
  --force-clean --repo=repo build "${APP_ID}.yml"

# The runtime is not a part of the file but will be downloaded from Flathub when installing
FILENAME="${DEPLOY_DIR}/LittleNavmap-linux-x86_64-${VERSION}.flatpak"
flatpak build-bundle --runtime-repo="${FLATHUB}" repo "${FILENAME}" "${APP_ID}" stable

cd "${DEPLOY_DIR}"
rm -rf "${WORKDIR}"
ls -l "${FILENAME}"
