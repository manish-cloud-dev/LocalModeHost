#include <jni.h>
#include <android/log.h>

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "llama.h"

#define LOG_TAG "LocalModelHost"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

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

// llama_token_to_piece returns UTF-8. Convert it to UTF-16 for JNI NewString().
jstring new_java_string_from_utf8(JNIEnv * env, const std::string & input) {
    std::vector<jchar> utf16;
    utf16.reserve(input.size());

    for (size_t i = 0; i < input.size();) {
        const auto b0 = static_cast<unsigned char>(input[i]);
        uint32_t codepoint = 0;
        size_t count = 0;

        if (b0 <= 0x7F) {
            codepoint = b0;
            count = 1;
        } else if ((b0 & 0xE0) == 0xC0 && i + 1 < input.size()) {
            codepoint = ((b0 & 0x1F) << 6) |
                (static_cast<unsigned char>(input[i + 1]) & 0x3F);
            count = 2;
        } else if ((b0 & 0xF0) == 0xE0 && i + 2 < input.size()) {
            codepoint = ((b0 & 0x0F) << 12) |
                ((static_cast<unsigned char>(input[i + 1]) & 0x3F) << 6) |
                (static_cast<unsigned char>(input[i + 2]) & 0x3F);
            count = 3;
        } else if ((b0 & 0xF8) == 0xF0 && i + 3 < input.size()) {
            codepoint = ((b0 & 0x07) << 18) |
                ((static_cast<unsigned char>(input[i + 1]) & 0x3F) << 12) |
                ((static_cast<unsigned char>(input[i + 2]) & 0x3F) << 6) |
                (static_cast<unsigned char>(input[i + 3]) & 0x3F);
            count = 4;
        } else {
            // Skip an invalid or incomplete UTF-8 byte.
            ++i;
            continue;
        }

        i += count;

        if (codepoint <= 0xFFFF) {
            utf16.push_back(static_cast<jchar>(codepoint));
        } else if (codepoint <= 0x10FFFF) {
            codepoint -= 0x10000;
            utf16.push_back(static_cast<jchar>(0xD800 + (codepoint >> 10)));
            utf16.push_back(static_cast<jchar>(0xDC00 + (codepoint & 0x3FF)));
        }
    }

    return env->NewString(
        utf16.empty() ? nullptr : utf16.data(),
        static_cast<jsize>(utf16.size())
    );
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

    LOGI("Loading model");
    g_model = llama_model_load_from_file(path.c_str(), model_params);
    if (g_model == nullptr) {
        LOGE("Model load failed");
        return JNI_FALSE;
    }

    llama_context_params context_params = llama_context_default_params();
    context_params.n_ctx = 2048;
    context_params.n_batch = 512;

    g_context = llama_init_from_model(g_model, context_params);
    if (g_context == nullptr) {
        LOGE("Context initialization failed");
        llama_model_free(g_model);
        g_model = nullptr;
        return JNI_FALSE;
    }

    LOGI("Model loaded");
    return JNI_TRUE;
}

void native_unload_model(JNIEnv *, jobject) {
    std::lock_guard<std::mutex> lock(g_model_mutex);
    unload_model_locked();
    LOGI("Model unloaded");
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
        LOGE("Generate requested without a loaded model");
        return nullptr;
    }

    const int32_t limit =
        std::clamp(static_cast<int32_t>(max_tokens), 1, 256);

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

    if (token_count <= 0 || token_count > 512 ||
        token_count + limit > 2048) {
        LOGE("Invalid prompt token count: %d", token_count);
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

    if (actual_count <= 0 || actual_count > token_count) {
        LOGE("Prompt tokenization failed: %d", actual_count);
        return nullptr;
    }

    llama_batch_ext * batch = llama_batch_ext_init(g_context);
    if (batch == nullptr) {
        LOGE("Batch initialization failed");
        return nullptr;
    }

    std::string output;
    llama_sampler * sampler = nullptr;

    for (int32_t i = 0; i < actual_count; ++i) {
        const int32_t batch_index =
            llama_batch_ext_add_token(batch, 0, prompt_tokens[i]);

        if (batch_index < 0) {
            LOGE("Could not add prompt token %d to batch", i);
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
        LOGE("Prompt decode failed");
        llama_batch_ext_free(batch);
        return nullptr;
    }

    sampler = llama_sampler_chain_init(llama_sampler_chain_default_params());
    if (sampler == nullptr) {
        LOGE("Sampler initialization failed");
        llama_batch_ext_free(batch);
        return nullptr;
    }

    llama_sampler_chain_add(sampler, llama_sampler_init_greedy());

    LOGI("Generation started: prompt_tokens=%d max_tokens=%d",
         actual_count, limit);

    for (int32_t i = 0; i < limit; ++i) {
        const llama_token token = llama_sampler_sample(sampler, g_context, -1);
        LOGI("Sampled token %d, id=%d", i, static_cast<int>(token));

        if (llama_vocab_is_eog(vocab, token)) {
            LOGI("End-of-generation token");
            break;
        }

        std::vector<char> piece(256);
        int32_t piece_size = llama_token_to_piece(
            vocab,
            token,
            piece.data(),
            static_cast<int32_t>(piece.size()),
            0,
            true
        );

        if (piece_size < 0) {
            piece.resize(static_cast<size_t>(-piece_size));
            piece_size = llama_token_to_piece(
                vocab,
                token,
                piece.data(),
                static_cast<int32_t>(piece.size()),
                0,
                true
            );
        }

        if (piece_size > 0) {
            output.append(piece.data(), static_cast<size_t>(piece_size));
        }

        // Decode this token so the next iteration has logits for the next token.
        if (i + 1 < limit) {
            llama_batch_ext_clear(batch);

            const int32_t batch_index =
                llama_batch_ext_add_token(batch, 0, token);

            if (batch_index < 0) {
                LOGE("Could not add generated token to batch");
                break;
            }

            const llama_pos position = actual_count + i;
            llama_batch_ext_set_pos(batch, batch_index, &position);
            llama_batch_ext_set_output_logits(batch, batch_index, true);

            if (llama_process(g_context, LLAMA_PROCESS_TYPE_DECODE, batch) != 0) {
                LOGE("Generated-token decode failed at iteration %d", i);
                break;
            }
        }
    }

    llama_sampler_free(sampler);
    llama_batch_ext_free(batch);

    LOGI("Generation finished: output_bytes=%zu", output.size());
    return new_java_string_from_utf8(env, output);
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
