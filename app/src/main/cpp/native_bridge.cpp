#include <jni.h>
#include <mutex>
#include <string>

#include "llama.h"

namespace {

std::mutex g_model_mutex;
llama_model * g_model = nullptr;
llama_context * g_context = nullptr;
bool g_backend_initialized = false;

void unload_model_locked() {
    if (g_context != nullptr) {
        llama_free(g_context);
        g_context = nullptr;
    }

    if (g_model != nullptr) {
        llama_model_free(g_model);
        g_model = nullptr;
    }
}

jboolean native_load_model(JNIEnv * env, jclass, jstring model_path) {
    if (model_path == nullptr) {
        return JNI_FALSE;
    }

    const char * path_chars = env->GetStringUTFChars(model_path, nullptr);
    if (path_chars == nullptr) {
        return JNI_FALSE;
    }

    const std::string model_path_string(path_chars);
    env->ReleaseStringUTFChars(model_path, path_chars);

    std::lock_guard<std::mutex> lock(g_model_mutex);

    // Replace an already-loaded model.
    unload_model_locked();

    if (!g_backend_initialized) {
        llama_backend_init();
        g_backend_initialized = true;
    }

    llama_model_params model_params = llama_model_default_params();

    // Do not use mmap; load model data through regular file reads.
    model_params.load_mode = LLAMA_LOAD_MODE_NONE;

    g_model = llama_model_load_from_file(
        model_path_string.c_str(),
        model_params
    );

    if (g_model == nullptr) {
        return JNI_FALSE;
    }

    llama_context_params context_params = llama_context_default_params();
    context_params.n_ctx = 2048;
    context_params.n_batch = 128;

    g_context = llama_init_from_model(g_model, context_params);
    if (g_context == nullptr) {
        llama_model_free(g_model);
        g_model = nullptr;
        return JNI_FALSE;
    }

    return JNI_TRUE;
}

void native_unload_model(JNIEnv *, jclass) {
    std::lock_guard<std::mutex> lock(g_model_mutex);
    unload_model_locked();
}

JNINativeMethod g_methods[] = {
    {
        const_cast<char *>("nativeLoadModel"),
        const_cast<char *>("(Ljava/lang/String;)Z"),
        reinterpret_cast<void *>(native_load_model)
    },
    {
        const_cast<char *>("nativeUnloadModel"),
        const_cast<char *>("()V"),
        reinterpret_cast<void *>(native_unload_model)
    }
};

} // namespace

JNIEXPORT jint JNI_OnLoad(JavaVM * vm, void *) {
    JNIEnv * env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) != JNI_OK) {
        return JNI_ERR;
    }

    jclass bridge_class = env->FindClass(
        "com/example/localmodelhost/NativeBridge"
    );
    if (bridge_class == nullptr) {
        return JNI_ERR;
    }

    const jint method_count =
        static_cast<jint>(sizeof(g_methods) / sizeof(g_methods[0]));

    if (env->RegisterNatives(bridge_class, g_methods, method_count) != JNI_OK) {
        return JNI_ERR;
    }

    return JNI_VERSION_1_6;
}
