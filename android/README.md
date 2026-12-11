# DragonLR para Android

Este directorio contiene el proyecto Android separado de las herramientas de PC que existen en la raíz.

## Estado actual

**Etapa 2 — backend Android, enlace condicional del runtime e importación de datos.**

En la primera ejecución, la aplicación copia los recursos de soporte versionados de games/ttt a su almacenamiento privado. Después crea una SurfaceView, entrega su ANativeWindow a C++ mediante JNI y crea un contexto EGL OpenGL ES 3.0 en un hilo nativo. La capa de ventana presenta una figura de prueba y ya tiene una ruta para subir a GLES el framebuffer RGBA convertido desde el lienzo CPU de PSP. El punto de entrega se marca al final de psp_gpu_to_window() en runtime/gpu/gpu.cpp. También incluye un puente táctil y un puente de mandos Android: botones estándar, cruceta y ejes del stick se traducen al estado de botones/analógico PSP.

La implementación Android está en runtime/ui/window_android.cpp. La implementación Win32 de runtime/ui/window.cpp se conserva; sus stubs genéricos quedan excluidos en Android.

Si existe generated/src/game_data.cpp y generated/src/tablas.cpp, CMake incorpora el runtime TTT y sus unidades generadas; si no existen, compila el shell de prueba. La integración del runtime ya tiene punto de entrada Android y la ruta de salida de vídeo software preparada, pero no he podido compilarla aquí ni validarla con una ISO/datos de juego. Por tanto, **todavía no afirmo que sea una APK jugable**.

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

## Preparación de los datos del juego\n\nLa generación de código se realiza en el host con las herramientas existentes del repositorio. Antes de sincronizar/compilar Android, ejecuta el proceso de preparación con tu propia ISO hasta generar generated/src. La aplicación espera encontrar en su directorio privado de archivos:\n\n- game/EBOOT.OLD y game/overlays/\n- assets/Packfile y el resto de assets preparados\n\nEl runtime crea DragonLR/generated/src como directorio de ejecución; desde ahí, sus rutas relativas ../../game y ../../assets apuntan a las carpetas indicadas. No se incluye ni se redistribuye una ISO o contenido protegido del juego. La importación de esas carpetas desde Android todavía está pendiente.\n\n## Siguientes tareas del port

1. Integrar las fuentes generadas por el recompilador TTT en CMake sin incluir ISOs ni datos protegidos.
2. Adaptar el renderizador GE: OpenGL 3.3 de escritorio no equivale a GLES 3.0.
3. Conectar completamente el puente táctil y de mandos al sistema de acciones del runtime.
4. Validar el backend AAudio y añadir vibración.
5. Adaptar ciclo de vida, almacenamiento y carga de datos.
6. Compilar y probar en dispositivos ARM64 reales.

Las herramientas de extracción y recompilación de PC se conservan como herramientas de preparación, no como runtime del teléfono.
