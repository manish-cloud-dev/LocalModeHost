package com.example.localmodelhost

import android.app.Activity
import android.content.ComponentName
import android.content.Intent
import android.content.ServiceConnection
import android.net.Uri
import android.os.Bundle
import android.os.IBinder
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

internal class MainActivity : Activity() {

    private var modelService: ModelService.LocalBinder? = null
    private var isBound = false

    private lateinit var statusView: TextView
    private lateinit var promptInput: EditText
    private lateinit var outputView: TextView
    private lateinit var loadButton: Button
    private lateinit var generateButton: Button
    private lateinit var unloadButton: Button

    private val serviceConnection = object : ServiceConnection {
        override fun onServiceConnected(name: ComponentName?, service: IBinder?) {
            modelService = service as? ModelService.LocalBinder
            statusView.text = "Service connected"
        }

        override fun onServiceDisconnected(name: ComponentName?) {
            modelService = null
            statusView.text = "Service disconnected"
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        statusView = TextView(this).apply {
            text = "Connecting to model service…"
        }

        loadButton = Button(this).apply {
            text = "Choose and load GGUF"
            setOnClickListener { chooseModelFile() }
        }

        promptInput = EditText(this).apply {
            hint = "Enter a raw prompt"
            minLines = 3
            gravity = android.view.Gravity.TOP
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
    }

    override fun onStart() {
        super.onStart()
        val intent = Intent(this, ModelService::class.java)
        isBound = bindService(intent, serviceConnection, BIND_AUTO_CREATE)
    }

    override fun onStop() {
        if (isBound) {
            unbindService(serviceConnection)
            isBound = false
            modelService = null
        }
        super.onStop()
    }

    private fun chooseModelFile() {
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
        }
        startActivityForResult(intent, REQUEST_PICK_MODEL)
    }

    @Deprecated("Uses the platform document picker result callback")
    override fun onActivityResult(
        requestCode: Int,
        resultCode: Int,
        data: Intent?
    ) {
        super.onActivityResult(requestCode, resultCode, data)

        if (requestCode != REQUEST_PICK_MODEL || resultCode != RESULT_OK) return
        val uri: Uri = data?.data ?: return
        val service = modelService ?: run {
            statusView.text = "Service is not connected"
            return
        }

        setControlsEnabled(false)
        statusView.text = "Copying and loading model…"

        service.loadModel(uri) { result ->
            result.fold(
                onSuccess = {
                    statusView.text = "Model loaded"
                    setControlsEnabled(true)
                },
                onFailure = { error ->
                    statusView.text = "Load failed: ${error.message}"
                    setControlsEnabled(true)
                }
            )
        }
    }

    private fun generate() {
        val service = modelService ?: run {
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
            result.fold(
                onSuccess = { text ->
                    outputView.text = text
                    statusView.text = "Generation complete"
                    setControlsEnabled(true)
                },
                onFailure = { error ->
                    statusView.text = "Generation failed: ${error.message}"
                    setControlsEnabled(true)
                }
            )
        }
    }

    private fun unloadModel() {
        val service = modelService ?: return

        setControlsEnabled(false)
        statusView.text = "Unloading model…"

        service.unload { result ->
            result.fold(
                onSuccess = {
                    statusView.text = "Model unloaded"
                    setControlsEnabled(true)
                },
                onFailure = { error ->
                    statusView.text = "Unload failed: ${error.message}"
                    setControlsEnabled(true)
                }
            )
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
