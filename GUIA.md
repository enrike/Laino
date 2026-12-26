# Guía rápida — Laino 0.4

## Instalar en Ubuntu Studio / Ardour

Descomprime el ZIP, abre la terminal dentro de la carpeta que contiene Laino.lv2 y ejecuta:

```sh
mkdir -p ~/.lv2
cp -r Laino.lv2 ~/.lv2/
```

Abre Ardour, vuelve a escanear los plugins si es necesario, y busca Laino. Es un plugin estéreo para Linux x86-64. Para VST3, instala la carpeta completa Laino.vst3 en ~/.vst3/. El formato LV2 conserva la URI y los índices de los parámetros de Laino 0.2; el VST3 conserva su identificador de 0.3.

Si solo se abre el editor genérico, asegúrate de tener todas las bibliotecas de sistema necesarias y de que el anfitrión admite la interfaz LV2 X11 con instance-access e idle. En Ubuntu las dependencias de interfaz habituales son libx11-6 y libcairo2.

## Windows y macOS (VST3)

Copia la carpeta completa `Laino.vst3` en la ubicación correspondiente y vuelve a escanear los plugins:

- Windows x64: `C:\Program Files\Common Files\VST3\`.
- macOS 12+ (Intel y Apple Silicon): `~/Library/Audio/Plug-Ins/VST3/`. La compilación tiene firma ad-hoc, no notarización de Apple.

El motor y los controles son los mismos que en Linux, con renderizado nativo y sin dependencias gráficas externas en Windows/macOS.

## Reducir ruido

1. Localiza un fragmento que contenga exclusivamente el ruido que deseas quitar (ruido de fondo, ventilación, un zumbido, etc.).
2. Reprodúcelo y pulsa **Capture noise**. Déjalo entre uno y tres segundos. No incluyas material que desees conservar.
3. Pulsa **Finish capture** y espera a que el estado diga **Noise print ready**.
4. Escucha el resto de la grabación. Ajusta **Reduction** (límite, dB), **Sensitivity** (cuánto ruido estima el algoritmo) y **Response** (velocidad de cierre del enmascaramiento). Un punto de partida moderado es 12–24 dB de reducción, sensibilidad entre 0 y +3 dB y 100 ms de respuesta.
5. Con **Difference** puedes escuchar lo que estás eliminando. Si reconoces demasiada voz o instrumento, reduce Sensitivity o Reduction. Desactiva Difference para escuchar la señal tratada.
6. Guarda la sesión después de terminar la captura; el perfil se almacena en el estado del VST3 o del LV2 cuando el anfitrión soporta State y URID Map.

Clear elimina el perfil. Una captura demasiado corta o silenciosa no destruye el perfil anterior. Si el transporte está parado y el DAW no procesa audio, la orden queda pendiente hasta que vuelva a ejecutar el plugin.

No es un separador de voz mediante IA: funciona mejor con ruido estacionario y con una muestra representativa. Un ruido variable, transitorios o material superpuesto a la señal útil pueden causar pérdida de contenido o artefactos metálicos.

## Otros usos

- **Gate:** atenúa bandas por debajo de un umbral de pico por bin FFT. Ratio es la pendiente de expansión, Range el máximo de atenuación.
- **Compress:** comprime bandas por encima del umbral. El control Ratio es la relación de compresión, Range limita la reducción.
- **Spectral shape:** edita los 19 controles con el ratón, rueda o teclas de dirección cuando el control esté seleccionado. Clic derecho restaura su valor inicial. Flat vuelve a una curva plana. Las bandas están espaciadas cada media octava.
- **Cross texture:** cruza amplitud y fase de ambos canales. A 100 % el resultado es un espectro común en ambos canales. Úsalo como tratamiento experimental, no como corrección transparente.
- **Mix:** mezcla paralela; la entrada seca está compensada con el mismo retardo que el procesador.
- **Difference:** escucha la diferencia entre señal seca y la mezcla seleccionada; con Mix al 100 % es seco menos procesado.
- **Output:** ajuste de ganancia final. No hay limitador, vigila los picos en el medidor del DAW.

Cada módulo se puede combinar con los demás. Para una señal sin tratamiento: sin perfil activo o Reduction a 0, Dynamics en Off, Shape plano, Cross a 0, Difference apagado, Output a 0 dB. El retardo coincide con el tamaño FFT elegido y el anfitrión debe compensarlo.

## Diferencias y límites

- FFT seleccionable: 256, 512, 1024, 2048, 4096 y 8192 muestras. A 48 kHz: 5.3, 10.7, 21.3, 42.7, 85.3 y 170.7 ms de latencia respectivamente (sin contar interfaz de audio). 4096 sigue siendo el valor inicial, por compatibilidad.
- Los tamaños pequeños tienen menor precisión por frecuencia. Para cambios de FFT, detén el transporte; se reinicia el historial y se aplica un breve fundido. La compensación del DAW debe actualizarse.
- Los perfiles se conservan en su resolución de captura y se convierten al tamaño activo. Si tienes un ruido tonal estrecho, vuelve a capturarlo con la resolución que finalmente utilices.
- No se importan presets ni curvas de Fira/ReaFIR. La curva de 19 bandas sustituye al editor libre anterior.
- La interfaz es de 1024 × 670 unidades lógicas, fija. Linux necesita X11/XWayland; Windows usa GDI+ y macOS Cocoa.
- Las pruebas automatizadas cargan los plugins reales, incluido el editor nativo, pero todavía no se han probado en Ardour o REAPER. La imagen de muestra contiene datos ilustrativos.
- Código fuente incluido. LV2 y VST3 para Linux y VST3 para Windows y macOS.
- No se ha realizado una comprobación de marcas registradas o de posibles coincidencias de nombre.
