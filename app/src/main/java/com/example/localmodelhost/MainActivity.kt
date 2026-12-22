package com.example.localmodelhost

import android.app.Activity
import android.content.ComponentName
import android.content.Intent
import android.content.ServiceConnection
import android.net.Uri
import android.os.Bundle
import android.os.IBinder
import android.view.Gravity
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

class MainActivity : Activity() {

    private var modelService: ModelService.LocalBinder? = null
    private var isBound = false
    private var pendingModelUri: Uri? = null

    private lateinit var statusView: TextView
    private lateinit var promptInput: EditText
    private lateinit var outputView: TextView
    private lateinit var loadButton: Button
    private lateinit var generateButton: Button
    private lateinit var unloadButton: Button

    private val serviceConnection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName?, binder: IBinder?) {
            modelService = binder as? ModelService.LocalBinder

            if (modelService == null) {
                statusView.text = "Could not connect to model service"
                return
            }

            val pendingUri = pendingModelUri
            if (pendingUri != null) {
                pendingModelUri = null
                loadModel(pendingUri)
            } else if (statusView.text.toString() == "Starting…") {
                statusView.text = "Service connected. Choose a GGUF model."
            }
        }

        override fun onServiceDisconnected(name: ComponentName?) {
            modelService = null
            statusView.text = "Service disconnected"
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        statusView = TextView(this).apply {
            text = "Starting…"
        }

        loadButton = Button(this).apply {
            text = "Choose and load GGUF"
            setOnClickListener { chooseModelFile() }
        }

        promptInput = EditText(this).apply {
            hint = "Enter a raw prompt"
            minLines = 3
            gravity = Gravity.TOP
        }

        generateButton = Button(this).apply {
            text = "Generate"
            setOnClickListener { generate() }
        }

        unloadButton = Button(this).apply {
            text = "Unload model"
            setOnClickListener { unloadModel() }
        }

        outputView = TextView(this).apply {
            text = "Output appears here"
            setTextIsSelectable(true)
        }

        val content = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(24, 24, 24, 24)
            addView(statusView)
            addView(loadButton)
            addView(promptInput)
            addView(generateButton)
            addView(unloadButton)
            addView(outputView)
        }

        val scrollView = ScrollView(this).apply {
            addView(
                content,
                ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT
                )
            )
        }

        setContentView(scrollView)

        val intent = Intent(this, ModelService::class.java)
        isBound = bindService(intent, serviceConnection, BIND_AUTO_CREATE)

        if (!isBound) {
            statusView.text = "Could not bind to model service"
        }
    }

    override fun onDestroy() {
        if (isBound) {
            unbindService(serviceConnection)
            isBound = false
            modelService = null
        }

        super.onDestroy()
    }

    private fun chooseModelFile() {
        statusView.text = "Opening model picker…"

        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
        }

        try {
            startActivityForResult(intent, REQUEST_PICK_MODEL)
        } catch (error: Exception) {
            statusView.text = "Could not open picker: ${error.message}"
        }
    }

    @Deprecated("Uses the platform document picker result callback")
    override fun onActivityResult(
        requestCode: Int,
        resultCode: Int,
        data: Intent?
    ) {
        super.onActivityResult(requestCode, resultCode, data)

        if (requestCode != REQUEST_PICK_MODEL) return

        if (resultCode != RESULT_OK) {
            statusView.text = "Model selection cancelled"
            return
        }

        val uri = data?.data
        if (uri == null) {
            statusView.text = "Picker returned no file"
            return
        }

        statusView.text = "File selected; starting copy…"

        if (modelService == null) {
            pendingModelUri = uri
            statusView.text = "File selected; waiting for service…"
            return
        }

        loadModel(uri)
    }

    private fun loadModel(uri: Uri) {
        val service = modelService
        if (service == null) {
            pendingModelUri = uri
            statusView.text = "File selected; waiting for service…"
            return
        }

        setControlsEnabled(false)
        statusView.text = "Copying and loading model…"

        service.loadModel(uri) { result ->
            runOnUiThread {
                result.fold(
                    onSuccess = {
                        statusView.text = "Model loaded"
                        setControlsEnabled(true)
                    },
                    onFailure = { error ->
                        statusView.text = "Load failed: ${error.message ?: "Unknown error"}"
                        setControlsEnabled(true)
                    }
                )
            }
        }
    }

    private fun generate() {
        val service = modelService
        if (service == null) {
            statusView.text = "Service is not connected"
            return
        }

        val prompt = promptInput.text.toString()
        if (prompt.isBlank()) {
            statusView.text = "Enter a prompt first"
            return
        }

        setControlsEnabled(false)
        statusView.text = "Generating…"
        outputView.text = ""

        service.generate(prompt, 128) { result ->
            runOnUiThread {
                result.fold(
                    onSuccess = { text ->
                        outputView.text = text
                        statusView.text = "Generation complete"
                        setControlsEnabled(true)
                    },
                    onFailure = { error ->
                        statusView.text =
                            "Generation failed: ${error.message ?: "Unknown error"}"
                        setControlsEnabled(true)
                    }
                )
            }
        }
    }

    private fun unloadModel() {
        val service = modelService
        if (service == null) {
            statusView.text = "Service is not connected"
            return
        }

        setControlsEnabled(false)
        statusView.text = "Unloading model…"

        service.unload { result ->
            runOnUiThread {
                result.fold(
                    onSuccess = {
                        statusView.text = "Model unloaded"
                        setControlsEnabled(true)
                    },
                    onFailure = { error ->
                        statusView.text =
                            "Unload failed: ${error.message ?: "Unknown error"}"
                        setControlsEnabled(true)
                    }
                )
            }
        }
    }

    private fun setControlsEnabled(enabled: Boolean) {
        loadButton.isEnabled = enabled
        generateButton.isEnabled = enabled
        unloadButton.isEnabled = enabled
    }

    companion object {
        private const val REQUEST_PICK_MODEL = 1001
    }
}
