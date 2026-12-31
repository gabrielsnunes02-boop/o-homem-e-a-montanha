package com.gabrielnunes.vocal

import android.annotation.SuppressLint
import android.media.AudioAttributes
import android.media.AudioDeviceInfo
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioRecord
import android.media.AudioTimestamp
import android.media.AudioTrack
import android.media.MediaRecorder
import android.os.Process
import vocal.Detector
import vocal.Evento
import vocal.Leitura
import vocal.Piano
import vocal.Som
import kotlin.concurrent.thread

/** Alto-falante e microfone, os dois no mesmo relógio (System.nanoTime). */
class MotorAndroid(private val tela: MainActivity, private val pedirPermissao: () -> Unit) : Som {
    private val audio = tela.getSystemService(AudioManager::class.java)
    private val piano = Piano(TAXA) { tela.assets.open(it).use { f -> f.readBytes() } }
    private val fila = ArrayList<Leitura>()
    @Volatile private var ligado = false
    @Volatile private var querMic = false
    @Volatile private var geracao = 0            // cada pedido de microfone encerra a thread anterior
    private var saida: Thread? = null
    private var pedindo = false
    @Volatile private var falhaSom: String? = null
    @Volatile private var falhaMic: String? = null
    private var foneAte = 0L
    private var temFone = false

    override fun agora() = System.nanoTime() / 1e9
    override fun tocar(e: List<Evento>) = piano.tocar(e)
    override fun parar() = piano.parar()
    override fun leituras(): List<Leitura> = synchronized(fila) { ArrayList(fila).also { fila.clear() } }
    override val problema get() = falhaMic ?: falhaSom

    /** Consultado a cada quadro; pergunta ao sistema uma vez por segundo. */
    override val fone: Boolean get() {
        val t = System.nanoTime()
        if (t > foneAte) {
            foneAte = t + 1_000_000_000
            temFone = audio.getDevices(AudioManager.GET_DEVICES_OUTPUTS).any {
                it.type in intArrayOf(AudioDeviceInfo.TYPE_WIRED_HEADPHONES, AudioDeviceInfo.TYPE_WIRED_HEADSET, AudioDeviceInfo.TYPE_USB_HEADSET,
                    AudioDeviceInfo.TYPE_BLUETOOTH_A2DP, 26 /* TYPE_BLE_HEADSET */)
            }
        }
        return temFone
    }

    fun ligar() {
        if (ligado) return
        ligado = true
        saida = thread(name = "piano") { tocarSempre() }
        if (querMic) abrirMic()
    }
    fun desligar() {
        ligado = false
        geracao++
        saida?.join(500)
    }

    // ---- Permissão ----
    override fun microfone(ligar: Boolean) {
        if (ligar == querMic && (!ligar || falhaMic == null)) return
        querMic = ligar
        if (!ligar) { geracao++; falhaMic = null; synchronized(fila) { fila.clear() }; return }
        if (tela.temMicrofone()) abrirMic()
        else if (!pedindo) { pedindo = true; pedirPermissao() }
    }
    fun permitido() { pedindo = false; falhaMic = null; if (querMic && ligado) abrirMic() }
    fun negado() { pedindo = false; falhaMic = "Sem permissão para o microfone. Libere em Permissões para o app ouvir você." }

    // ---- Alto-falante ----
    private fun tocarSempre() {
        Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)
        val bloco = TAXA / 100
        val minimo = AudioTrack.getMinBufferSize(TAXA, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT)
        val faixa = try {
            AudioTrack.Builder()
                .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setAudioFormat(AudioFormat.Builder().setSampleRate(TAXA).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
                .setBufferSizeInBytes(maxOf(minimo, bloco * 2 * 4))
                .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
                .build().also { it.play() }
        } catch (e: Exception) { falhaSom = "Não consegui abrir o som do celular."; return }
        falhaSom = null
        val f = FloatArray(bloco)
        val s = ShortArray(bloco)
        val ts = AudioTimestamp()
        var escritos = 0L
        // Instante em que a amostra 0 foi (ou seria) ouvida.
        var zero = agora() + faixa.bufferSizeInFrames.toDouble() / TAXA
        try {
            while (ligado) {
                if (escritos % (bloco * 50L) == 0L && faixa.getTimestamp(ts) && ts.framePosition > 0) zero = ts.nanoTime / 1e9 - ts.framePosition.toDouble() / TAXA
                piano.misturar(f, bloco, zero + escritos.toDouble() / TAXA, escritos)
                for (i in 0 until bloco) s[i] = (f[i] * 32767).toInt().toShort()
                if (faixa.write(s, 0, bloco) < 0) { falhaSom = "O som do celular foi interrompido. Feche e abra o app."; break }
                escritos += bloco
            }
        } finally {
            piano.parar()
            faixa.release()
        }
    }

    // ---- Microfone ----
    private fun abrirMic() {
        val minha = ++geracao
        thread(name = "microfone") { ouvirSempre(minha) }
    }

    @SuppressLint("MissingPermission")  // só chega aqui com a permissão concedida
    private fun ouvirSempre(minha: Int) {
        Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)
        val bloco = TAXA / 100
        val minimo = AudioRecord.getMinBufferSize(TAXA, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT)
        // Sem os filtros de chamada (redução de ruído, ganho automático), que cortam notas sustentadas.
        val cru = audio.getProperty(AudioManager.PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED) == "true"
        var mic: AudioRecord? = null
        for (fonte in listOfNotNull(if (cru) MediaRecorder.AudioSource.UNPROCESSED else null, MediaRecorder.AudioSource.VOICE_RECOGNITION, MediaRecorder.AudioSource.MIC)) {
            val m = try { AudioRecord(fonte, TAXA, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, maxOf(minimo * 2, bloco * 2 * 20)) } catch (e: Exception) { continue }
            if (m.state == AudioRecord.STATE_INITIALIZED) {
                try { m.startRecording() } catch (e: IllegalStateException) { }
                if (m.recordingState == AudioRecord.RECORDSTATE_RECORDING) { mic = m; break }
            }
            m.release()
        }
        if (mic == null) {
            if (minha == geracao) falhaMic = "O microfone não abriu. Feche outros apps que gravam som e tente de novo."
            return
        }
        if (minha == geracao) falhaMic = null
        val detector = Detector(TAXA)
        val s = ShortArray(bloco)
        val f = FloatArray(bloco)
        val ts = AudioTimestamp()
        var lidos = 0L
        try {
            while (minha == geracao) {
                val n = mic.read(s, 0, bloco)
                if (n < 0) { if (minha == geracao) falhaMic = "O microfone parou. Toque em Parar e comece de novo."; break }
                lidos += n
                val fim = if (mic.getTimestamp(ts, AudioTimestamp.TIMEBASE_MONOTONIC) == AudioRecord.SUCCESS && ts.framePosition > 0)
                    ts.nanoTime / 1e9 + (lidos - ts.framePosition).toDouble() / TAXA else agora()
                for (i in 0 until n) f[i] = s[i] / 32768f
                detector.ouvir(f, n, fim) { l -> if (minha == geracao) synchronized(fila) { fila.add(l) } }
            }
        } finally {
            mic.release()
        }
    }

    private companion object { const val TAXA = 48000 }
}
