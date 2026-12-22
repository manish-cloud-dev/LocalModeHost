#include <jni.h>
#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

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

jboolean native_load_model(JNIEnv * env, jobject, jstring model_path) {
    if (model_path == nullptr) {
        return JNI_FALSE;
    }

    const char * path_chars = env->GetStringUTFChars(model_path, nullptr);
    if (path_chars == nullptr) {
        return JNI_FALSE;
    }

    const std::string path(path_chars);
    env->ReleaseStringUTFChars(model_path, path_chars);

    std::lock_guard<std::mutex> lock(g_model_mutex);
    unload_model_locked();

    if (!g_backend_initialized) {
        llama_backend_init();
        g_backend_initialized = true;
    }

    llama_model_params model_params = llama_model_default_params();
    model_params.load_mode = LLAMA_LOAD_MODE_AUTO;

    g_model = llama_model_load_from_file(path.c_str(), model_params);
    if (g_model == nullptr) {
        return JNI_FALSE;
    }

    llama_context_params context_params = llama_context_default_params();
    context_params.n_ctx = 2048;
    context_params.n_batch = 512;

    g_context = llama_init_from_model(g_model, context_params);
    if (g_context == nullptr) {
        llama_model_free(g_model);
        g_model = nullptr;
        return JNI_FALSE;
    }

    return JNI_TRUE;
}

void native_unload_model(JNIEnv *, jobject) {
    std::lock_guard<std::mutex> lock(g_model_mutex);
    unload_model_locked();
}

jstring native_generate(
    JNIEnv * env,
    jobject,
    jstring prompt,
    jint max_tokens
) {
    if (prompt == nullptr) {
        return nullptr;
    }

    const char * prompt_chars = env->GetStringUTFChars(prompt, nullptr);
    if (prompt_chars == nullptr) {
        return nullptr;
    }

    const std::string prompt_text(prompt_chars);
    env->ReleaseStringUTFChars(prompt, prompt_chars);

    std::lock_guard<std::mutex> lock(g_model_mutex);

    if (g_model == nullptr || g_context == nullptr) {
        return nullptr;
    }

    const int32_t limit = std::clamp(static_cast<int32_t>(max_tokens), 1, 256);
    const llama_vocab * vocab = llama_model_get_vocab(g_model);

    llama_memory_clear(llama_get_memory(g_context), true);

    const int32_t token_count = -llama_tokenize(
        vocab,
        prompt_text.c_str(),
        static_cast<int32_t>(prompt_text.size()),
        nullptr,
        0,
        true,
        true
    );

    if (token_count <= 0 || token_count > 512 || token_count + limit > 2048) {
        return nullptr;
    }

    std::vector<llama_token> prompt_tokens(token_count);
    const int32_t actual_count = llama_tokenize(
        vocab,
        prompt_text.c_str(),
        static_cast<int32_t>(prompt_text.size()),
        prompt_tokens.data(),
        token_count,
        true,
        true
    );

    if (actual_count < 0) {
        return nullptr;
    }

    llama_batch_ext * batch = llama_batch_ext_init(g_context);
    if (batch == nullptr) {
        return nullptr;
    }

    std::string output;
    llama_sampler * sampler = nullptr;

    for (int32_t i = 0; i < actual_count; ++i) {
        const int32_t batch_index =
            llama_batch_ext_add_token(batch, 0, prompt_tokens[i]);

        if (batch_index < 0) {
            llama_batch_ext_free(batch);
            return nullptr;
        }

        const llama_pos position = i;
        llama_batch_ext_set_pos(batch, batch_index, &position);

        if (i == actual_count - 1) {
            llama_batch_ext_set_output_logits(batch, batch_index, true);
        }
    }

    if (llama_process(g_context, LLAMA_PROCESS_TYPE_DECODE, batch) != 0) {
        llama_batch_ext_free(batch);
        return nullptr;
    }

    sampler = llama_sampler_chain_init(llama_sampler_chain_default_params());
    if (sampler == nullptr) {
        llama_batch_ext_free(batch);
        return nullptr;
    }
    llama_sampler_chain_add(sampler, llama_sampler_init_greedy());

    for (int32_t i = 0; i < limit; ++i) {
        const llama_token token = llama_sampler_sample(sampler, g_context, -1);

        if (llama_vocab_is_eog(vocab, token)) {
            break;
        }

        std::vector<char> piece(256);
        int32_t piece_size = llama_token_to_piece(
            vocab, token, piece.data(), static_cast<int32_t>(piece.size()), 0, true
        );

        if (piece_size < 0) {
            piece.resize(static_cast<size_t>(-piece_size));
            piece_size = llama_token_to_piece(
                vocab, token, piece.data(),
                static_cast<int32_t>(piece.size()), 0, true
            );
        }

        if (piece_size > 0) {
            output.append(piece.data(), static_cast<size_t>(piece_size));
        }

        if (i + 1 < limit) {
            llama_batch_ext_clear(batch);
            const int32_t batch_index =
                llama_batch_ext_add_token(batch, 0, token);

            if (batch_index < 0) {
                break;
            }

            const llama_pos position = actual_count + i;
            llama_batch_ext_set_pos(batch, batch_index, &position);
            llama_batch_ext_set_output_logits(batch, batch_index, true);

            if (llama_process(g_context, LLAMA_PROCESS_TYPE_DECODE, batch) != 0) {
                break;
            }
        }
    }

    llama_sampler_free(sampler);
    llama_batch_ext_free(batch);

    return env->NewStringUTF(output.c_str());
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
    },
    {
        const_cast<char *>("nativeGenerate"),
        const_cast<char *>("(Ljava/lang/String;I)Ljava/lang/String;"),
        reinterpret_cast<void *>(native_generate)
    }
};

} // namespace

JNIEXPORT jint JNI_OnLoad(JavaVM * vm, void *) {
    JNIEnv * env = nullptr;

    if (vm->GetEnv(
            reinterpret_cast<void **>(&env),
            JNI_VERSION_1_6
        ) != JNI_OK) {
        return JNI_ERR;
    }

    jclass bridge_class =
        env->FindClass("com/example/localmodelhost/NativeBridge");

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
