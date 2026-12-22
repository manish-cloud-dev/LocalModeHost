package com.example.localmodelhost

import android.content.ContentResolver
import android.net.Uri
import java.io.File
import java.io.IOException

internal class ModelManager(
    contentResolver: ContentResolver,
    filesDir: File
) {
    private val fileManager = ModelFileManager(contentResolver, filesDir)

    /**
     * Copies the selected model to private storage, then loads it natively.
     * Call from a background thread.
     */
    fun copyAndLoad(sourceUri: Uri): String {
        val path = fileManager.copyToPrivateStorage(sourceUri)

        if (!NativeBridge.nativeLoadModel(path)) {
            throw IOException("llama.cpp could not load the model")
        }

        return path
    }

    /**
     * Loads the previously copied model, if present.
     * Call from a background thread.
     */
    fun loadExistingModel(): Boolean {
        val path = fileManager.getPrivateModelPath() ?: return false
        return NativeBridge.nativeLoadModel(path)
    }

    /**
     * Unloads the in-memory model. The copied GGUF remains in private storage.
     * Call from a background thread.
     */
    fun unload() {
        NativeBridge.nativeUnloadModel()
    }

    fun hasPrivateModel(): Boolean =
        fileManager.getPrivateModelPath() != null
}
