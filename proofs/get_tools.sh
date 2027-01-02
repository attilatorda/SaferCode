#!/bin/sh
# Download CBMC and Bitwuzla for 64-bit Linux into a folder, without installing them:
#   sh proofs/get_tools.sh ~/proof-tools
#   python3 proofs/run_proofs.py --tools ~/proof-tools
set -eu
folder=${1:?usage: get_tools.sh FOLDER}
mkdir -p "$folder/download" "$folder/bin"
cd "$folder/download"

get() { # address, SHA-256
    file=${1##*/}
    [ -f "$file" ] || curl -fsSL -o "$file" "$1"
    echo "$2  $file" | sha256sum -c -
}
get https://github.com/diffblue/cbmc/releases/download/cbmc-6.11.0/ubuntu-24.04-cbmc-6.11.0-Linux.deb \
    b3721aa541038384d7801ea3aeabbcddc3e8845ac8f1cbff637cf8dec7481ac8
get https://github.com/bitwuzla/bitwuzla/releases/download/0.11.1/Bitwuzla-Linux-x86_64-static.zip \
    d826fd0ea337f30f988657b44ce3e4867fc81f093f54c8b92178093fad3b4cbb

dpkg-deb -x ubuntu-24.04-cbmc-6.11.0-Linux.deb cbmc
python3 -I -m zipfile -e Bitwuzla-Linux-x86_64-static.zip bitwuzla
cp cbmc/usr/bin/cbmc cbmc/usr/bin/goto-cc cbmc/usr/bin/goto-instrument ../bin/
find bitwuzla -name bitwuzla -type f -exec cp {} ../bin/ \;
chmod +x ../bin/*
../bin/cbmc --version
../bin/bitwuzla --version
