#include <jni.h>
#include <GLES3/gl3.h>
#include <android/log.h>

#include <string>

namespace {

constexpr char LOG_TAG[] = "DragonLR";
GLuint g_program = 0;
GLuint g_vertex_array = 0;
GLuint g_vertex_buffer = 0;

const char* VERTEX_SHADER = R"(#version 300 es
layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec3 aColor;
out vec3 vColor;

void main() {
    gl_Position = vec4(aPosition, 0.0, 1.0);
    vColor = aColor;
}
)";

const char* FRAGMENT_SHADER = R"(#version 300 es
precision mediump float;
in vec3 vColor;
out vec4 outColor;

void main() {
    outColor = vec4(vColor, 1.0);
}
)";

GLuint compileShader(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    if (shader == 0) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "glCreateShader failed");
        return 0;
    }

    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE) {
        GLint logLength = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
        std::string log(static_cast<size_t>(logLength > 0 ? logLength : 1), '\0');
        glGetShaderInfoLog(shader, logLength, nullptr, log.data());
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "Shader compilation failed: %s", log.c_str());
        glDeleteShader(shader);
        return 0;
    }

    return shader;
}

GLuint createProgram() {
    const GLuint vertexShader = compileShader(GL_VERTEX_SHADER, VERTEX_SHADER);
    const GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER, FRAGMENT_SHADER);
    if (vertexShader == 0 || fragmentShader == 0) {
        if (vertexShader != 0) glDeleteShader(vertexShader);
        if (fragmentShader != 0) glDeleteShader(fragmentShader);
        return 0;
    }

    const GLuint program = glCreateProgram();
    glAttachShader(program, vertexShader);
    glAttachShader(program, fragmentShader);
    glLinkProgram(program);

    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        GLint logLength = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &logLength);
        std::string log(static_cast<size_t>(logLength > 0 ? logLength : 1), '\0');
        glGetProgramInfoLog(program, logLength, nullptr, log.data());
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "Program link failed: %s", log.c_str());
        glDeleteProgram(program);
        return 0;
    }

    return program;
}

} // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeOnSurfaceCreated(JNIEnv*, jclass) {
    g_program = createProgram();

    constexpr GLfloat vertices[] = {
        // x, y,       r, g, b
         0.00f,  0.62f, 0.95f, 0.38f, 0.20f,
        -0.58f, -0.48f, 0.20f, 0.72f, 0.98f,
         0.58f, -0.48f, 0.35f, 0.88f, 0.48f
    };

    glGenVertexArrays(1, &g_vertex_array);
    glBindVertexArray(g_vertex_array);

    glGenBuffers(1, &g_vertex_buffer);
    glBindBuffer(GL_ARRAY_BUFFER, g_vertex_buffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat), nullptr);

    glEnableVertexAttribArray(1);
    glVertexAttribPointer(
            1, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(GLfloat),
            reinterpret_cast<const void*>(2 * sizeof(GLfloat)));

    glBindVertexArray(0);
}

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeOnSurfaceChanged(
        JNIEnv*, jclass, jint width, jint height) {
    glViewport(0, 0, width, height);
}

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeRender(JNIEnv*, jclass) {
    glClearColor(0.035f, 0.045f, 0.075f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (g_program == 0 || g_vertex_array == 0) {
        return;
    }

    glUseProgram(g_program);
    glBindVertexArray(g_vertex_array);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeGetRendererInfo(JNIEnv* env, jclass) {
    const GLubyte* version = glGetString(GL_VERSION);
    const GLubyte* renderer = glGetString(GL_RENDERER);

    const std::string versionText = version
            ? reinterpret_cast<const char*>(version)
            : "OpenGL ES no disponible";
    const std::string rendererText = renderer
            ? reinterpret_cast<const char*>(renderer)
            : "GPU no identificada";

    const std::string message =
            "DragonLR · Android ARM64\n" +
            versionText + "\nGPU: " + rendererText +
            "\nPrueba GLES3: activa · Runtime TTT: pendiente";

    return env->NewStringUTF(message.c_str());
}
