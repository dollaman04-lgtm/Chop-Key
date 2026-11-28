#!/bin/bash
# One-time setup for ChopKey's stem separation (Demucs, by Meta AI research).
# Installs a private Python environment in ~/Library/Application Support/ChopKey/stems-env
# and downloads the separation model (~80 MB). Needs about 2 GB of disk space.
set -e

DIR="$HOME/Library/Application Support/ChopKey"
ENV="$DIR/stems-env"
mkdir -p "$DIR"

pick_python() {
  for p in python3.12 python3.11 python3.10 python3.9 python3; do
    if command -v "$p" >/dev/null 2>&1; then
      v=$("$p" -c 'import sys; print("%d%02d" % sys.version_info[:2])')
      if [ "$v" -ge 309 ] && [ "$v" -le 312 ]; then echo "$p"; return; fi
    fi
  done
  for p in /opt/homebrew/bin/python3.12 /usr/local/bin/python3.12; do
    [ -x "$p" ] && { echo "$p"; return; }
  done
}

PY=$(pick_python)
if [ -z "$PY" ]; then
  if command -v brew >/dev/null 2>&1; then
    echo "Installing Python 3.12 with Homebrew..."
    brew install python@3.12
    PY=$(pick_python)
  else
    echo "Need Python 3.9-3.12. Run:  xcode-select --install   (or install Homebrew from https://brew.sh)"
    echo "then run this script again."
    exit 1
  fi
fi
echo "Using $PY ($("$PY" --version))"

if [ "$(uname -m)" = "arm64" ]; then TORCH=2.5.1; else TORCH=2.2.2; fi   # Intel Macs stop at 2.2.2

rm -rf "$ENV"
"$PY" -m venv "$ENV"
"$ENV/bin/python3" -m pip install --upgrade pip wheel
"$ENV/bin/python3" -m pip install "torch==$TORCH" "torchaudio==$TORCH" "numpy<2" soundfile tqdm pyyaml einops "julius>=0.2.3" dora-search
# demucs pins an old torchaudio it doesn't need for separation, so install it without its pins
"$ENV/bin/python3" -m pip install --no-deps "demucs==4.0.1" "openunmix==1.3.0"

echo "Downloading the separation model..."
"$ENV/bin/python3" -c "from demucs.pretrained import get_model; get_model('htdemucs'); print('Model ready')"

echo
echo "Stem separation is ready. In ChopKey press SPLIT STEMS."
