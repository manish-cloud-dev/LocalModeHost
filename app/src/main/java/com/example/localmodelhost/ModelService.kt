package com.example.localmodelhost

import android.app.Service
import android.content.Intent
import android.net.Uri
import android.os.Binder
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import java.io.File
import java.util.concurrent.Executors

internal class ModelService : Service() {

    private val worker = Executors.newSingleThreadExecutor()
    private val mainHandler = Handler(Looper.getMainLooper())
    private lateinit var modelManager: ModelManager

    inner class LocalBinder : Binder() {
        fun loadModel(
            uri: Uri,
            callback: (Result<String>) -> Unit
        ) {
            worker.execute {
                val result = runCatching {
                    modelManager.copyAndLoad(uri)
                }
                mainHandler.post { callback(result) }
            }
        }

        fun generate(
            prompt: String,
            maxTokens: Int,
            callback: (Result<String>) -> Unit
        ) {
            worker.execute {
                val result = runCatching {
                    NativeBridge.nativeGenerate(prompt, maxTokens)
                        ?: error("Generation failed: no model loaded or native error")
                }
                mainHandler.post { callback(result) }
            }
        }

        fun unload(callback: (Result<Unit>) -> Unit) {
            worker.execute {
                val result = runCatching {
                    modelManager.unload()
                }
                mainHandler.post { callback(result) }
            }
        }
    }

    private val binder = LocalBinder()

    override fun onCreate() {
        super.onCreate()

        modelManager = ModelManager(
            contentResolver = contentResolver,
            filesDir = File(filesDir, "")
        )

        // Auto-load the previously copied GGUF when the service starts.
        worker.execute {
            runCatching { modelManager.loadExistingModel() }
        }
    }

    override fun onBind(intent: Intent?): IBinder = binder

    override fun onDestroy() {
        worker.execute {
            runCatching { modelManager.unload() }
        }
        worker.shutdown()
        super.onDestroy()
    }
}
