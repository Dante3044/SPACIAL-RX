# SPACIAL RX — AUDIO RX LABS

Plugin VST3 (estéreo) con dispersión de fase, nube granular, shimmer y ducking.
C++17 + JUCE 9.0.7, interfaz 100 % nativa (sin WebView).

## Estructura

    SpacialRX/
    ├── CMakeLists.txt
    ├── README.md
    ├── .gitignore
    ├── .github/workflows/build.yml
    └── Source/
        ├── PluginProcessor.h / .cpp   parámetros, ruta de señal, presets, A/B
        ├── SpacialDSP.h               smear, granular, glass, duck, soft clip
        ├── PluginEditor.h / .cpp      interfaz y visualizador
        └── CustomLookAndFeel.h        perillas, sliders y botones

## Compilar en GitHub

1. Crea un repositorio nuevo en github.com.
2. Descomprime el ZIP y sube el CONTENIDO de la carpeta `SpacialRX` a la raíz del
   repositorio, respetando las carpetas. Con terminal, dentro de `SpacialRX`:

       git init
       git add .
       git commit -m "SPACIAL RX 1.0.0"
       git branch -M main
       git remote add origin https://github.com/TU_USUARIO/TU_REPO.git
       git push -u origin main

   Si subes por la web, comprueba que `.github/workflows/build.yml` haya llegado
   (las carpetas que empiezan por punto a veces quedan ocultas). Si falta, créalo
   con **Add file → Create new file** escribiendo esa ruta completa como nombre.
3. Abre la pestaña **Actions** → **Build SPACIAL RX**.
4. Cuando termine en verde, entra en la ejecución y descarga, en **Artifacts**,
   `SPACIAL-RX-VST3-Windows-x64`.

## Instalar

Descomprime la descarga y copia la carpeta completa `SPACIAL RX.vst3` a
`C:\Program Files\Common Files\VST3\`. Después, vuelve a escanear plugins en tu DAW.

## Notas de diseño

- El valor en ms bajo SMEAR es una estimación del retardo de grupo; el parámetro es 0–100 %.
- El limitador de salida es lineal hasta -3 dBFS y solo curva (tanh) por encima.
- FREEZE necesita que haya entrado algo de audio; con el buffer vacío no congela.
- A/B compara dos ajustes durante la sesión; la ranura B no se guarda en el proyecto.
- Los presets no cambian INPUT, OUTPUT ni BYPASS.

## Licencia de JUCE

JUCE 9 se usa bajo AGPLv3 o bajo una licencia comercial. Si vas a distribuir el
plugin sin publicar su código fuente, revisa https://juce.com antes.
