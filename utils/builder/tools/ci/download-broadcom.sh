#!/usr/bin/env bash
# Download the kernel-compatible driver before scripts/ is copied to build/.
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
destination=${1:-"$root/scripts/lingmo-config/common/packages.chroot"}
package=broadcom-sta-dkms
# Debian's pool only keeps the current upload: when sid moves to a new
# revision this exact file disappears and the URL starts returning 404.
# Update version, URL and hash together, then re-run CI.
version=6.30.223.271-33
architecture=amd64
filename="${package}_${version}_${architecture}.deb"
url="https://deb.debian.org/debian/pool/non-free/b/broadcom-sta/$filename"
sha256=54566e3902dcaab235fb096cf61c3736d46572994a6027762e14d37a9d0ebc99

mkdir -p -- "$destination"
temporary=$(mktemp "$destination/.broadcom-download.XXXXXX")
trap 'rm -f -- "$temporary"' EXIT
curl --fail --location --silent --show-error --proto '=https' --proto-redir '=https' \
    --retry 3 --connect-timeout 30 --max-time 300 "$url" --output "$temporary"
printf '%s  %s\n' "$sha256" "$temporary" | sha256sum --check --status
[[ $(dpkg-deb -f "$temporary" Package) == "$package" ]]
[[ $(dpkg-deb -f "$temporary" Version) == "$version" ]]
[[ $(dpkg-deb -f "$temporary" Architecture) == "$architecture" ]]
chmod 0644 "$temporary"
mv -f -- "$temporary" "$destination/$filename"
printf 'Staged %s (%s, %s) in %s\n' "$package" "$version" "$architecture" "$destination"
