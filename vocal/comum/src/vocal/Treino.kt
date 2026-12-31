package vocal

import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

/** Nota de um exercício em semitons a partir da tônica (null = pausa). */
class Nota(val semi: Int?, val tempos: Double, val letra: String = "")

/** Nota que a pessoa canta e nota que o piano toca, em tempos desde o começo. */
class Alvo(val ini: Double, val dur: Double, val midi: Int, val letra: String) { val fim get() = ini + dur }
class Toque(val ini: Double, val dur: Double, val midi: Int, val forca: Float)

const val CLIQUE = -1  // "nota" do metrônomo

class Trecho(val alvos: List<Alvo>, val piano: List<Toque>, val total: Double, val bpm: Int)

enum class Marca { NADA, CERTA, QUASE, FORA }

/** Põe a melodia no centro da voz da pessoa, sem encostar nos extremos. */
fun tonicaPara(notas: List<Nota>, grave: Int, agudo: Int): Int {
    val s = notas.mapNotNull { it.semi }
    val menor = s.minOrNull() ?: 0
    val maior = s.maxOrNull() ?: 0
    val centro = grave + (agudo - grave) * 0.42
    val t = (centro - (menor + maior) / 2.0).roundToInt()
    return max(min(t, agudo - 2 - maior), grave + 1 - menor)
}

fun montarCanto(notas: List<Nota>, tonica: Int, bpm: Int): Trecho {
    val alvos = ArrayList<Alvo>()
    var t = 0.0
    for (n in notas) {
        if (n.semi != null) alvos.add(Alvo(t, n.tempos, tonica + n.semi, n.letra))
        t += n.tempos
    }
    return Trecho(alvos, alvos.map { Toque(it.ini, it.dur * 0.95, it.midi, 0.7f) }, t, bpm)
}

/**
 * Aquecimento: acorde de preparação e o desenho, subindo de meio em meio tom e voltando.
 * Sem fone, o piano mostra o desenho primeiro e a pessoa responde no silêncio.
 */
fun montarAquecimento(notas: List<Nota>, grave: Int, agudo: Int, bpm: Int, subidas: Int, fone: Boolean): Trecho {
    val topo = notas.maxOf { it.semi ?: 0 }
    val base = max(grave + 2 - notas.minOf { it.semi ?: 0 }, tonicaPara(notas, grave, agudo) - subidas / 2)
    val degraus = subidas.coerceAtMost(max(0, agudo - 2 - topo - base))
    val alvos = ArrayList<Alvo>()
    val piano = ArrayList<Toque>()
    var t = 0.0
    for (k in (0..degraus) + (degraus - 1 downTo 0)) {
        val tonica = base + k
        for (i in listOf(0, 4, 7)) piano.add(Toque(t, 1.8, tonica + i, 0.5f))
        t += 2.0
        if (!fone) {
            for (n in notas) { if (n.semi != null) piano.add(Toque(t, n.tempos * 0.95, tonica + n.semi, 0.7f)); t += n.tempos }
            t += 1.0
        }
        for (n in notas) {
            if (n.semi != null) {
                alvos.add(Alvo(t, n.tempos, tonica + n.semi, n.letra))
                if (fone) piano.add(Toque(t, n.tempos * 0.95, tonica + n.semi, 0.6f))
            }
            t += n.tempos
        }
        t += 1.0  // respirar
    }
    return Trecho(alvos, piano, t, bpm)
}

/** O que a tela precisa de qualquer sessão de canto. */
interface Sessao {
    val trecho: Trecho
    val marcas: Array<Marca>
    fun ouvir(l: Leitura)
    fun nota(): Int                 // índice do alvo atual (ou do próximo); alvos.size no fim
    fun percentual(): Int
}

/** Play que espera: a música só anda enquanto a pessoa está afinada na nota. */
class SessaoEspera(override val trecho: Trecho, private val tolerancia: Int) : Sessao {
    override val marcas = Array(trecho.alvos.size) { Marca.NADA }
    private val fora = DoubleArray(trecho.alvos.size)
    private var atual = 0
    private var ultimo = -1.0
    private var cantandoDesde = -1.0
    var feito = 0.0; private set    // segundos afinados na nota atual
    val pronta get() = atual >= trecho.alvos.size

    /** Segundos afinados que a nota pede: menos que o valor escrito, porque entrar na nota leva tempo. */
    fun preciso(i: Int = atual) = (trecho.alvos[i].dur * 60 / trecho.bpm * 0.75).coerceIn(0.35, 3.0)
    /** Tempo da música sob o cursor. */
    fun posicao() = if (pronta) trecho.total else trecho.alvos[atual].let { it.ini + it.dur * (feito / preciso()).coerceAtMost(1.0) }
    override fun nota() = atual

    override fun ouvir(l: Leitura) {
        val dt = if (ultimo < 0) 0.0 else (l.tempo - ultimo).coerceIn(0.0, 0.05)
        ultimo = l.tempo
        if (pronta) return
        if (!l.temNota) { cantandoDesde = -1.0; return }
        if (cantandoDesde < 0) cantandoDesde = l.tempo
        if (afinado(l.midi, trecho.alvos[atual].midi, tolerancia)) {
            feito += dt
            if (feito >= preciso()) avancar(if (fora[atual] < 0.8) Marca.CERTA else Marca.QUASE, l.tempo)
        } else if (l.tempo - cantandoDesde > 0.3) fora[atual] += dt  // escorregar no ataque é normal
    }
    fun pular() { if (!pronta) avancar(Marca.FORA, ultimo) }
    private fun avancar(m: Marca, agora: Double) { marcas[atual] = m; atual++; feito = 0.0; cantandoDesde = agora }

