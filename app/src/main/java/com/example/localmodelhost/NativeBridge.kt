package com.example.localmodelhost

internal object NativeBridge {
    init {
        System.loadLibrary("native_bridge")
    }

    external fun nativeLoadModel(modelPath: String): Boolean

    external fun nativeUnloadModel()
}
