#include "psp.h"
#include "ui/vk_present.h"
#include <cstdlib>

#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <sys/sysinfo.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef EGL_OPENGL_ES3_BIT
#define EGL_OPENGL_ES3_BIT 0x0040
#endif

extern std::atomic<bool> abierta;

namespace {
constexpr char LOG_TAG[] = "DragonLR";
std::mutex surface_mutex;
std::mutex info_mutex;
std::condition_variable surface_ready;
ANativeWindow* native_window = nullptr;
EGLDisplay display = EGL_NO_DISPLAY;
EGLSurface surface = EGL_NO_SURFACE;
EGLContext context = EGL_NO_CONTEXT;
EGLConfig egl_config = nullptr;
std::atomic<unsigned> window_gen{0};   // bumped whenever Java hands us a different (or no) Surface
unsigned egl_gen = 0;                  // generation the current EGLSurface was made for
JavaVM* g_vm=nullptr;                  // for the name dialog (called from the game thread)
jclass g_main_cls=nullptr;
std::atomic<int> osk_st{2};            // 0 dialog open, 1 accepted, 2 cancelled (the game reads this)
std::mutex osk_mutex;
std::string osk_text;
bool use_vk=false;                     // Vulkan presenter instead of EGL/GLES (opt-in, TTT_PRESENTER=vulkan)
unsigned vk_gen=0;
std::atomic<bool> g_paused{false};     // the game waits at the next frame boundary while the app has no Surface
GLuint triangle_program = 0, texture_program = 0;
GLuint triangle_vao = 0, triangle_vbo = 0;
GLuint texture_vao = 0, texture_vbo = 0, canvas_texture = 0;
int canvas_texture_width = 0, canvas_texture_height = 0;
std::vector<uint32_t> rgba_canvas;
GLuint external_texture = 0;
int view_width = 0, view_height = 0;
std::string renderer_info = "DragonLR · esperando superficie Android";
std::atomic<uint32_t> touch_buttons{0}, gamepad_buttons{0};
std::atomic<int> touch_x{128}, touch_y{128}, gamepad_x{128}, gamepad_y{128};
std::atomic<bool> frame_ready{false};
const auto clock_origin = std::chrono::steady_clock::now();

const char* triangle_vs = R"(#version 300 es
layout(location=0) in vec2 p;
layout(location=1) in vec3 c;
out vec3 color;
void main(){ gl_Position=vec4(p,0.0,1.0); color=c; })";
const char* triangle_fs = R"(#version 300 es
precision mediump float;
in vec3 color;
out vec4 outColor;
void main(){ outColor=vec4(color,1.0); })";
const char* texture_vs = R"(#version 300 es
layout(location=0) in vec2 p;
layout(location=1) in vec2 uv;
out vec2 texCoord;
void main(){ gl_Position=vec4(p,0.0,1.0); texCoord=uv; })";
const char* texture_fs = R"(#version 300 es
precision mediump float;
in vec2 texCoord;
uniform sampler2D image;
out vec4 outColor;
void main(){ outColor=texture(image,texCoord); })";