    override fun percentual(): Int {
        if (marcas.isEmpty()) return 0
        return (marcas.sumOf { when (it) { Marca.CERTA -> 1.0; Marca.QUASE -> 0.5; else -> 0.0 } } * 100 / marcas.size).roundToInt()
    }
}

/** No tempo: a música não espera. [inicio] é o instante do tempo 0. */
class SessaoTempo(override val trecho: Trecho, private val tolerancia: Int, val inicio: Double) : Sessao {
    override val marcas = Array(trecho.alvos.size) { Marca.NADA }
    private val bom = DoubleArray(trecho.alvos.size)
    private val seg = 60.0 / trecho.bpm
    private var ultimo = -1.0
    private var atual = 0

    fun posicao(agora: Double) = (agora - inicio) / seg
    fun pronta(agora: Double) = posicao(agora) > trecho.total + 0.3
    override fun nota() = atual

    override fun ouvir(l: Leitura) {
        val dt = if (ultimo < 0) 0.0 else (l.tempo - ultimo).coerceIn(0.0, 0.05)
        ultimo = l.tempo
        val p = posicao(l.tempo)
        while (atual < trecho.alvos.size && p > trecho.alvos[atual].fim) fechar(atual++)
        val a = trecho.alvos.getOrNull(atual) ?: return
        if (p >= a.ini && l.temNota && afinado(l.midi, a.midi, tolerancia)) bom[atual] += dt
    }
    /** Fração da nota cantada afinada; 65% já vale inteira (sobra para o ataque, a respiração e a consoante). */
    private fun fracao(i: Int) = min(1.0, bom[i] / (trecho.alvos[i].dur * seg * 0.65))
    private fun fechar(i: Int) { marcas[i] = fracao(i).let { if (it >= 0.75) Marca.CERTA else if (it >= 0.35) Marca.QUASE else Marca.FORA } }
    fun terminar() { while (atual < trecho.alvos.size) fechar(atual++) }
    override fun percentual() = if (bom.isEmpty()) 0 else (bom.indices.sumOf { fracao(it) } * 100 / bom.size).roundToInt()
}

/** Sustentar uma nota (ou só o ar) sem parar por [meta] segundos. */
class SessaoSustentar(val meta: Double, val soAr: Boolean, private val alvo: Int?, private val tolerancia: Int) {
    var agora = 0.0; private set     // segundos seguidos
    var melhor = 0.0; private set
    var nota: Int? = alvo; private set
    val valores = ArrayList<Float>()
    private var ultimo = -1.0
    private var falha = 0.0
    val pronta get() = melhor >= meta

    fun ouvir(l: Leitura) {
        val dt = if (ultimo < 0) 0.0 else (l.tempo - ultimo).coerceIn(0.0, 0.05)
        ultimo = l.tempo
        if (pronta) return
        if (!soAr && alvo == null && agora == 0.0 && l.temNota) nota = Math.round(l.midi)
        val n = nota
        // Nota livre: a referência é a primeira nota cantada, com folga de até um semitom.
        val certo = if (soAr) l.ar else l.temNota && n != null && afinado(l.midi, n, if (alvo == null) max(80, tolerancia) else tolerancia)
        if (certo) {
            falha = 0.0
            agora += dt
            if (!soAr) valores.add(l.midi)
            melhor = max(melhor, agora)
        } else {
            falha += dt
            if (falha > 0.3 && agora > 0) { agora = 0.0; valores.clear() }
        }
    }
    fun percentual() = min(100, (melhor * 100 / meta).roundToInt())
    /** Oscilação em cents, sem contar o ataque. */
    fun oscilacao() = (desvioPadrao(valores.drop(30)) * 100).roundToInt()
}

/** Treino de ouvido: a segunda nota é mais aguda, mais grave ou igual? */
class SessaoOuvido(val total: Int, private val sorte: kotlin.random.Random, private val centro: Int) {
    var pergunta = 0; private set
    var certas = 0; private set
    var primeira = 0; private set
    var segunda = 0; private set
    var resposta: Int? = null; private set  // -1 grave, 0 igual, 1 aguda
    val correta get() = segunda.compareTo(primeira)
    val pronta get() = pergunta >= total

    init { sortear() }
    private fun sortear() {
        // Começa com distâncias grandes e termina com meio tom.
        val dist = max(1, 7 - pergunta * 7 / total)
        primeira = centro + sorte.nextInt(-4, 5)
        segunda = primeira + listOf(-1, 1, -1, 1, 0)[sorte.nextInt(5)] * dist
    }
    fun responder(r: Int) { if (resposta == null && !pronta) { resposta = r; if (r == correta) certas++ } }
    fun seguir() { if (resposta != null) { resposta = null; pergunta++; if (!pronta) sortear() } }
    fun percentual() = certas * 100 / total
}
