# DragonLR para Android

Este directorio contiene el proyecto Android inicial de DragonLR. Se mantiene separado del flujo de herramientas de PC que existe en la raíz del repositorio.

## Estado actual

**Etapa 0 — base Android y prueba nativa de OpenGL ES 3.0.**

La aplicación inicial:
- crea una Activity Android en orientación horizontal;
- carga una biblioteca C++ mediante JNI;
- crea un contexto OpenGL ES 3.0 con `GLSurfaceView`;
- compila shaders GLSL ES 3.00 y dibuja una figura de prueba;
- muestra la versión de OpenGL ES y el renderer informado por el dispositivo;
- genera únicamente para `arm64-v8a`.

Esto comprueba la estructura Android, el puente Java/JNI y una ruta mínima de renderizado GLES. **Todavía no ejecuta TTTRecomp ni contiene el runtime del juego adaptado.** No debe considerarse una APK jugable.

## Requisitos de compilación

- Android Studio compatible con Android Gradle Plugin 9.4.0.
- JDK 17.
- Android SDK Platform 36.
- Android NDK 28.2.13676358.
- CMake 3.22.1.

Abre este directorio (`android/`) como proyecto en Android Studio y permite que Gradle sincronice e instale los componentes que falten. La variante de depuración genera una aplicación con el sufijo `.debug` en su identificador.

## Configuración inicial

| Ajuste | Valor |
| --- | --- |
| ABI | `arm64-v8a` |
| Android mínimo | API 29 (Android 10) |
| Compile SDK | API 36 |
| Target SDK | API 36 |
| Gráficos de prueba | OpenGL ES 3.0 |

API 29 se eligió como punto de partida para el dispositivo de referencia. La compatibilidad con otros dispositivos y versiones deberá validarse durante el port.

## Próximas etapas del port

1. Incorporar una capa de plataforma Android sin alterar el comportamiento del runtime de PC.
2. Sustituir la ventana Win32 por una superficie Android y un backend GLES compatible con el renderizador del juego.
3. Adaptar la entrada táctil y los mandos Android al modelo de controles de PSP que utiliza el runtime.
4. Implementar salida de audio Android y el ciclo de vida de la aplicación.
5. Integrar las fuentes generadas por el recompilador y resolver las dependencias nativas de Android.
6. Compilar, probar y perfilar en dispositivos ARM64 reales.

Las herramientas de extracción y recompilación que se ejecutan en PC se conservarán como herramientas de preparación; no forman parte del proceso de ejecución dentro del teléfono.
