package com.example.localmodelhost

internal object NativeBridge {
    init {
        System.loadLibrary("native_bridge")
    }

    external fun nativeLoadModel(modelPath: String): Boolean

    external fun nativeUnloadModel()

    /**
     * Runs one raw prompt and returns generated text.
     * Call from a background thread.
     */
    external fun nativeGenerate(prompt: String, maxTokens: Int): String?
}