GLuint compile_shader(GLenum type, const char* source) {
    GLuint shader=glCreateShader(type);
    if(!shader) return 0;
    glShaderSource(shader,1,&source,nullptr);
    glCompileShader(shader);
    GLint ok=GL_FALSE;
    glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(ok!=GL_TRUE){
        char log[1024]={};
        glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
        __android_log_print(ANDROID_LOG_ERROR,LOG_TAG,"Shader error: %s",log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}
GLuint make_program(const char* vs_source,const char* fs_source) {
    GLuint vs=compile_shader(GL_VERTEX_SHADER,vs_source);
    GLuint fs=compile_shader(GL_FRAGMENT_SHADER,fs_source);
    if(!vs||!fs){ if(vs)glDeleteShader(vs); if(fs)glDeleteShader(fs); return 0; }
    GLuint program=glCreateProgram();
    glAttachShader(program,vs); glAttachShader(program,fs); glLinkProgram(program);
    glDeleteShader(vs); glDeleteShader(fs);
    GLint ok=GL_FALSE;
    glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(ok!=GL_TRUE){
        char log[1024]={};
        glGetProgramInfoLog(program,sizeof(log),nullptr,log);
        __android_log_print(ANDROID_LOG_ERROR,LOG_TAG,"Link error: %s",log);
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

bool create_egl(ANativeWindow* window) {
    display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if(display==EGL_NO_DISPLAY) return false;
    EGLint major=0,minor=0;
    if(eglInitialize(display,&major,&minor)!=EGL_TRUE) return false;
    const EGLint attrs[]={
        EGL_SURFACE_TYPE,EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,
        EGL_DEPTH_SIZE,0,EGL_STENCIL_SIZE,0,EGL_NONE
    };
    EGLConfig config=nullptr;
    EGLint count=0;
    if(eglChooseConfig(display,attrs,&config,1,&count)!=EGL_TRUE||count<1) return false;
    egl_config=config;
    const EGLint context_attrs[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    context=eglCreateContext(display,config,EGL_NO_CONTEXT,context_attrs);
    if(context==EGL_NO_CONTEXT) return false;
    surface=eglCreateWindowSurface(display,config,window,nullptr);
    if(surface==EGL_NO_SURFACE) return false;
    if(eglMakeCurrent(display,surface,surface,context)!=EGL_TRUE) return false;
    eglSwapInterval(display,1);
    egl_gen=window_gen.load(std::memory_order_acquire);

    view_width=ANativeWindow_getWidth(window);
    view_height=ANativeWindow_getHeight(window);
    glViewport(0,0,view_width,view_height);
    triangle_program=make_program(triangle_vs,triangle_fs);
    texture_program=make_program(texture_vs,texture_fs);

    const GLfloat tri[]={
         0.00f, 0.62f, 0.95f,0.38f,0.20f,
        -0.58f,-0.48f, 0.20f,0.72f,0.98f,
         0.58f,-0.48f, 0.35f,0.88f,0.48f
    };
    glGenVertexArrays(1,&triangle_vao);
    glGenBuffers(1,&triangle_vbo);
    glBindVertexArray(triangle_vao);
    glBindBuffer(GL_ARRAY_BUFFER,triangle_vbo);
    glBufferData(GL_ARRAY_BUFFER,sizeof(tri),tri,GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,5*sizeof(GLfloat),nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,5*sizeof(GLfloat),
                          reinterpret_cast<const void*>(2*sizeof(GLfloat)));

    const GLfloat quad[]={
        -1,-1,0,1, 1,-1,1,1, -1,1,0,0, 1,1,1,0
    };
    glGenVertexArrays(1,&texture_vao);
    glGenBuffers(1,&texture_vbo);
    glBindVertexArray(texture_vao);
    glBindBuffer(GL_ARRAY_BUFFER,texture_vbo);
    glBufferData(GL_ARRAY_BUFFER,sizeof(quad),quad,GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,4*sizeof(GLfloat),nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,4*sizeof(GLfloat),
                          reinterpret_cast<const void*>(2*sizeof(GLfloat)));
    glBindVertexArray(0);
    glGenTextures(1,&canvas_texture);
    glBindTexture(GL_TEXTURE_2D,canvas_texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);

    const char* version=reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const char* renderer=reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    {
        std::lock_guard<std::mutex> lock(info_mutex);
        renderer_info=std::string("DragonLR · Android EGL\n")+
            (version?version:"OpenGL ES no disponible")+"\nGPU: "+
            (renderer?renderer:"desconocida")+
            "\nVentana Android: activa · Runtime TTT: pendiente";
    }
    __android_log_print(ANDROID_LOG_INFO,LOG_TAG,"EGL %d.%d; %s",major,minor,renderer?renderer:"GPU desconocida");
    return triangle_program!=0 && texture_program!=0;
}

void destroy_egl() {
    // Release GL objects while this thread still owns the EGL context.
    if(display!=EGL_NO_DISPLAY && context!=EGL_NO_CONTEXT && eglGetCurrentContext()==context){
        if(canvas_texture) glDeleteTextures(1,&canvas_texture);
        if(triangle_vbo) glDeleteBuffers(1,&triangle_vbo);
        if(texture_vbo) glDeleteBuffers(1,&texture_vbo);
        if(triangle_vao) glDeleteVertexArrays(1,&triangle_vao);
        if(texture_vao) glDeleteVertexArrays(1,&texture_vao);
        if(triangle_program) glDeleteProgram(triangle_program);
        if(texture_program) glDeleteProgram(texture_program);
    }
    if(display!=EGL_NO_DISPLAY){
        eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if(surface!=EGL_NO_SURFACE) eglDestroySurface(display,surface);
        if(context!=EGL_NO_CONTEXT) eglDestroyContext(display,context);
        eglTerminate(display);
    }
    display=EGL_NO_DISPLAY; surface=EGL_NO_SURFACE; context=EGL_NO_CONTEXT;
    triangle_vbo=texture_vbo=triangle_vao=texture_vao=canvas_texture=0;
    triangle_program=texture_program=0;
    canvas_texture_width=canvas_texture_height=0;
    external_texture=0;
    frame_ready.store(false,std::memory_order_relaxed);
}
} // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeSetSurface(JNIEnv* env,jclass cls,jobject java_surface) {
    if(!g_vm) env->GetJavaVM(&g_vm);
    if(!g_main_cls) g_main_cls=static_cast<jclass>(env->NewGlobalRef(cls));
    ANativeWindow* next=java_surface?ANativeWindow_fromSurface(env,java_surface):nullptr;
    {
        std::lock_guard<std::mutex> lock(surface_mutex);
        if(next==native_window){ if(next) ANativeWindow_release(next); }   // same window again (surfaceChanged): keep the EGLSurface
        else{
            if(native_window) ANativeWindow_release(native_window);
            native_window=next;
            window_gen.fetch_add(1,std::memory_order_acq_rel);
        }
    }
    surface_ready.notify_all();
}
extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeOskResult(JNIEnv* env,jclass,jstring text,jboolean ok) {
    std::string value;
    if(text){ const char* u=env->GetStringUTFChars(text,nullptr); if(u){ value=u; env->ReleaseStringUTFChars(text,u); } }
    { std::lock_guard<std::mutex> lock(osk_mutex); osk_text=value; }
    osk_st.store(ok==JNI_TRUE?1:2,std::memory_order_release);
}
extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeSetPaused(JNIEnv*,jclass,jboolean paused) {
    g_paused.store(paused==JNI_TRUE,std::memory_order_release);
}

namespace {
// The app lost its Surface (home button, another app) and got a new one: make a fresh EGLSurface for it. The GL context and the
// texture stay, so the game continues exactly where it was. Returns false when there is nothing to draw on right now.
bool refresh_surface(){
    if(display==EGL_NO_DISPLAY||context==EGL_NO_CONTEXT) return false;
    const unsigned gen=window_gen.load(std::memory_order_acquire);
    if(gen!=egl_gen||surface==EGL_NO_SURFACE){
        ANativeWindow* window=nullptr;
        {
            std::lock_guard<std::mutex> lock(surface_mutex);
            window=native_window;
            if(window) ANativeWindow_acquire(window);
        }
        eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if(surface!=EGL_NO_SURFACE){ eglDestroySurface(display,surface); surface=EGL_NO_SURFACE; }
        egl_gen=gen;
        if(!window) return false;
        ANativeWindow_setBuffersGeometry(window,0,0,WINDOW_FORMAT_RGBA_8888);
        surface=eglCreateWindowSurface(display,egl_config,window,nullptr);
        ANativeWindow_release(window);
        if(surface==EGL_NO_SURFACE||eglMakeCurrent(display,surface,surface,context)!=EGL_TRUE){
            __android_log_print(ANDROID_LOG_ERROR,LOG_TAG,"nueva superficie EGL: 0x%x",eglGetError());
            surface=EGL_NO_SURFACE;
            return false;
        }
        eglSwapInterval(display,1);
        __android_log_print(ANDROID_LOG_INFO,LOG_TAG,"superficie EGL recreada");
    }
    EGLint w=0,h=0;
    if(eglQuerySurface(display,surface,EGL_WIDTH,&w)&&eglQuerySurface(display,surface,EGL_HEIGHT,&h)&&w>0&&h>0){ view_width=w; view_height=h; }
    return true;
}
} // namespace
extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeSetTouchState(JNIEnv*,jclass,jint buttons,jint x,jint y) {
    touch_buttons.store(static_cast<uint32_t>(buttons),std::memory_order_relaxed);
    touch_x.store(x,std::memory_order_relaxed);
    touch_y.store(y,std::memory_order_relaxed);
}
extern "C" JNIEXPORT void JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeSetGamepadState(JNIEnv*,jclass,jint buttons,jint x,jint y) {
    gamepad_buttons.store(static_cast<uint32_t>(buttons),std::memory_order_relaxed);
    gamepad_x.store(x,std::memory_order_relaxed);
    gamepad_y.store(y,std::memory_order_relaxed);
}
extern "C" JNIEXPORT jstring JNICALL
Java_com_scpmisakistar_dragonlr_MainActivity_nativeGetRendererInfo(JNIEnv* env,jclass) {
    std::lock_guard<std::mutex> lock(info_mutex);
    return env->NewStringUTF(renderer_info.c_str());
}

bool psp_window_init(int) {
    ANativeWindow* window=nullptr;
    {
        std::unique_lock<std::mutex> lock(surface_mutex);
        if(!surface_ready.wait_for(lock,std::chrono::seconds(15),[]{return native_window!=nullptr;})){
            __android_log_print(ANDROID_LOG_ERROR,LOG_TAG,"Timed out waiting for SurfaceView");
            return false;
        }
        window=native_window;
        ANativeWindow_acquire(window);
    }
    const char* want=getenv("TTT_PRESENTER");
    if(want&&!strcmp(want,"vulkan")){
        if(vkp::init(window)){
            use_vk=true;
            vk_gen=window_gen.load(std::memory_order_acquire);
            view_width=(int)vkp::S.ext.width; view_height=(int)vkp::S.ext.height;
            {
                std::lock_guard<std::mutex> lock(info_mutex);
                renderer_info=std::string("DragonLR · Android Vulkan\nGPU: ")+vkp::S.gpu;
            }
            ANativeWindow_release(window);
            abierta=true;
            return true;
        }
        vkp::log("no disponible: se usa OpenGL ES");
        vkp::shutdown();
    }
    ANativeWindow_setBuffersGeometry(window,0,0,WINDOW_FORMAT_RGBA_8888);
    bool ok=create_egl(window);
    ANativeWindow_release(window);
    if(!ok){ destroy_egl(); return false; }
    abierta=true;
    return true;
}
void psp_android_shutdown(){ if(use_vk){ vkp::shutdown(); use_vk=false; } destroy_egl(); abierta=false; }
void psp_link_queue(const char*) {}
void psp_window_wait(volatile bool* done){
    while(done&&!*done&&abierta) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}
uint32_t* psp_window_pixels();
int psp_window_canvas_width();
int psp_window_canvas_height();

void psp_window_paint(){
    // paused: the whole game (one scheduler thread) waits here, at a frame boundary, until the app has a Surface again
    while(g_paused.load(std::memory_order_acquire)&&abierta) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if(use_vk){
        const unsigned gen=window_gen.load(std::memory_order_acquire);
        bool again=false;
        if(gen!=vk_gen){
            vk_gen=gen;
            ANativeWindow* w=nullptr;
            { std::lock_guard<std::mutex> lock(surface_mutex); w=native_window; if(w) ANativeWindow_acquire(w); }
            if(w){ vkp::set_window(w); ANativeWindow_release(w); again=true; }
            else vkp::set_window(nullptr);
        }
        if(vkp::S.ext.width>0){ view_width=(int)vkp::S.ext.width; view_height=(int)vkp::S.ext.height; }
        const bool has=frame_ready.exchange(false,std::memory_order_acq_rel);
        if(has){
            const int width=psp_window_canvas_width(), height=psp_window_canvas_height();
            const uint32_t* source=psp_window_pixels();
            if(source&&width>0&&height>0) vkp::present(source,width,height);
        }else if(again||vkp::S.needSwapchain) vkp::present(nullptr,0,0);
        return;
    }
    if(!refresh_surface()) return;
    if(display==EGL_NO_DISPLAY||surface==EGL_NO_SURFACE) return;
    glViewport(0,0,view_width,view_height);
    glClearColor(0.0f,0.0f,0.0f,1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    const bool has_game_frame=frame_ready.exchange(false,std::memory_order_acq_rel);
    // A repaint without a new game frame must show the previous one: falling back to the test triangle here made the picture flicker.
    GLuint image_texture=canvas_texture_width>0?canvas_texture:external_texture;
    if(has_game_frame && canvas_texture){
        const int width=psp_window_canvas_width();
        const int height=psp_window_canvas_height();
        const uint32_t* source=psp_window_pixels();
        if(source && width>0 && height>0){
            const bool size_changed = width!=canvas_texture_width || height!=canvas_texture_height;
            rgba_canvas.resize(static_cast<size_t>(width)*height);
            for(size_t i=0;i<rgba_canvas.size();i++){
                const uint32_t p=source[i];
                rgba_canvas[i]=(p&0xFF00FF00u)|((p&0x00FF0000u)>>16)|((p&0x000000FFu)<<16);
            }
            glBindTexture(GL_TEXTURE_2D,canvas_texture);
            glPixelStorei(GL_UNPACK_ALIGNMENT,4);
            if(size_changed){
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
                canvas_texture_width=width;
                canvas_texture_height=height;
            }
            glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,rgba_canvas.data());
            image_texture=canvas_texture;
        }
    }
    if(image_texture&&texture_program){
        // keep the picture's aspect ratio (black bars) instead of stretching it over the whole screen
        int vx=0,vy=0,vw=view_width,vh=view_height;
        if(image_texture==canvas_texture&&canvas_texture_width>0&&canvas_texture_height>0&&view_width>0&&view_height>0){
            const long long lhs=static_cast<long long>(view_width)*canvas_texture_height;
            const long long rhs=static_cast<long long>(view_height)*canvas_texture_width;
            if(lhs>rhs){ vw=static_cast<int>(rhs/canvas_texture_height); vx=(view_width-vw)/2; }
            else if(lhs<rhs){ vh=static_cast<int>(lhs/canvas_texture_width); vy=(view_height-vh)/2; }
        }
        glViewport(vx,vy,vw,vh);
        glUseProgram(texture_program);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,image_texture);
        glUniform1i(glGetUniformLocation(texture_program,"image"),0);
        glBindVertexArray(texture_vao);
        glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    }else if(triangle_program){
        glUseProgram(triangle_program);
        glBindVertexArray(triangle_vao);
        glDrawArrays(GL_TRIANGLES,0,3);
    }
    glBindVertexArray(0);
    if(eglSwapBuffers(display,surface)!=EGL_TRUE)
        __android_log_print(ANDROID_LOG_WARN,LOG_TAG,"eglSwapBuffers: 0x%x",eglGetError());
    }
void psp_window_frame_ready(){frame_ready.store(true,std::memory_order_release);}
bool psp_window_hook_due(){return frame_ready.load(std::memory_order_acquire);}
void psp_window_texture(unsigned texture,int,int,int,int,void*){external_texture=texture;}
double psp_window_present_gpu(bool){return -1.0;}
void psp_window_texture_dual(unsigned){}
void psp_window_texture_mid(unsigned,int){}
void psp_window_mid_stats(int* n,double* avg,double* mx){if(n)*n=0;if(avg)*avg=0;if(mx)*mx=0;}
double psp_window_mid_due(){return 0.0;}
void psp_window_mid_paint(){}
void psp_window_notice(const char* s){if(s)__android_log_print(ANDROID_LOG_INFO,LOG_TAG,"%s",s);}
void psp_window_repeat(int){}
void psp_window_target(int* w,int* h){if(w)*w=view_width>0?view_width:480;if(h)*h=view_height>0?view_height:272;}
double psp_window_fps(){return 0.0;}
double psp_window_aspect(){return view_height>0?static_cast<double>(view_width)/view_height:480.0/272.0;}
uint32_t psp_window_buttons(){return touch_buttons.load(std::memory_order_relaxed)|gamepad_buttons.load(std::memory_order_relaxed);}
void psp_window_sample(){}
void psp_window_lat(int,int){}
int psp_window_language(){return 1;}
void psp_window_busy(int,int,int){}
void psp_window_rumble(float,float,int){}
void psp_window_rumble_set(int,float,float,int){}
void psp_window_stick(uint8_t* x,uint8_t* y){
    const int gx=gamepad_x.load(std::memory_order_relaxed);
    const int gy=gamepad_y.load(std::memory_order_relaxed);
    const bool gamepad_moving=(gx<120||gx>136||gy<120||gy>136);
    if(x)*x=static_cast<uint8_t>(gamepad_moving?gx:touch_x.load(std::memory_order_relaxed));
    if(y)*y=static_cast<uint8_t>(gamepad_moving?gy:touch_y.load(std::memory_order_relaxed));
}
int psp_input_local(int,uint32_t*,uint8_t*,uint8_t*){return 1;}
bool psp_window_report_requested(){return false;}
bool psp_window_capture_requested(){return false;}
int psp_window_debug(){return 0;}
int psp_window_aniso(){return 0;}
int psp_window_bias(){return 0;}
bool psp_window_dump_requested(){return false;}
bool psp_window_scene_requested(){return false;}
bool psp_window_lod_toggle(){return false;}
// The game runs on fibers with their own (mmap'ed) stacks and ART cannot run JNI calls on a stack that is not the thread's own,
// so the call to Java is made by a small helper thread; the game only posts the request and polls psp_window_osk_state.
namespace {
struct OskReq{ std::string title,initial; int cap=31; };
std::mutex osk_req_mutex; std::condition_variable osk_req_cv;
bool osk_req_pending=false, osk_worker_started=false; OskReq osk_req;
void osk_finish_default(const std::string& initial){
    { std::lock_guard<std::mutex> lock(osk_mutex); osk_text=initial; }
    osk_st.store(1,std::memory_order_release);   // no dialog possible: keep the current name instead of reporting "cancelled"
}
void osk_worker(){
    JNIEnv* env=nullptr;
    const bool attached=g_vm&&g_vm->AttachCurrentThread(&env,nullptr)==JNI_OK;
    for(;;){
        OskReq r;
        { std::unique_lock<std::mutex> lock(osk_req_mutex); osk_req_cv.wait(lock,[]{return osk_req_pending;}); r=osk_req; osk_req_pending=false; }
        bool shown=false;
        if(attached&&env&&g_main_cls){
            jmethodID m=env->GetStaticMethodID(g_main_cls,"showTextDialog","(Ljava/lang/String;Ljava/lang/String;I)V");
            if(m){
                jstring t=env->NewStringUTF(r.title.c_str()); jstring i=env->NewStringUTF(r.initial.c_str());
                env->CallStaticVoidMethod(g_main_cls,m,t,i,static_cast<jint>(r.cap));
                env->DeleteLocalRef(t); env->DeleteLocalRef(i);
                shown=!env->ExceptionCheck();
            }
            if(env->ExceptionCheck()) env->ExceptionClear();
        }
        if(!shown) osk_finish_default(r.initial);
    }
}
}
void psp_window_osk_open(const char* title,const char* initial,int cap){
    osk_st.store(0,std::memory_order_release);
    std::lock_guard<std::mutex> lock(osk_req_mutex);
    osk_req.title=title?title:""; osk_req.initial=initial?initial:""; osk_req.cap=cap>0?cap:31;
    osk_req_pending=true;
    if(!osk_worker_started){ osk_worker_started=true; std::thread(osk_worker).detach(); }
    osk_req_cv.notify_one();
}
void psp_window_text_capture(int){}
int psp_window_text_pop(){return 0;}
int psp_window_osk_state(char* out,int cap){
    if(out&&cap>0){ std::lock_guard<std::mutex> lock(osk_mutex); snprintf(out,static_cast<size_t>(cap),"%s",osk_text.c_str()); }
    return osk_st.load(std::memory_order_acquire);
}
bool psp_window_clock_requested(){return false;}
bool psp_window_rate_requested(){return false;}
bool psp_window_pos_requested(){return false;}
void psp_window_sleep(int ms){if(ms>0)std::this_thread::sleep_for(std::chrono::milliseconds(ms));}
void psp_window_bm_end(const char*){abierta=false;}
uint32_t psp_window_ram_mb(){struct sysinfo i{};return sysinfo(&i)==0?static_cast<uint32_t>((static_cast<uint64_t>(i.totalram)*i.mem_unit)>>20):0;}
unsigned psp_window_ms(){return static_cast<unsigned>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-clock_origin).count());}
double psp_window_clock(){return std::chrono::duration<double>(std::chrono::steady_clock::now()-clock_origin).count();}
