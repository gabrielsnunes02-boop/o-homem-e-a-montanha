package vocal

import androidx.compose.ui.ImageComposeScene
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.platform.Font
import androidx.compose.ui.unit.Density
import org.jetbrains.skia.EncodedImageFormat
import java.io.File
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.pow
import kotlin.math.sin
import kotlin.random.Random

@Volatile private var falhas = 0
@Synchronized private fun confira(ok: Boolean, oque: String) { if (!ok) { println("FALHOU: $oque"); falhas++ } }

/** Voz sintética: harmônicos com formantes de "a", vibrato e sopro. midi NaN = silêncio; -1 = "sss". */
private class Garganta(val taxa: Int, val sopro: Float = 0.004f) {
    private var fase = 0.0
    private var t = 0.0
    private var vol = 0f
    private var ultimo = 60f
    private val r = Random(3)
    fun gerar(midi: Float, saida: FloatArray) {
        for (i in saida.indices) {
            val canta = !midi.isNaN() && midi >= 0
            if (canta) ultimo = midi
            vol += ((if (canta) 1f else 0f) - vol) * 0.002f
            t += 1.0 / taxa
            val hz = 440 * 2.0.pow((ultimo + 0.25 * sin(2 * PI * 5.5 * t) - 69) / 12)
            fase += hz / taxa
            var y = 0.0
            if (vol > 1e-3) for (k in 1..12) {
                val f = k * hz
                if (f > 5000) break
                y += (0.15 + 1.6 * exp(-((f - 750) / 130).pow(2)) + 1.1 * exp(-((f - 1200) / 160).pow(2))) / k.toDouble().pow(1.2) * sin(2 * PI * k * fase + k)
            }
            saida[i] = (0.12 * vol * y).toFloat() + (r.nextFloat() - 0.5f) * 2 * (if (midi == -1f) 0.08f else sopro)
        }
    }
}

private class SomFalso(override val fone: Boolean, ler: (String) -> ByteArray) : Som {
    val taxa = 48000
    var t = 100.0
    val piano = Piano(taxa, ler)
    val g = Garganta(taxa)
    val det = Detector(taxa)
    val fila = ArrayList<Leitura>()
    var mic = false
    var cantar: () -> Float = { Float.NaN }
    var tocados = 0
    private var quadro = 0L
    private val a = FloatArray(taxa / 50)
    private val b = FloatArray(taxa / 50)
    override fun agora() = t
    override fun tocar(e: List<Evento>) { tocados += e.size; piano.tocar(e) }
    override fun parar() = piano.parar()
    override fun microfone(ligar: Boolean) { mic = ligar }
    override fun leituras() = ArrayList(fila).also { fila.clear() }
    override val problema: String? = null
    fun passo() {
        g.gerar(cantar(), a)
        piano.misturar(b, b.size, t, quadro)
        if (!fone) for (i in a.indices) a[i] += b[i] * 0.5f  // alto-falante do celular ao lado do microfone
        quadro += a.size
        t += a.size.toDouble() / taxa
        if (mic) det.ouvir(a, a.size, t) { fila.add(it) }
    }
}

private const val DIA = 20000L

