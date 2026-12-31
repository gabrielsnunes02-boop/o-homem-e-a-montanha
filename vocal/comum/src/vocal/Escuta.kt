package vocal

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.ln
import kotlin.math.log10
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin
import kotlin.math.sqrt

/** Uma leitura do microfone (100 por segundo). [midi] é NaN quando não há nota; [ar] indica som acima do ruído da sala. */
class Leitura(val tempo: Double, val midi: Float, val nivel: Float, val ar: Boolean) {
    val temNota get() = !midi.isNaN()
}

fun hzParaMidi(hz: Double) = 69 + 12 * ln(hz / 440.0) / ln(2.0)

/** Desvio em semitons até [alvo], ignorando a oitava (-6..6): homens e mulheres cantam a mesma melodia em oitavas diferentes. */
fun desvio(midi: Float, alvo: Int): Float {
    val d = midi - alvo
    return d - 12 * floor((d + 6) / 12)
}

/** Descobre a nota cantada: autocorrelação normalizada (McLeod) em janelas de 43 ms, a cada 10 ms. */
class Detector(private val taxa: Int) {
    private val n = 2048
    private val salto = taxa / 100
    private val anel = FloatArray(n)
    private var pos = 0
    private var desdeUltima = 0
    private val fft = Fft(2 * n)
    private val re = DoubleArray(2 * n)
    private val im = DoubleArray(2 * n)
    private val quad = DoubleArray(n + 1)
    private val d = DoubleArray(n)
    private var ruido = -55.0                       // dB; acompanha o ruído da sala
    private val ultimas = ArrayDeque<Leitura>()     // 5 leituras: a mediana tira saltos de oitava isolados

    /** [fim] é o instante da última amostra de [som]. */
    fun ouvir(som: FloatArray, quantas: Int, fim: Double, saida: (Leitura) -> Unit) {
        for (i in 0 until quantas) {
            anel[pos] = som[i]
            pos = (pos + 1) % n
            if (++desdeUltima == salto) {
                desdeUltima = 0
                analisar(fim - (quantas - 1 - i + n / 2).toDouble() / taxa, saida)
            }
        }
    }

    private fun analisar(tempo: Double, saida: (Leitura) -> Unit) {
        var media = 0.0
        for (v in anel) media += v
        media /= n
        for (i in 0 until n) { re[i] = anel[(pos + i) % n] - media; quad[i + 1] = quad[i] + re[i] * re[i] }
        val nivel = 10 * log10(quad[n] / n + 1e-12)
        var hz = 0.0
        var clareza = 0.0
        if (nivel > -75) {
            for (i in n until 2 * n) re[i] = 0.0
            im.fill(0.0)
            fft.rodar(re, im)
            for (i in re.indices) { re[i] = re[i] * re[i] + im[i] * im[i]; im[i] = 0.0 }
            fft.rodar(re, im)
            val escala = 1.0 / (2 * n)
            val maxLag = min(taxa / 60, n - 2)
            for (t in 0..maxLag + 1) d[t] = 2 * re[t] * escala / max(quad[n - t] + quad[n] - quad[t], 1e-9)
            var lag = 1
            while (lag < maxLag && d[lag] > 0) lag++  // passa do pico central
            lag = max(lag, taxa / 1200)
            var maior = 0.0
            for (t in lag..maxLag) if (d[t] > d[t - 1] && d[t] >= d[t + 1] && d[t] > maior) maior = d[t]
            for (t in lag..maxLag) if (d[t] > d[t - 1] && d[t] >= d[t + 1] && d[t] >= 0.9 * maior) {
                val a = d[t - 1]; val b = d[t]; val c = d[t + 1]
                hz = taxa / (t + 0.5 * (a - c) / (a - 2 * b + c))
                clareza = b
                break
            }
        }
        val claro = clareza > 0.6
        // O ruído da sala: desce rápido, sobe devagar (um "sss" longo não pode virar ruído) e não aprende com notas cantadas.
        if (nivel < ruido) ruido += (nivel - ruido) * 0.2 else if (!claro) ruido += if (nivel > ruido + 8) 0.003 else (nivel - ruido) * 0.002
        ruido = ruido.coerceIn(-90.0, -25.0)
        val ar = nivel > ruido + 8 && nivel > -70
        val nota = claro && nivel > ruido + 6 && nivel > -70 && hz > 0
        ultimas.addLast(Leitura(tempo, if (nota) hzParaMidi(hz).toFloat() else Float.NaN, nivel.toFloat(), ar))
        if (ultimas.size < 5) return
        val meio = ultimas[2]
        saida(if (meio.temNota) Leitura(meio.tempo, ultimas.filter { it.temNota }.map { it.midi }.sorted().let { it[it.size / 2] }, meio.nivel, meio.ar) else meio)
        ultimas.removeFirst()
    }
}

private class Fft(private val n: Int) {
    private val c = DoubleArray(n / 2) { cos(2 * PI * it / n) }
    private val s = DoubleArray(n / 2) { -sin(2 * PI * it / n) }

    fun rodar(re: DoubleArray, im: DoubleArray) {
        var j = 0
        for (i in 1 until n) {
            var bit = n shr 1
            while (j and bit != 0) { j = j xor bit; bit = bit shr 1 }
            j = j or bit
            if (i < j) { val a = re[i]; re[i] = re[j]; re[j] = a; val b = im[i]; im[i] = im[j]; im[j] = b }
        }
        var tam = 2
        while (tam <= n) {
            val meio = tam / 2
            val passo = n / tam
            var i = 0
            while (i < n) {
                var k = 0
                for (p in i until i + meio) {
                    val q = p + meio
                    val x = re[q] * c[k] - im[q] * s[k]
                    val y = re[q] * s[k] + im[q] * c[k]
                    re[q] = re[p] - x; im[q] = im[p] - y
                    re[p] += x; im[p] += y
                    k += passo
                }
                i += tam
            }
            tam *= 2
        }
    }
}

/** Procura a nota mais grave (ou mais aguda) que a pessoa sustenta com firmeza por 0,4 s. */
class Extremo(private val grave: Boolean) {
    private val janela = ArrayDeque<Leitura>()
    var nota: Int? = null
        private set

    fun ouvir(l: Leitura) {
        if (!l.temNota) { janela.clear(); return }
        janela.addLast(l)
        while (l.tempo - janela.first().tempo > 0.4) janela.removeFirst()
        if (l.tempo - janela.first().tempo < 0.36) return
        val v = janela.map { it.midi }.sorted()
        if (v.last() - v.first() > 1.2f) return
        val n = Math.round(v[v.size / 2])
        if (n !in 30..90) return
        val atual = nota
        if (atual == null || (if (grave) n < atual else n > atual)) nota = n
    }
}

fun desvioPadrao(v: List<Float>): Double {
    if (v.size < 2) return 0.0
    val m = v.average()
    return sqrt(v.sumOf { (it - m) * (it - m) } / v.size)
}

fun afinado(midi: Float, alvo: Int, tolerancia: Int) = abs(desvio(midi, alvo)) * 100 <= tolerancia
