package vocal

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.*
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.text.ExperimentalTextApi
import androidx.compose.ui.text.TextMeasurer
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

// Palco escuro onde a voz vira uma linha de luz sobre as notas.
private val NOITE = Color(0xFF121A28)
private val GRADE = Color(0xFF222E42)
private val BLOCO = Color(0xFF44557A)
private val LUZ = Color(0xFFF2F5FA)
private val APAGADO = Color(0xFF93A1B8)
private val V_CERTO = Color(0xFF3DDC84)
private val V_QUASE = Color(0xFFFFC145)
private val V_FORA = Color(0xFFFF6B6B)

private fun corVoz(desvioCents: Float, tol: Int) = Math.abs(desvioCents).let { if (it <= tol) V_CERTO else if (it <= tol * 2 + 20) V_QUASE else V_FORA }

@OptIn(ExperimentalTextApi::class)
private fun DrawScope.escrever(tm: TextMeasurer, s: String, x: Float, y: Float, cor: Color, tam: Int = 13, centro: Boolean = false) {
    if (s.isEmpty()) return
    val l = tm.measure(s, TextStyle(fontSize = tam.sp))
    drawText(l, cor, Offset(if (centro) x - l.size.width / 2 else x, y - l.size.height / 2))
}

private class Altura(val menor: Float, val maior: Float, val alto: Float) {
    fun y(midi: Float) = alto * (maior - midi) / (maior - menor)
}

private fun DrawScope.linhaVoz(pontos: List<Triple<Float, Float, Color>>) {
    for (i in 1 until pontos.size) {
        val (x0, y0, _) = pontos[i - 1]
        val (x1, y1, c) = pontos[i]
        // Não liga trechos separados por silêncio nem saltos de oitava.
        if (x1 - x0 < 14.dp.toPx() && Math.abs(y1 - y0) < size.height / 5) drawLine(c, Offset(x0, y0), Offset(x1, y1), 4.dp.toPx(), StrokeCap.Round)
    }
}

