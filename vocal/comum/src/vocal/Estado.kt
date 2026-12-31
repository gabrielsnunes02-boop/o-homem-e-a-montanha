package vocal

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import kotlin.random.Random

/** O que o app precisa do aparelho. No Android é o MotorAndroid; nos testes, uma simulação. */
interface Som {
    fun agora(): Double                    // relógio em segundos
    fun tocar(e: List<Evento>)
    fun parar()
    fun microfone(ligar: Boolean)          // pede a permissão se faltar
    fun leituras(): List<Leitura>          // desde a última chamada
    val fone: Boolean
    val problema: String?                  // o que impede de ouvir ou tocar, em palavras
}

enum class Tela { PERFIS, INICIO, LICAO, EXTENSAO, AFINADOR, AQUECER, AJUSTES }
enum class Modo { PARADO, OUVIR, ESPERA, TEMPO, SUSTENTAR, OUVIDO, FIM }

class Ponto(val tempo: Double, val x: Double, val midi: Float)  // x em tempos da música (ou segundos no afinador)

const val PASSA = 70  // % para um exercício contar como feito

/** Toda a lógica das telas. [quadro] roda a cada quadro desenhado. */
class App(val som: Som, private val perfis: Perfis, private val hoje: () -> Long, private val sorte: Random = Random.Default) {
    var tela by mutableStateOf(Tela.PERFIS); private set
    var perfil by mutableStateOf<Perfil?>(null); private set
    var lista by mutableStateOf(perfis.lista()); private set
    var tique by mutableStateOf(0L); private set    // muda a cada quadro: redesenha o que é ao vivo
    var versao by mutableStateOf(0); private set    // muda quando o perfil muda

    var licao by mutableStateOf<Licao?>(null); private set
    var indice by mutableStateOf(0); private set
    var avulsa by mutableStateOf<Pagina?>(null); private set
    var modo by mutableStateOf(Modo.PARADO); private set
    var resultado by mutableStateOf(0); private set
    var recado by mutableStateOf(""); private set

    var trecho: Trecho? = null; private set
    var sessao: Sessao? = null; private set
    var sustentar: SessaoSustentar? = null; private set
    var ouvido: SessaoOuvido? = null; private set
    var inicio = 0.0; private set
    val rastro = ArrayDeque<Ponto>()
    var voz: Leitura? = null; private set      // última leitura com nota
    private var surdoAte = 0.0                 // sem fone, ignora o microfone enquanto o piano soa
    private var notaGuiada = -1
    private var ultimaGuia = 0.0
    private var ultimoCerto = 0.0

    var pergunta by mutableStateOf(0); private set
    var respondida by mutableStateOf(-1); private set
    var ordem by mutableStateOf(listOf<Int>()); private set
    private var certasQuiz = 0

    var etapa by mutableStateOf(0); private set  // extensão: 0 explicação, 1 grave, 2 agudo, 3 resultado
    var extremo = Extremo(true); private set
    var achadoGrave = 0; private set
    var achadoAgudo = 0; private set

    val pagina: Pagina? get() = avulsa ?: licao?.paginas?.getOrNull(indice)
    val p get() = perfil!!

    // ---- Navegação ----
    fun entrar(x: Perfil) { perfil = x; ir(Tela.INICIO) }
    fun criar(nome: String, voz: Int) { if (nome.isNotBlank()) { val n = perfis.criar(nome, voz); lista = perfis.lista(); perfil = n; ir(Tela.INICIO) } }
    fun apagar(x: Perfil) { perfis.apagar(x); lista = perfis.lista() }
    fun ajustar(f: (Perfil) -> Unit) { f(p); p.gravar(); versao++ }

