<p align="center"><img src="docs/icono.png" width="112" alt=""></p>
<h1 align="center">Fotograma</h1>
<p align="center">Editor de video para Windows. Gratis, open source y en español.<br>Sin marca de agua, sin cuenta y sin subir tus videos a ningún sitio.</p>
<p align="center"><a href="../../releases/latest/download/Fotograma-Instalar.exe"><b>Descargar para Windows (40 MB)</b></a></p>

![Fotograma con una plantilla vertical abierta](docs/plantillas.png)

## Instalar

1. Descarga [Fotograma-Instalar.exe](../../releases/latest/download/Fotograma-Instalar.exe) y ábrelo. No pide permisos de administrador.
2. Si Windows avisa de que no reconoce la aplicación, es porque aún no lleva firma digital. Pulsa «Más información» y «Ejecutar de todas formas». Antes puedes [comprobar el archivo](#comprobar-la-descarga).

¿Prefieres no instalar nada? Descarga [Fotograma-win64.zip](../../releases/latest/download/Fotograma-win64.zip), descomprime la carpeta entera y abre `Fotograma.exe`.

Necesita Windows 10 u 11 de 64 bits y 8 GB de memoria. No hace falta tarjeta gráfica dedicada.

## Qué puedes hacer

- **Cortar al ritmo de la música**, a mano o con 12 plantillas para video vertical, cuadrado y horizontal.
- **Cambiar el aspecto** con 21 filtros, 16 efectos y 19 transiciones.
- **Crear subtítulos automáticos** en 25 idiomas, con ocho estilos.
- **Poner voz**: graba la tuya o escribe un texto y que lo lea una voz sintética.
- **Quitar el fondo** de las personas, o el color de una pantalla verde.
- **Añadir** 75 stickers y 20 sonidos, y animar cualquier elemento.
- **Trabajar en serio** con ripple, roll, slip y slide, ruedas de color, LUT, cuatro scopes, mezclador, proxies y salida en ProRes o DNxHR.

| Filtros | Transiciones |
|---|---|
| ![Biblioteca de filtros](docs/filtros.png) | ![Biblioteca de transiciones](docs/transiciones.png) |
| **Subtítulos** | **Color** |
| ![Subtítulos con palabra resaltada](docs/subtitulos.png) | ![Ruedas de color y scopes](docs/color.png) |

## Privacidad

No hay registro, estadísticas ni publicidad. Los videos, la voz y los textos se procesan en tu equipo. El programa solo se conecta para descargar un modelo de voz la primera vez que lo necesitas, y pregunta antes.

## Comprobar la descarga

En PowerShell, dentro de la carpeta de la descarga:

```powershell
Get-FileHash .\Fotograma-Instalar.exe -Algorithm SHA256
```

El resultado debe coincidir con el que aparece en las notas de esa versión, en [Releases](../../releases/latest).

## Problemas e ideas

Cuéntalo en [Issues](../../issues). Si algo falla, indica tu versión de Windows, qué estabas haciendo y qué mensaje salió.

## Código

Está escrito en C++20 con Qt 6 y FFmpeg, sin Electron. En [COMPILAR.md](COMPILAR.md) están los pasos para compilarlo y la organización del código.

## Licencia

[GNU GPL v3](LICENSE). Puedes usarlo para lo que quieras, también en trabajos comerciales, y los videos que hagas son tuyos. Si redistribuyes el programa o una versión modificada, tiene que ser con esta misma licencia y con su código. Las piezas de terceros y sus licencias están en [packaging/LEEME.txt](packaging/LEEME.txt).

---

**English:** Fotograma is a free, open source video editor for Windows 10 and 11. No watermark, no account, and your footage stays on your computer. The interface is in Spanish. [Download the installer](../../releases/latest/download/Fotograma-Instalar.exe).