/** Melodia em blocos: usada no Play, no tempo, na escuta e no aquecimento. */
@OptIn(ExperimentalTextApi::class)
@Composable
fun PalcoNotas(app: App) {
    val tm = rememberTextMeasurer()
    Canvas(Modifier.fillMaxSize().background(NOITE).clipToBounds()) {
        app.tique  // lido aqui dentro: redesenha a cada quadro
        val t = app.trecho ?: return@Canvas
        val s = app.sessao
        val agora = app.som.agora()
        val pos = when (app.modo) {
            Modo.OUVIR -> (agora - app.inicio) * t.bpm / 60
            Modo.ESPERA -> (s as SessaoEspera).posicao()
            Modo.TEMPO -> (s as SessaoTempo).posicao(agora)
            else -> 0.0
        }
        // No aquecimento cada repetição sobe um degrau: a altura acompanha a repetição da vez.
        val perto = t.alvos.filter { it.fim > pos - 3 && it.ini < pos + 12 }.ifEmpty { t.alvos }
        val h = Altura(perto.minOf { it.midi } - 4.5f, maxOf(perto.maxOf { it.midi } + 4.5f, perto.minOf { it.midi } + 8f), size.height)
        // Parado, a melodia inteira cabe na tela; tocando, ela corre sob o cursor.
        val parado = app.modo == Modo.PARADO || app.modo == Modo.FIM
        val margem = 14.dp.toPx()
        val batida = if (parado) ((size.width - 2 * margem) / t.total.toFloat()).coerceIn(17.dp.toPx(), 58.dp.toPx()) else 58.dp.toPx()
        val cursor = if (parado) margem else size.width * 0.3f
        fun x(b: Double) = cursor + ((b - pos) * batida).toFloat()
        for (m in h.menor.toInt()..h.maior.toInt()) drawLine(GRADE, Offset(0f, h.y(m.toFloat())), Offset(size.width, h.y(m.toFloat())), 1f)
        val espessura = (size.height / (h.maior - h.menor) * 1.1f).coerceIn(16.dp.toPx(), 34.dp.toPx())
        val vez = s?.nota() ?: -1
        val graus = t.alvos.any { it.letra == "dó" }
        t.alvos.forEachIndexed { i, a ->
            val x0 = x(a.ini) + 2; val x1 = x(a.fim) - 3
            if (x1 < 0 || x0 > size.width) return@forEachIndexed
            val y = h.y(a.midi.toFloat())
            val marca = s?.marcas?.getOrNull(i) ?: Marca.NADA
            val cor = when (marca) { Marca.CERTA -> V_CERTO; Marca.QUASE -> V_QUASE; Marca.FORA -> V_FORA; else -> if (i == vez) Color(0xFF5F7BC4) else BLOCO }
            val r = CornerRadius(espessura / 2.6f)
            drawRoundRect(cor.copy(alpha = if (marca == Marca.NADA) 1f else 0.55f), Offset(x0, y - espessura / 2), Size(x1 - x0, espessura), r)
            if (i == vez && s is SessaoEspera && s.feito > 0)
                drawRoundRect(V_CERTO, Offset(x0, y - espessura / 2), Size((x1 - x0) * (s.feito / s.preciso()).coerceAtMost(1.0).toFloat(), espessura), r)
            if (x1 - x0 > 36.dp.toPx()) escrever(tm, a.letra, x0 + 8.dp.toPx(), y, LUZ, 14)
            if ((i == 0 || t.alvos[i - 1].midi != a.midi)) escrever(tm, nomeCurto(a.midi, if (graus) 2 else app.p.nomes), x0 + 4.dp.toPx(), y - espessura / 2 - 10.dp.toPx(), APAGADO, 12)
        }
        if (parado) return@Canvas
        drawLine(LUZ.copy(alpha = 0.5f), Offset(cursor, 0f), Offset(cursor, size.height), 2.dp.toPx())
        if (app.modo == Modo.OUVIR || s == null) return@Canvas
        val alvo = t.alvos.getOrNull(s.nota())
        val tol = app.p.tolerancia
        if (s is SessaoTempo) {
            linhaVoz(app.rastro.filter { x(it.x) > 0 }.map { q ->
                val a = t.alvos.firstOrNull { q.x <= it.fim } ?: t.alvos.last()
                Triple(x(q.x), h.y(q.midi), corVoz((q.midi - a.midi) * 100, tol))
            })
        } else if (alvo != null) {
            // Esperando: a música está parada, então a voz recente corre para trás do cursor.
            linhaVoz(app.rastro.filter { agora - it.tempo < 1.6 }.map { q ->
                val d = desvio(q.midi, alvo.midi)
                Triple(cursor - ((agora - q.tempo) * 70.dp.toPx()).toFloat(), h.y(alvo.midi + d), corVoz(d * 100, tol))
            })
        }
        val v = vozAgora(app)
        if (v != null && alvo != null && (s is SessaoEspera || pos >= alvo.ini - 0.1)) {
            val d = desvio(v.midi, alvo.midi)
            val y = h.y((alvo.midi + d).coerceIn(h.menor + 0.6f, h.maior - 0.6f))
            drawCircle(NOITE, 13.dp.toPx(), Offset(cursor, y))
            drawCircle(corVoz(d * 100, tol), 10.dp.toPx(), Offset(cursor, y))
        }
    }
}

