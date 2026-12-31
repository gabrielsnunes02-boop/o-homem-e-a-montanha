package vocal

import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.exp
import kotlin.math.pow
import kotlin.math.sin

/** Som agendado: [quando] no relógio do app, em segundos. midi == CLIQUE toca o metrônomo. */
class Evento(val quando: Double, val dur: Double, val midi: Int, val forca: Float)

/** Piano de amostras (mono) e clique. [misturar] roda na thread de áudio. */
class Piano(private val taxa: Int, ler: (String) -> ByteArray) {
    private class Amostra(val raiz: Int, val dados: ShortArray)
    private class Voz(val a: Amostra?, val passo: Double, val ganho: Float, val fim: Long) { var pos = 0.0; var env = 1f }

    private val amostras = NOTAS.map { n ->
        val b = ByteBuffer.wrap(ler("piano/$n.pcm")).order(ByteOrder.LITTLE_ENDIAN).asShortBuffer()
        Amostra(n, ShortArray(b.remaining()).also { b.get(it) })
    }
    private val fila = ArrayList<Evento>()
    private val vozes = ArrayList<Voz>()
    private var calar = false
    private val solta = exp(-1.0 / (0.09 * taxa)).toFloat()

    @Synchronized fun tocar(e: List<Evento>) { fila.addAll(e); fila.sortBy { it.quando } }
    @Synchronized fun parar() { fila.clear(); calar = true }

    /** Escreve [n] amostras; a primeira será ouvida no instante [inicio] e é a de número [quadro]. */
    @Synchronized fun misturar(saida: FloatArray, n: Int, inicio: Double, quadro: Long) {
        saida.fill(0f, 0, n)
        if (calar) { for (i in vozes.indices) vozes[i] = Voz(vozes[i].a, vozes[i].passo, vozes[i].ganho, 0).also { it.pos = vozes[i].pos; it.env = vozes[i].env }; calar = false }
        while (fila.isNotEmpty() && fila[0].quando < inicio + n.toDouble() / taxa) {
            val e = fila.removeAt(0)
            val fim = quadro + (e.dur * taxa).toLong()
            if (e.midi == CLIQUE) vozes.add(Voz(null, 0.0, e.forca, fim))
            else {
                val a = amostras.minByOrNull { abs(it.raiz - e.midi) }!!
                vozes.add(Voz(a, 2.0.pow((e.midi - a.raiz) / 12.0) * TAXA_AMOSTRAS / taxa, e.forca, fim))
            }
        }
        val it = vozes.iterator()
        while (it.hasNext()) if (!somar(it.next(), saida, n, quadro)) it.remove()
        for (i in 0 until n) saida[i] = (saida[i] * 0.6f).coerceIn(-1f, 1f)
    }

    private fun somar(v: Voz, saida: FloatArray, n: Int, quadro: Long): Boolean {
        if (v.a == null) {
            for (i in 0 until n) {
                val t = v.pos / taxa
                saida[i] += (0.35 * v.ganho * exp(-t * 70) * sin(2 * PI * 1500 * t)).toFloat()
                v.pos += 1.0
            }
            return v.pos < taxa * 0.12
        }
        val d = v.a.dados
        for (i in 0 until n) {
            val p = v.pos.toInt()
            if (p + 1 >= d.size) return false
            val f = (v.pos - p).toFloat()
            saida[i] += (d[p] + (d[p + 1] - d[p]) * f) / 32768f * v.ganho * v.env
            if (quadro + i > v.fim) v.env *= solta
            v.pos += v.passo
        }
        return v.env > 1e-3f
    }

    companion object {
        const val TAXA_AMOSTRAS = 32000
        val NOTAS = (36..84 step 3).toList()  // dó, mi bemol, fá sustenido e lá
    }
}
