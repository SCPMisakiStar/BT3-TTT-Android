# DragonLR para Android

Este directorio contiene el proyecto Android, separado de las herramientas de PC que existen en la raíz del repositorio.

## Estado actual

**Etapa 2 — backend Android, enlace condicional del runtime e importación de datos.**

Implementado en el repositorio:

- Activity Android horizontal y superficie nativa mediante `SurfaceView`.
- Puente JNI hacia C++ y creación de contexto EGL/OpenGL ES 3.0.
- Backend de ventana Android en `runtime/ui/window_android.cpp`.
- Ruta para convertir y subir a GLES el framebuffer CPU generado por `psp_gpu_to_window()`.
- Controles táctiles y entrada de mandos Android (botones, cruceta y ejes analógicos).
- Backend de salida AAudio en `runtime/audio/sound.h`.
- Copia inicial de los recursos de soporte de `games/ttt`.
- Importación de las carpetas `game/` y `assets/` mediante el selector de carpetas de Android.
- CMake incorpora el runtime y las fuentes generadas cuando encuentra `generated/src/game_data.cpp` y `generated/src/tablas.cpp`. Si no están, compila el shell de prueba.

La implementación Win32 de `runtime/ui/window.cpp` se conserva. Sus stubs genéricos quedan excluidos en Android.

**No he podido compilar este proyecto con Android NDK ni probarlo en un teléfono durante esta sesión.** Por eso todavía no afirmo que la APK sea jugable ni que el runtime completo compile sin errores.

## Requisitos

- Android Studio compatible con Android Gradle Plugin 9.4.0.
- Gradle 9.6.0.
- JDK 17.
- Android SDK Platform 36.
- Android NDK 28.2.13676358.
- CMake 3.22.1.

## Configuración

| Ajuste | Valor |
| --- | --- |
| ABI | `arm64-v8a` |
| Android mínimo | API 29 (Android 10) |
| Compile SDK / Target SDK | API 36 |
| Gráficos | EGL + OpenGL ES 3.0 |
| Audio | AAudio |

## Preparar los datos

La generación de código se realiza en un PC con las herramientas existentes y una copia propia de la ISO. Ejecuta el proceso de preparación hasta generar:

- `generated/src/game_data.cpp` y `generated/src/tablas.cpp` (además de las demás unidades generadas).
- La carpeta `game/`, con `EBOOT.OLD` y `overlays/`.
- La carpeta `assets/`, con `Packfile/` y el resto de los assets preparados.

Las fuentes generadas deben existir en el checkout antes de sincronizar y compilar el proyecto Android para que CMake active el runtime TTT.

## Primer inicio de la aplicación

La aplicación copia los recursos de soporte de `games/ttt` a su almacenamiento privado. Después usa los botones de importación para seleccionar las carpetas `game/` y `assets/` preparadas en el PC.

Se copian a:

- `files/DragonLR/game/`
- `files/DragonLR/assets/`

El runtime crea `files/DragonLR/generated/src/` como directorio de ejecución. Desde ahí, las rutas relativas `../../game`, `../../assets` y `../../games/ttt` apuntan a la estructura esperada.

No se incluye ni se redistribuye una ISO ni contenido extraído protegido del juego.

## Trabajo pendiente

1. Compilar el target completo con NDK y corregir cualquier error real de compilación.
2. Validar la ruta del renderizador GE software y el escalado de imagen en GLES 3.0.
3. Probar controles táctiles y mandos con el runtime activo.
4. Validar AAudio, latencia, pausas y reanudación; añadir vibración.
5. Perfilar memoria y rendimiento en dispositivos ARM64, empezando por el Infinix Note 8.