    fun ir(t: Tela) {
        parar()
        if (t == Tela.PERFIS) lista = perfis.lista()
        if (t != Tela.LICAO) { licao = null; avulsa = null }
        tela = t
        etapa = 0
        som.microfone(t == Tela.AFINADOR)
    }
    fun abrir(l: Licao, pag: Int = 0) { avulsa = null; licao = l; tela = Tela.LICAO; paginaEm(pag) }
    fun abrirAvulsa(x: Pagina) { licao = null; avulsa = x; tela = Tela.LICAO; paginaEm(0) }
    fun paginaEm(i: Int) {
        parar()
        som.microfone(false)
        indice = i
        pergunta = 0; respondida = -1; certasQuiz = 0
        misturarOpcoes()
        preparar()
    }
    fun proxima() { val l = licao; if (l != null && indice + 1 < l.paginas.size) paginaEm(indice + 1) else voltar() }
    /** O app saiu da tela: para tudo, sem perder o lugar. */
    fun sair() { if (modo != Modo.FIM) parar(); if (tela == Tela.EXTENSAO && etapa in 1..2) etapa = 0; if (tela != Tela.AFINADOR) som.microfone(false) }
    /** Devolve false quando não há para onde voltar (o Android fecha o app). */
    fun voltar(): Boolean {
        when (tela) {
            Tela.PERFIS -> return false
            Tela.INICIO -> ir(Tela.PERFIS)
            Tela.LICAO -> ir(if (avulsa != null) Tela.AQUECER else Tela.INICIO)
            else -> ir(Tela.INICIO)
        }
        return true
    }

    fun feito(l: Licao): Float { versao; val e = l.paginas.filter { it.exercicio }; return e.count { (p.melhores[it.id] ?: 0) >= PASSA }.toFloat() / e.size }
    fun diasSeguidos() = p.sequencia(hoje())
    fun seguinte(): Licao? = CURRICULO.flatMap { it.licoes }.firstOrNull { feito(it) < 1f }

    // ---- Exercícios ----
    private fun preparar() {
        val x = pagina ?: return
        trecho = when (x.tipo) {
            Tipo.CANTAR -> montarCanto(x.notas, tonicaPara(x.notas, p.grave, p.agudo), x.bpm)
            Tipo.AQUECER -> montarAquecimento(x.notas, p.grave, p.agudo, x.bpm, x.meta, som.fone)
            else -> null
        }
    }

    fun parar() {
        som.parar()
        modo = Modo.PARADO
        sessao = null; sustentar = null; ouvido = null
        rastro.clear(); voz = null
        surdoAte = 0.0; notaGuiada = -1
    }

    private fun seg(t: Trecho) = 60.0 / t.bpm
    private fun tocar(e: List<Evento>) {
        som.tocar(e)
        // Com o piano no alto-falante o microfone ouviria o piano, não a voz.
        if (!som.fone) surdoAte = maxOf(surdoAte, e.maxOfOrNull { it.quando + it.dur + 0.35 } ?: 0.0)
    }

    fun ouvir() {
        val t = trecho ?: return
        parar()
        inicio = som.agora() + 0.25
        som.tocar(t.piano.map { Evento(inicio + it.ini * seg(t), it.dur * seg(t), it.midi, it.forca) })
        modo = Modo.OUVIR
    }

    /** Play: a música espera a pessoa em cada nota. */
    fun play() {
        val t = trecho ?: return
        parar()
        som.microfone(true)
        sessao = SessaoEspera(t, p.tolerancia)
        ultimoCerto = som.agora()
        modo = Modo.ESPERA
    }

    fun noTempo() {
        val x = pagina ?: return
        parar()
        som.microfone(true)
        preparar()  // o aquecimento muda conforme haja fone ou não
        val t = trecho ?: return
        val s = seg(t)
        val contagem = if (x.tipo == Tipo.AQUECER) 0 else 4
        inicio = som.agora() + 0.4 + contagem * s
        val e = ArrayList<Evento>()
        for (i in 0 until contagem) e.add(Evento(inicio - (contagem - i) * s, 0.1, CLIQUE, if (i == 0) 1f else 0.7f))
        if (contagem > 0) for (i in listOf(0, 4, 7)) e.add(Evento(inicio - contagem * s, 2.5 * s, tonicaPara(x.notas, p.grave, p.agudo) + i, 0.45f))
        // Sem fone, no canto o piano só prepara; no aquecimento ele alterna com a pessoa.
        if (som.fone || x.tipo == Tipo.AQUECER) t.piano.mapTo(e) { Evento(inicio + it.ini * s, it.dur * s, it.midi, it.forca) }
        som.tocar(e)
        sessao = SessaoTempo(t, p.tolerancia, inicio)
        modo = Modo.TEMPO
    }