/** Sustentar uma nota ou o ar: círculo que enche com os segundos e a linha da voz embaixo. */
@OptIn(ExperimentalTextApi::class)
@Composable
fun PalcoSustentar(app: App, x: Pagina) {
    val tm = rememberTextMeasurer()
    Box(Modifier.fillMaxSize().background(NOITE)) {
        Canvas(Modifier.fillMaxSize().clipToBounds()) {
            app.tique
            val s = app.sustentar
            val nota = s?.nota
            val meta = x.meta.toDouble()
            val f = ((if (app.modo == Modo.FIM) s?.melhor else s?.agora) ?: 0.0) / meta
            val raio = minOf(size.width, size.height) * (if (x.tipo == Tipo.SOPRO) 0.30f else 0.21f)
            val c = Offset(size.width / 2, if (x.tipo == Tipo.SOPRO) size.height / 2 else raio + 26.dp.toPx())
            val traco = androidx.compose.ui.graphics.drawscope.Stroke(12.dp.toPx(), cap = StrokeCap.Round)
            val canto = Offset(c.x - raio, c.y - raio)
            drawArc(GRADE, 0f, 360f, false, canto, Size(raio * 2, raio * 2), style = traco)
            if (f > 0) drawArc(V_CERTO, -90f, (360 * f).toFloat().coerceAtMost(360f), false, canto, Size(raio * 2, raio * 2), style = traco)
            escrever(tm, "%.1f".format(f * meta), c.x, c.y - 6.dp.toPx(), LUZ, 34, true)
            escrever(tm, "de ${x.meta} s", c.x, c.y + 24.dp.toPx(), APAGADO, 15, true)
            if (x.tipo == Tipo.SOPRO || s == null || nota == null) return@Canvas
            // Faixa da nota: verde é a área afinada.
            val topo = c.y + raio + 34.dp.toPx()
            val alto = size.height - topo - 10.dp.toPx()
            if (alto < 40.dp.toPx()) return@Canvas
            fun y(d: Float) = topo + alto / 2 - d.coerceIn(-3f, 3f) / 3f * alto / 2
            val tol = if (x.alvo) app.p.tolerancia else maxOf(80, app.p.tolerancia)
            drawRect(V_CERTO.copy(alpha = 0.16f), Offset(0f, y(tol / 100f)), Size(size.width, y(-tol / 100f) - y(tol / 100f)))
            drawLine(V_CERTO.copy(alpha = 0.6f), Offset(0f, y(0f)), Offset(size.width, y(0f)), 1.dp.toPx())
            escrever(tm, nomeCurto(nota, app.p.nomes), 12.dp.toPx(), y(0f) - 10.dp.toPx(), APAGADO, 13)
            val agora = app.som.agora()
            linhaVoz(app.rastro.map { q -> val d = desvio(q.midi, nota); Triple(size.width * 0.92f - ((agora - q.tempo) * size.width / 6).toFloat(), y(d), corVoz(d * 100, tol)) })
        }
    }
}

/** Voz livre: afinador e medida da extensão. A altura da tela acompanha a voz. */
@OptIn(ExperimentalTextApi::class)
@Composable
fun PalcoLivre(app: App) {
    val tm = rememberTextMeasurer()
    Canvas(Modifier.fillMaxSize().background(NOITE).clipToBounds()) {
        app.tique  // lido aqui dentro: redesenha a cada quadro
        val pts = app.rastro.toList()
        val centro = if (pts.isEmpty()) (app.p.grave + app.p.agudo) / 2f else pts.map { it.midi }.sorted().let { (it.first() + it.last()) / 2 }
        val meia = if (pts.isEmpty()) 8f else maxOf(8f, (pts.maxOf { it.midi } - pts.minOf { it.midi }) / 2 + 3)
        val h = Altura(centro - meia, centro + meia, size.height)
        for (m in Math.ceil(h.menor.toDouble()).toInt()..h.maior.toInt()) {
            val y = h.y(m.toFloat())
            val natural = Math.floorMod(m, 12) in setOf(0, 2, 4, 5, 7, 9, 11)
            drawLine(if (natural) Color(0xFF314058) else GRADE, Offset(if (natural) 52.dp.toPx() else 0f, y), Offset(size.width, y), 1.dp.toPx())
            if (natural && (meia < 14 || Math.floorMod(m, 12) in setOf(0, 5, 9))) escrever(tm, nomeCurto(m, app.p.nomes), 12.dp.toPx(), y, APAGADO, 13)
        }
        val agora = app.som.agora()
        linhaVoz(pts.map { q -> Triple(size.width * 0.9f - ((agora - q.tempo) * size.width / 7).toFloat(), h.y(q.midi), corVoz((q.midi - Math.round(q.midi)) * 100, 20)) })
        vozAgora(app)?.let { drawCircle(LUZ, 7.dp.toPx(), Offset(size.width * 0.9f, h.y(it.midi))) }
    }
}