fun main(args: Array<String>) {
    val saida = File(args.getOrElse(0) { "/tmp/vocal-telas" }).apply { mkdirs() }
    val ler = { n: String -> File("app/src/main/assets/$n").readBytes() }
    val fontes = FontFamily(Font(File("app/src/main/res/font/plex_regular.ttf")), Font(File("app/src/main/res/font/plex_semibold.ttf"), FontWeight.SemiBold))

    // --- Detector ---
    for (sopro in listOf(0.004f, 0.03f)) for (m in (if (sopro > 0.01f) 45 else 40)..81) {
        val g = Garganta(48000, sopro); val d = Detector(48000); val b = FloatArray(960); val v = ArrayList<Leitura>()
        for (k in 0 until 50) { g.gerar(m.toFloat(), b); d.ouvir(b, b.size, (k + 1) * 0.02) { v.add(it) } }
        val firmes = v.filter { it.tempo > 0.3 }
        val maus = firmes.count { !it.temNota || abs(it.midi - m) > 0.45 }
        confira(maus * 100 <= firmes.size * 6, "detector na nota $m com sopro $sopro: $maus de ${firmes.size} ruins")
    }
    run {
        val g = Garganta(48000); val d = Detector(48000); val b = FloatArray(960); val v = ArrayList<Leitura>()
        for (k in 0 until 200) { g.gerar(if (k < 100) Float.NaN else -1f, b); d.ouvir(b, b.size, (k + 1) * 0.02) { v.add(it) } }
        confira(v.none { it.temNota }, "silêncio e \"sss\" não têm nota")
        confira(v.filter { it.tempo in 0.5..1.9 }.none { it.ar } && v.filter { it.tempo in 2.2..3.9 }.all { it.ar }, "\"sss\" separado do silêncio")
    }

    val pasta = File(saida, "perfis").apply { deleteRecursively(); mkdirs() }
    val cantados = java.util.concurrent.atomic.AtomicInteger()
    val turmas = listOf(true, false).map { fone -> kotlin.concurrent.thread {
        val som = SomFalso(fone, ler)
        val app = App(som, Perfis(pasta), { DIA }, Random(1))
        fun rodar(seg: Double, ate: () -> Boolean = { false }): Boolean { val fim = som.t + seg; while (som.t < fim) { som.passo(); app.quadro(); if (ate()) return true }; return false }
        synchronized(pasta) { app.criar(if (fone) "Ana" else "Beto", if (fone) 1 else 0) }
        val (gr, ag) = if (fone) 54 to 74 else 43 to 63

        // Extensão: sirene lenta, segurando as pontas
        app.ir(Tela.EXTENSAO)
        fun sirene(de: Int, para: Int) { val t0 = som.t; som.cantar = { (de + (para - de) * ((som.t - t0) / 3).coerceAtMost(1.0)).toFloat() }; rodar(4.0); som.cantar = { Float.NaN }; rodar(0.4) }
        app.medirGrave(); sirene(gr + 9, gr); app.medirAgudo(); sirene(gr + 9, ag); app.concluirExtensao()
        confira(app.p.medida && abs(app.p.grave - gr) <= 1 && abs(app.p.agudo - ag) <= 1, "extensão $gr..$ag medida como ${app.p.grave}..${app.p.agudo}")

        /** Canta o alvo da vez; começa 1,5 semitom abaixo e escorrega até a nota, como um iniciante. */
        fun cantor(erro: Float = 0f, oitava: Int = 0): () -> Float {
            var ultimo = -1; var desde = 0.0
            return {
                val s = app.sessao
                val i = s?.nota() ?: -1
                val a = s?.trecho?.alvos?.getOrNull(i)
                if (i != ultimo) { ultimo = i; desde = som.t }
                val livre = s !is SessaoTempo || (a != null && s.posicao(som.t) >= a.ini)
                if (a == null || !livre) Float.NaN
                else a.midi + erro + oitava + (-1.5 * (1 - ((som.t - desde) / 0.15).coerceAtMost(1.0))).toFloat()
            }
        }
        for (m in CURRICULO) for (l in m.licoes) for ((k, x) in l.paginas.withIndex()) {
            app.abrir(l, k)
            when (x.tipo) {
                Tipo.TEXTO -> {}
                Tipo.QUIZ -> { while (app.modo != Modo.FIM) { app.responderQuiz(0); app.seguirQuiz() }; confira(app.resultado == 100, "${x.id} quiz") }
                Tipo.OUVIDO -> { app.comecarOuvido(); while (app.modo != Modo.FIM) { rodar(0.5); app.responderOuvido(app.ouvido!!.correta); app.seguirOuvido() }; confira(app.resultado == 100, "${x.id} ouvido") }
                Tipo.SOPRO -> { app.comecarSustentar(); som.cantar = { -1f }; rodar(x.meta + 3.0) { app.modo == Modo.FIM }; confira(app.modo == Modo.FIM && app.resultado == 100, "${x.id} sopro") }
                Tipo.SUSTENTAR -> {
                    app.comecarSustentar()
                    val livre = (app.p.grave + 6).toFloat()
                    val alvo = app.sustentar!!.nota?.toFloat()
                    som.cantar = { if (alvo != null && som.t < 0) Float.NaN else alvo ?: livre }
                    rodar(x.meta + 6.0) { app.modo == Modo.FIM }
                    confira(app.modo == Modo.FIM && app.resultado == 100, "${x.id} sustentar")
                }
                Tipo.CANTAR -> {
                    val dur = app.trecho!!.total * 60 / x.bpm
                    app.ouvir(); rodar(dur + 2) { app.modo == Modo.PARADO }; confira(app.modo == Modo.PARADO, "${x.id} ouvir termina")
                    app.play(); som.cantar = cantor(1f); rodar(6.0); confira(app.sessao!!.nota() == 0, "${x.id}: um semitom fora não avança")
                    app.play(); som.cantar = cantor(0.15f, if (fone) 0 else 12); rodar(dur * 4 + 20) { app.modo == Modo.FIM }
                    confira(app.modo == Modo.FIM && app.resultado >= 90, "${x.id} play: ${app.modo} ${app.resultado}%")
                    app.noTempo(); som.cantar = cantor(); rodar(dur + 9) { app.modo == Modo.FIM }; confira(app.resultado >= 90, "${x.id} no tempo: ${app.resultado}%")
                    app.noTempo(); som.cantar = cantor(1f); rodar(dur + 9) { app.modo == Modo.FIM }; confira(app.resultado <= 20, "${x.id} no tempo desafinado: ${app.resultado}%")
                    app.noTempo(); som.cantar = { Float.NaN }; rodar(dur + 9) { app.modo == Modo.FIM }; confira(app.resultado <= 10, "${x.id} no tempo calado: ${app.resultado}%")
                    cantados.incrementAndGet()
                }
                Tipo.AQUECER -> {}
            }
            if (x.tipo == Tipo.AQUECER) for (calado in listOf(true, false)) {
                app.noTempo()
                val dur = app.trecho!!.total * 60 / x.bpm
                confira(app.trecho!!.alvos.all { it.midi in app.p.grave..app.p.agudo }, "${x.id} dentro da voz")
                som.cantar = if (calado) { { Float.NaN } } else cantor()
                rodar(dur + 5) { app.modo == Modo.FIM }
                confira(app.modo == Modo.FIM && if (calado) app.resultado <= 10 else app.resultado >= 90, "${x.id} aquecer ${if (calado) "calado" else "cantando"}: ${app.resultado}%")
            }
            som.cantar = { Float.NaN }; rodar(0.3)
        }
        confira(CURRICULO.all { m -> m.licoes.all { app.feito(it) == 1f } } && app.seguinte() == null, "curso inteiro feito")
    } }
    val telas = kotlin.concurrent.thread { telas(saida, ler, fontes) }
    (turmas + telas).forEach { it.join() }
    val lidos = Perfis(pasta).lista()
    confira(lidos.map { it.nome } == listOf("Ana", "Beto") && lidos[0].medida && lidos[0].melhores.size == lidos[1].melhores.size && lidos[0].sequencia(DIA + 1) == 1, "perfis gravados e separados")

    println("$cantados melodias cantadas em 5 situações cada")
    println(if (falhas == 0) "TODOS OS TESTES PASSARAM" else "$falhas FALHA(S)")
    if (falhas > 0) kotlin.system.exitProcess(1)
}