    fun comecarSustentar() {
        val x = pagina ?: return
        parar()
        som.microfone(true)
        val alvo = if (x.alvo) tonicaPara(listOf(Nota(0, 1.0)), p.grave, p.agudo) else null
        sustentar = SessaoSustentar(x.meta.toDouble(), x.tipo == Tipo.SOPRO, alvo, p.tolerancia)
        modo = Modo.SUSTENTAR
        if (alvo != null) repetirGuia()
    }
    fun terminarSustentar() { val s = sustentar ?: return; fechar(s.percentual()) }

    /** Toca de novo a nota que a pessoa deve cantar. */
    fun repetirGuia() {
        val s = sessao
        val m = sustentar?.nota ?: s?.trecho?.alvos?.getOrNull(s.nota())?.midi ?: return
        ultimaGuia = som.agora()
        tocar(listOf(Evento(som.agora() + 0.02, 0.75, m, 0.75f)))
    }
    fun pular() { (sessao as? SessaoEspera)?.pular() }

    fun comecarOuvido() {
        val x = pagina ?: return
        parar()
        ouvido = SessaoOuvido(x.meta, sorte, 60)
        modo = Modo.OUVIDO
        tocarPar()
    }
    fun tocarPar() {
        val o = ouvido ?: return
        val t = som.agora() + 0.1
        som.parar()
        som.tocar(listOf(Evento(t, 0.7, o.primeira, 0.8f), Evento(t + 0.95, 0.9, o.segunda, 0.8f)))
    }
    fun responderOuvido(r: Int) { ouvido?.responder(r); versao++ }
    fun seguirOuvido() { val o = ouvido ?: return; o.seguir(); if (o.pronta) fechar(o.percentual()) else tocarPar(); versao++ }

    private fun misturarOpcoes() { ordem = pagina?.perguntas?.getOrNull(pergunta)?.opcoes?.indices?.shuffled(sorte) ?: emptyList() }
    fun responderQuiz(i: Int) { if (respondida < 0) { respondida = i; if (i == 0) certasQuiz++ } }
    fun seguirQuiz() {
        val x = pagina ?: return
        if (respondida < 0) return
        respondida = -1
        if (pergunta + 1 < x.perguntas.size) { pergunta++; misturarOpcoes() } else fechar(certasQuiz * 100 / x.perguntas.size)
    }
    fun repetirQuiz() { paginaEm(indice) }

    private fun fechar(percentual: Int) {
        som.parar()
        som.microfone(false)
        resultado = percentual
        recado = comentar(percentual)
        modo = Modo.FIM
        pagina?.let { p.registrar(it.id, percentual, hoje()) }
        versao++
    }
    private fun comentar(r: Int): String {
        val s = sustentar
        if (s != null) return when {
            r < 100 -> "Seu melhor foi %.1f de %.0f segundos. Comece com menos ar e tente de novo.".format(s.melhor, s.meta)
            s.soAr -> "Ar contínuo até o fim."
            s.oscilacao() <= 25 -> "Nota firme: oscilou só ${s.oscilacao()} cents."
            else -> "Chegou ao fim. A nota oscilou ${s.oscilacao()} cents; cante mais leve para a linha ficar reta."
        }
        return when {
            sessao is SessaoEspera -> if (r >= 90) "Afinou quase tudo de primeira. Tente \"No tempo\"." else if (r >= PASSA) "Bom. As notas em amarelo demoraram a encaixar." else "Ouça a melodia inteira antes e repita sem pressa."
            sessao is SessaoTempo -> if (r >= 90) "Afinação e entrada no lugar." else if (r >= PASSA) "Bom. Confira as notas em amarelo." else "Pratique no Play, que espera por você, e volte para cá."
            ouvido != null -> if (r >= PASSA) "Seu ouvido está separando bem as alturas." else "Cantarole as duas notas antes de responder. Ajuda muito."
            else -> if (r == 100) "Tudo certo." else "Vale reler a explicação e repetir."
        }
    }

