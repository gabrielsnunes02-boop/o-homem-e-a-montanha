package com.gabrielnunes.vocal

import android.Manifest
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Bundle
import android.provider.Settings
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.OnBackPressedCallback
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.SystemBarStyle
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import vocal.App
import vocal.AppVocal
import vocal.Perfis
import java.io.File
import java.time.LocalDate

class MainActivity : ComponentActivity() {
    private lateinit var motor: MotorAndroid
    private lateinit var app: App
    private val pedir = registerForActivityResult(ActivityResultContracts.RequestPermission()) { ok ->
        if (ok) motor.permitido()
        else {
            motor.negado()
            // "Não perguntar de novo": só os ajustes do sistema resolvem.
            if (!shouldShowRequestPermissionRationale(Manifest.permission.RECORD_AUDIO))
                startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", packageName, null)))
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val claro = SystemBarStyle.light(android.graphics.Color.TRANSPARENT, android.graphics.Color.TRANSPARENT)
        enableEdgeToEdge(claro, claro)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        motor = MotorAndroid(this) { pedir.launch(Manifest.permission.RECORD_AUDIO) }
        app = App(motor, Perfis(File(filesDir, "perfis")), { LocalDate.now().toEpochDay() })
        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() { if (!app.voltar()) finish() }
        })
        val fonte = FontFamily(Font(R.font.plex_regular), Font(R.font.plex_semibold, FontWeight.SemiBold))
        setContent { AppVocal(app, fonte) }
    }

    override fun onStart() { super.onStart(); motor.ligar() }

    /** Fora da tela o app não toca nem escuta. */
    override fun onStop() {
        super.onStop()
        app.sair()
        motor.desligar()
    }
}

fun MainActivity.temMicrofone() = checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED
