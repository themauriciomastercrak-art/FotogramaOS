#!/usr/bin/env bash
# Descarga las bibliotecas de voz y recorte (sherpa-onnx con onnxruntime, y el modelo Robust Video Matting).
# Uso: scripts/motor.sh win|linux <carpeta destino>
set -euo pipefail
OS=$1; OUT=$(realpath -m "$2"); V=1.13.8; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; mkdir -p "$OUT"
case $OS in
  win) N=sherpa-onnx-v$V-win-x64-shared-MT-Release; H=6dffdc715a4465b989446a6105265d2cb345e7101591a17d35534b6758f6e8df; F="lib/onnxruntime.dll lib/sherpa-onnx-c-api.dll";;
  linux) N=sherpa-onnx-v$V-linux-x64-shared; H=c0bdb7907d3a74bba1d55d22bf4d9fa75586cf1530614ebe88a27b9118e015c4; F="lib/libonnxruntime.so lib/libsherpa-onnx-c-api.so";;
esac
curl -sfL -o "$T/s.tar.bz2" "https://github.com/k2-fsa/sherpa-onnx/releases/download/v$V/$N.tar.bz2"
curl -sfL -o "$T/rvm.onnx" https://github.com/PeterL1n/RobustVideoMatting/releases/download/v1.0.0/rvm_mobilenetv3_fp32.onnx
echo "$H  $T/s.tar.bz2" | sha256sum -c --quiet
echo "88d4531297118f595bf2fd60f6f566aec2e559393802d1f436c380f0cbbd2828  $T/rvm.onnx" | sha256sum -c --quiet
tar xjf "$T/s.tar.bz2" -C "$T"; for f in $F; do cp "$T/$N/$f" "$OUT/"; done; cp "$T/rvm.onnx" "$OUT/"
echo "Motor listo en $OUT"