private fun telas(saida: File, ler: (String) -> ByteArray, fontes: FontFamily) {
    for ((nome, larg, alt) in listOf(Triple("", 412, 860), Triple("p-", 360, 600))) {
        val pasta2 = File(saida, "perfis2").apply { deleteRecursively(); mkdirs() }
        val som = SomFalso(false, ler)
        val app = App(som, Perfis(pasta2), { DIA }, Random(1))
        val cena = ImageComposeScene(larg * 2, alt * 2, Density(2f)) { AppVocal(app, fontes) }
        var ns = 0L
        fun foto(n: String, seg: Double = 0.1) {
            var img = cena.render(ns)
            val fim = som.t + seg
            while (som.t < fim) { som.passo(); ns += 20_000_000; img.close(); img = cena.render(ns) }
            File(saida, "$nome$n.png").writeBytes(img.encodeToData(EncodedImageFormat.PNG)!!.bytes)
            img.close()
        }
        foto("1-perfis")
        app.criar("Marina", 1); foto("2-inicio")
        app.ir(Tela.EXTENSAO); app.medirGrave(); val t0 = som.t; som.cantar = { (64 - 3 * (som.t - t0).coerceAtMost(3.0)).toFloat() }; foto("3-extensao", 4.0)
        app.ajustar { it.grave = 55; it.agudo = 72; it.medida = true }
        som.cantar = { Float.NaN }
        app.abrir(CURRICULO[0].licoes[0], 1); foto("4-licao")
        app.abrir(CURRICULO[0].licoes[1], 2); app.comecarSustentar(); som.cantar = { 62.2f }; foto("5-sustentar", 3.5)
        app.abrir(CURRICULO[1].licoes[3], 1); som.cantar = { Float.NaN }; foto("6-parado")
        app.play(); som.cantar = { app.sessao?.let { it.trecho.alvos.getOrNull(it.nota())?.midi?.let { m -> if (it.nota() == 5) m - 0.8f else m + 0.1f } } ?: Float.NaN }; foto("7-play", 14.0)
        app.noTempo(); val a = { (app.sessao as? SessaoTempo)?.let { s -> s.trecho.alvos.getOrNull(s.nota())?.takeIf { s.posicao(som.t) >= it.ini }?.midi?.let { m -> if (s.nota() == 2) m - 0.7f else m + 0.1f } } ?: Float.NaN }; som.cantar = a; foto("8-tempo", 9.0)
        foto("9-fim", 14.0)
        app.ir(Tela.AFINADOR); som.cantar = { (60 + 2 * sin(som.t)).toFloat() }; foto("10-afinador", 5.0)
        app.abrir(CURRICULO[1].licoes[0], 1); app.comecarOuvido(); app.responderOuvido(-1); som.cantar = { Float.NaN }; foto("11-ouvido")
        app.ir(Tela.AJUSTES); foto("12-ajustes")
        cena.close()
    }
}
