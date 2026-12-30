# Compilar Fotograma

Editor de video de escritorio nativo: C++20, Qt 6 Widgets y FFmpeg. Aquí está lo necesario para compilarlo, probarlo y orientarse en el código. Para descargarlo ya hecho, ve al [README](README.md).

## Compilar el .exe en Windows (MSVC)

1. **Visual Studio 2022** (o Build Tools) con «Desarrollo para el escritorio con C++». Trae CMake y Ninja.
2. **Qt 6.8 o posterior** (recomendada 6.12 LTS), componente *MSVC 2022 64-bit*, con el instalador de <https://www.qt.io/download-open-source>. Bastan Core, Gui y Widgets.
3. **FFmpeg 6.1 a 8.x, build «shared» de 64 bits** con carpetas `include`, `lib` y `bin`. Por ejemplo `win64-lgpl-shared` o `win64-gpl-shared` de <https://github.com/BtbN/FFmpeg-Builds/releases>. Descomprímelo en `C:\dev\ffmpeg`.
4. Abre **x64 Native Tools Command Prompt for VS 2022** y ejecuta:

```bat
cd C:\dev\fotograma
powershell -ExecutionPolicy Bypass -File scripts\build-windows.ps1 -Qt C:\Qt\6.12.0\msvc2022_64 -FFmpeg C:\dev\ffmpeg
```

El script configura, compila, pasa las pruebas y deja `dist\Fotograma.exe` con todas sus DLL (usa `windeployqt`). La carpeta `dist` se puede copiar a otro equipo.

A mano:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:\Qt\6.12.0\msvc2022_64 -DFFMPEG_ROOT=C:\dev\ffmpeg
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix dist
C:\Qt\6.12.0\msvc2022_64\bin\windeployqt.exe --release dist\Fotograma.exe
```

Las pruebas de exportación necesitan un codificador H.264 por software. Con un FFmpeg LGPL sin x264 ni OpenH264 fallarán esas pruebas: usa `-SkipTests` o el build GPL para probar.

> El binario entregado se compiló con MinGW (abajo). El camino con MSVC está escrito pero aún no se ha ejecutado: si algo no compila a la primera, será un ajuste menor.

## Compilar el .exe desde Ubuntu 24.04 (MinGW-w64)

Es el camino con el que se generó el binario entregado.

```bash
sudo sed -i 's/^Types: deb$/Types: deb deb-src/' /etc/apt/sources.list.d/ubuntu.sources && sudo apt update
sudo apt install g++-mingw-w64-x86-64-posix libz-mingw-w64-dev ninja-build cmake nasm qt6-base-dev qt6-base-dev-tools libffmpeg-nvenc-dev dpkg-dev
bash scripts/mingw-deps.sh ~/fg-deps                      # x264, FFmpeg y qtbase; unos 40 min con 2 núcleos
bash scripts/build-mingw.sh ~/fg-deps build-win dist
```

## Compilar en Linux para desarrollar

```bash
sudo apt install ninja-build cmake qt6-base-dev libav{codec,format,util}-dev libsw{scale,resample}-dev
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build --output-on-failure
```

`-DFG_SANITIZE=ON` activa ASan y UBSan; `-DFG_TSAN=ON`, ThreadSanitizer; `-DFG_BUILD_APP=OFF` compila solo el motor, sin Qt.

## Código

| Carpeta | Contenido | Depende de |
|---|---|---|
| `src/core` | Tiempo exacto, modelo inmutable, operaciones de edición, historial, proyecto JSON | nada |
| `src/media` | Lectura, caché, codificación, proxies, formas de onda, sincronización por audio | core, FFmpeg |
| `src/engine` | Catálogo de filtros, efectos y transiciones (`looks`), plantillas (`templates`), compositor, etalonaje, mezclador, reproducción, scopes, exportación y cola | media |
| `src/ai` | Voz y visión en local: transcripción con tiempos por palabra, subtítulos, lectura de texto, silueta de personas, descompresión de modelos | engine; carga `motor/` en tiempo de ejecución |
| `src/app` | Interfaz | ai, Qt |
| `src/cli` | `fotograma-cli`: `probe`, `make`, `render`, `bench`, `encoders`. No dibuja títulos: si el proyecto los tiene, avisa y no exporta | engine |
| `recursos` | Stickers y sonidos; `scripts/recursos.py` regenera los propios | |
| `tests` | 38 pruebas, con archivos generados al vuelo | ai |

Regla de capas: `core`, `media`, `engine` y `ai` no incluyen nada de Qt. La interfaz edita solo a través de `Document::apply`.

`Fotograma.exe --smoke <carpeta> <medios...>` recorre la interfaz sin intervención, guarda capturas y un informe, y devuelve 1 si algo falla. Úsalo en CI.

## Voz, subtítulos y recorte de fondo

`bash scripts/motor.sh win|linux <carpeta>` descarga sherpa-onnx 1.13.8 (la última con espeak-ng, que necesitan las voces Piper), ONNX Runtime y el modelo Robust Video Matting. El programa los busca en `motor/`, junto al ejecutable; sin esa carpeta arranca igual y avisa al usar esas funciones. En desarrollo: `FG_MOTOR` y `FG_RECURSOS` apuntan a otras carpetas, y `FG_FAKE_MIC=1` simula el micrófono.

Los modelos de voz no van en el paquete: la lista, con sus sumas SHA-256, está en `src/app/models.cpp`.

La silueta se calcula una vez por tramo de medio, se guarda como un video en grises en la caché y el compositor la lee como cualquier otro medio. Por eso no frena la reproducción.

`bash scripts/instalador.sh <carpeta del programa> <salida.exe>` crea el instalador con NSIS.

## Atajos principales

`Espacio` reproducir · `J K L` lanzadera · `Ctrl+K` cortar · `Q`/`W` recortar al cabezal · `Supr` / `Mayús+Supr` borrar / con ripple · `V B N Y U C` selección, ripple, roll, slip, slide, cuchilla · `Ctrl+T` disolvencia · `T` título · `R` grabar voz · `P` punto de animación · `Ctrl+Mayús+T` subtítulos · `M` marcador · `Mayús+M` región · `Ctrl+rueda` zoom · `Alt+clic` ignorar enlace A/V. Todos se cambian en Edición › Atajos de teclado.

## Licencias

- **Qt** (LGPL v3): enlace dinámico; conserva las DLL separadas.
- **Fotograma se distribuye bajo GPL v3**: une x264 (GPL v2 o posterior), espeak-ng y Robust Video Matting (GPL v3). Para un producto cerrado habría que quitar esas tres piezas.
- **sherpa-onnx** (Apache 2.0), **ONNX Runtime** (MIT), **bzip2** (BSD), **Fluent Emoji** (MIT). Los modelos que se descargan son de NVIDIA (CC BY 4.0) y Piper; el detalle está en `packaging/LEEME.txt`.
- **nlohmann/json** (MIT), en `third_party`.
- H.264, HEVC, AAC y ProRes tienen condiciones de patente o licencia propias: consúltalas con un abogado antes de vender.
