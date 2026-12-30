# Compila Fotograma.exe con MSVC y deja una carpeta lista para distribuir en .\dist
# Uso:  .\scripts\build-windows.ps1 -Qt C:\Qt\6.12.0\msvc2022_64 -FFmpeg C:\dev\ffmpeg
param(
  [Parameter(Mandatory)][string]$Qt,
  [Parameter(Mandatory)][string]$FFmpeg,
  [switch]$SkipTests
)
$ErrorActionPreference = 'Stop'
function Run { param($Exe) & $Exe @args; if ($LASTEXITCODE) { throw "$Exe terminó con código $LASTEXITCODE" } }
if (-not (Get-Command cl -ErrorAction SilentlyContinue)) { throw "Abre 'x64 Native Tools Command Prompt for VS 2022' y ejecuta powershell desde ahí." }
Set-Location (Split-Path $PSScriptRoot)
Run cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$Qt" "-DFFMPEG_ROOT=$FFmpeg"
Run cmake --build build
if (-not $SkipTests) { $env:PATH = "$FFmpeg\bin;$env:PATH"; Run ctest --test-dir build --output-on-failure }
Remove-Item dist -Recurse -Force -ErrorAction SilentlyContinue
Run cmake --install build --prefix dist
Run "$Qt\bin\windeployqt.exe" --release --no-translations --no-system-d3d-compiler --no-opengl-sw dist\Fotograma.exe
# Motor de voz y recorte, con las mismas versiones y sumas que scripts/motor.sh
$V = '1.13.8'; $N = "sherpa-onnx-v$V-win-x64-shared-MT-Release"; $T = Join-Path $env:TEMP 'fg-motor'
Remove-Item $T -Recurse -Force -ErrorAction SilentlyContinue; New-Item $T, dist\motor, dist\recursos -ItemType Directory -Force | Out-Null
Invoke-WebRequest "https://github.com/k2-fsa/sherpa-onnx/releases/download/v$V/$N.tar.bz2" -OutFile "$T\s.tar.bz2"
Invoke-WebRequest https://github.com/PeterL1n/RobustVideoMatting/releases/download/v1.0.0/rvm_mobilenetv3_fp32.onnx -OutFile dist\motor\rvm.onnx
if ((Get-FileHash "$T\s.tar.bz2").Hash -ne '6dffdc715a4465b989446a6105265d2cb345e7101591a17d35534b6758f6e8df') { throw 'La descarga de sherpa-onnx no coincide con su suma' }
if ((Get-FileHash dist\motor\rvm.onnx).Hash -ne '88d4531297118f595bf2fd60f6f566aec2e559393802d1f436c380f0cbbd2828') { throw 'La descarga del modelo no coincide con su suma' }
Run tar -xjf "$T\s.tar.bz2" -C $T
Copy-Item "$T\$N\lib\onnxruntime.dll", "$T\$N\lib\sherpa-onnx-c-api.dll" dist\motor
Copy-Item recursos\stickers, recursos\sonidos dist\recursos -Recurse
Write-Host "Listo: dist\Fotograma.exe"
