package com.example.localmodelhost

import android.content.ContentResolver
import android.net.Uri
import java.io.File
import java.io.FileOutputStream
import java.io.IOException

internal class ModelFileManager(
    private val contentResolver: ContentResolver,
    private val filesDir: File
) {
    private val modelDirectory = File(filesDir, "models")
    private val modelFile = File(modelDirectory, "model.gguf")
    private val temporaryFile = File(modelDirectory, "model.gguf.part")

    /**
     * Copies the selected GGUF into private app storage.
     *
     * Run this on an IO/background thread. Returns the private file's path.
     */
    fun copyToPrivateStorage(sourceUri: Uri): String {
        if (!modelDirectory.exists() && !modelDirectory.mkdirs()) {
            throw IOException("Could not create the private model directory")
        }

        val input = contentResolver.openInputStream(sourceUri)
            ?: throw IOException("Could not open the selected model")

        try {
            input.use { source ->
                FileOutputStream(temporaryFile).use { destination ->
                    source.copyTo(destination, bufferSize = 1024 * 1024)
                    destination.fd.sync()
                }
            }

            // Replace the old model only after the new copy completed.
            if (modelFile.exists() && !modelFile.delete()) {
                throw IOException("Could not replace the previous model")
            }

            if (!temporaryFile.renameTo(modelFile)) {
                throw IOException("Could not finalize the model copy")
            }

            return modelFile.absolutePath
        } catch (exception: Exception) {
            temporaryFile.delete()
            throw exception
        }
    }

    fun getPrivateModelPath(): String? =
        modelFile.takeIf { it.isFile && it.length() > 0L }?.absolutePath
}
