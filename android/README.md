# DragonLR para Android

Este directorio contiene el proyecto Android separado de las herramientas de PC que existen en la raíz.

## Estado actual

**Etapa 1 — superficie Android nativa, EGL/GLES 3.0 y puente táctil inicial.**

La aplicación crea una SurfaceView, entrega su ANativeWindow a C++ mediante JNI y crea un contexto EGL OpenGL ES 3.0 en un hilo nativo. La capa de ventana presenta una figura de prueba y ya tiene una ruta para subir a GLES el framebuffer RGBA convertido desde el lienzo CPU de PSP. El punto de entrega se marca al final de psp_gpu_to_window() en runtime/gpu/gpu.cpp. También incluye un puente táctil y un puente de mandos Android: botones estándar, cruceta y ejes del stick se traducen al estado de botones/analógico PSP.

La implementación Android está en runtime/ui/window_android.cpp. La implementación Win32 de runtime/ui/window.cpp se conserva; sus stubs genéricos quedan excluidos en Android.

**Todavía no ejecuta TTTRecomp ni es una APK jugable.** La aplicación de prueba valida la ventana EGL y la entrada táctil, pero aún falta integrar el runtime recompilado, el renderizador GE, audio y mandos Android.

## Requisitos

- Android Studio compatible con Android Gradle Plugin 9.4.0.
- JDK 17.
- Android SDK Platform 36.
- Android NDK 28.2.13676358.
- CMake 3.22.1.

## Configuración

| Ajuste | Valor |
| --- | --- |
| ABI | arm64-v8a |
| Android mínimo | API 29 (Android 10) |
| Compile SDK / Target SDK | API 36 |
| Gráficos | EGL + OpenGL ES 3.0 |

## Siguientes tareas del port

1. Integrar las fuentes generadas por el recompilador TTT en CMake sin incluir ISOs ni datos protegidos.
2. Adaptar el renderizador GE: OpenGL 3.3 de escritorio no equivale a GLES 3.0.
3. Conectar completamente el puente táctil y de mandos al sistema de acciones del runtime.
4. Integrar el backend AAudio de runtime/audio/sound.h en el target nativo y añadir vibración.
5. Adaptar ciclo de vida, almacenamiento y carga de datos.
6. Compilar y probar en dispositivos ARM64 reales.

Las herramientas de extracción y recompilación de PC se conservan como herramientas de preparación, no como runtime del teléfono.
