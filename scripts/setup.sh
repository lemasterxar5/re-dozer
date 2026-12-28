#!/bin/bash
# setup.sh: gba-recomp at the version this port was made for, with its changes.
set -e
cd "$(dirname "$0")/.."
read -r _ url commit < patches/BASE.txt; commit="${commit%$'\r'}"
to=third_party/gba-recomp
if [ -e "$to" ]; then echo "$to already exists; move it away to start again"; exit 0; fi
mkdir -p third_party
git -c core.autocrlf=false clone -q --no-checkout "$url" "$to"
git -C "$to" config core.autocrlf false
git -C "$to" checkout -q "$commit"
git -C "$to" apply --whitespace=nowarn ../../patches/gba-recomp.patch
echo "gba-recomp $commit ready"