    // ---- Extensão da voz ----
    fun medirGrave() { parar(); som.microfone(true); extremo = Extremo(true); etapa = 1 }
    fun medirAgudo() { achadoGrave = extremo.nota ?: return; rastro.clear(); extremo = Extremo(false); etapa = 2 }
    fun concluirExtensao() {
        achadoAgudo = extremo.nota ?: return
        som.microfone(false)
        etapa = 3
        // Menos de sete semitons costuma ser medida apressada: não estraga os exercícios com ela.
        if (extensaoValida()) ajustar { it.grave = achadoGrave; it.agudo = achadoAgudo; it.medida = true }
    }
    fun refazerExtremo() { rastro.clear(); extremo = Extremo(etapa == 1) }
    fun extensaoValida() = achadoAgudo - achadoGrave >= 7

    // ---- A cada quadro ----
    fun quadro() {
        val agora = som.agora()
        for (l in som.leituras()) receber(l)
        when (modo) {
            Modo.OUVIR -> if (agora > inicio + (trecho!!.total + 0.5) * seg(trecho!!)) parar()
            Modo.TEMPO -> (sessao as SessaoTempo).let { if (it.pronta(agora)) { it.terminar(); fechar(it.percentual()) } }
            Modo.ESPERA -> (sessao as SessaoEspera).let { s ->
                if (s.pronta) fechar(s.percentual())
                else if (s.nota() != notaGuiada) {
                    // Nota nova: o piano mostra a altura, menos quando ela repete a anterior.
                    val igual = notaGuiada >= 0 && s.trecho.alvos[s.nota()].midi == s.trecho.alvos[s.nota() - 1].midi
                    notaGuiada = s.nota()
                    ultimoCerto = agora
                    if (p.guia && !igual) repetirGuia()
                } else if (p.guia && agora - maxOf(ultimoCerto, ultimaGuia) > 6) repetirGuia()
            }
            Modo.SUSTENTAR -> sustentar!!.let { s ->
                if (s.pronta) fechar(100)
                else if (pagina?.alvo == true && s.agora == 0.0 && agora - ultimaGuia > 7) repetirGuia()
            }
            else -> {}
        }
        while (rastro.isNotEmpty() && modo != Modo.TEMPO && rastro.first().tempo < agora - 6) rastro.removeFirst()
        tique++
    }

    private fun receber(l: Leitura) {
        if (l.tempo < surdoAte && modo != Modo.TEMPO) return
        if (l.temNota) voz = l
        when (val s = sessao) {
            is SessaoEspera -> if (modo == Modo.ESPERA) {
                val antes = s.feito
                s.ouvir(l)
                if (s.feito > antes) ultimoCerto = l.tempo
            }
            is SessaoTempo -> if (modo == Modo.TEMPO) s.ouvir(l)
            else -> {}
        }
        if (modo == Modo.SUSTENTAR) sustentar?.ouvir(l)
        if (tela == Tela.EXTENSAO && (etapa == 1 || etapa == 2)) extremo.ouvir(l)
        if (!l.temNota) return
        val t = sessao as? SessaoTempo
        if (t == null) { rastro.addLast(Ponto(l.tempo, l.tempo, l.midi)); return }
        // No tempo, só interessa o que foi cantado sobre as notas: no resto pode ser o piano no alto-falante.
        val x = t.posicao(l.tempo)
        val a = t.trecho.alvos.getOrNull(t.nota())
        if (a != null && x >= a.ini - 0.1) rastro.addLast(Ponto(l.tempo, x, a.midi + desvio(l.midi, a.midi)))
    }
}
