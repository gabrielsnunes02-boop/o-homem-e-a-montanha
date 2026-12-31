package vocal

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

val FUNDO = Color(0xFFE9EDF2)
val PAPEL = Color.White
val TINTA = Color(0xFF18202B)
val SUAVE = Color(0xFF5B6778)
val BORDA = Color(0xFFD0D7E1)
val AZUL = Color(0xFF2B5AE0)
val VERDE = Color(0xFF14834A)
val AMARELO = Color(0xFFB26A00)
val VERMELHO = Color(0xFFC93434)

private val Fonte = staticCompositionLocalOf<FontFamily> { FontFamily.Default }

@Composable
fun T(s: String, mod: Modifier = Modifier, tam: TextUnit = 16.sp, cor: Color = TINTA, forte: Boolean = false, alinhar: TextAlign? = null, linhas: Int = Int.MAX_VALUE) =
    Text(s, mod, cor, tam, fontWeight = if (forte) FontWeight.SemiBold else FontWeight.Normal, fontFamily = Fonte.current, textAlign = alinhar, lineHeight = tam * 1.4f, maxLines = linhas, overflow = TextOverflow.Ellipsis)

@Composable
fun Botao(s: String, mod: Modifier = Modifier, forte: Boolean = false, ligado: Boolean = true, cor: Color = AZUL, acao: () -> Unit) {
    val f = RoundedCornerShape(12.dp)
    val base = if (forte) mod.clip(f).background(if (ligado) cor else BORDA) else mod.clip(f).background(PAPEL).border(1.dp, BORDA, f)
    Box(base.clickable(ligado, role = Role.Button, onClick = acao).heightIn(min = 50.dp).padding(horizontal = 16.dp, vertical = 10.dp), Alignment.Center) {
        T(s, cor = if (forte) PAPEL else if (ligado) TINTA else SUAVE, forte = true, alinhar = TextAlign.Center)
    }
}

@Composable
fun Escolha(opcoes: List<String>, atual: Int, mod: Modifier = Modifier, mudar: (Int) -> Unit) = Row(mod.fillMaxWidth(), Arrangement.spacedBy(8.dp)) {
    opcoes.forEachIndexed { i, s ->
        val f = RoundedCornerShape(10.dp)
        val on = i == atual
        Box(Modifier.weight(1f).heightIn(min = 48.dp).clip(f).background(if (on) TINTA else PAPEL).border(1.dp, if (on) TINTA else BORDA, f)
            .clickable(role = Role.RadioButton) { mudar(i) }.padding(8.dp), Alignment.Center) { T(s, tam = 15.sp, cor = if (on) PAPEL else TINTA, alinhar = TextAlign.Center) }
    }
}

@Composable
fun Cartao(mod: Modifier = Modifier, acao: (() -> Unit)? = null, dentro: @Composable ColumnScope.() -> Unit) {
    val f = RoundedCornerShape(14.dp)
    Column(mod.fillMaxWidth().clip(f).background(PAPEL).border(1.dp, BORDA, f).then(if (acao != null) Modifier.clickable(onClick = acao) else Modifier).padding(16.dp), content = dentro)
}

/** Texto com **negrito**. */
@Composable
private fun Rico(s: String, mod: Modifier = Modifier) = Text(
    buildAnnotatedString { s.split("**").forEachIndexed { i, x -> if (i % 2 == 1) withStyle(SpanStyle(fontWeight = FontWeight.SemiBold)) { append(x) } else append(x) } },
    mod, TINTA, 17.sp, fontFamily = Fonte.current, lineHeight = 25.sp)

@Composable
fun AppVocal(app: App, fonte: FontFamily) = CompositionLocalProvider(Fonte provides fonte) {
    LaunchedEffect(app) { while (true) withFrameNanos { app.quadro() } }
    Column(Modifier.fillMaxSize().background(FUNDO).systemBarsPadding().imePadding()) {
        app.tique
        app.som.problema?.let { T(it, Modifier.fillMaxWidth().background(VERMELHO).padding(16.dp, 10.dp), 15.sp, PAPEL) }
        when (app.tela) {
            Tela.PERFIS -> Perfis(app)
            Tela.INICIO -> Inicio(app)
            Tela.LICAO -> TelaLicao(app)
            Tela.EXTENSAO -> Extensao(app)
            Tela.AFINADOR -> Afinador(app)
            Tela.AQUECER -> Aquecer(app)
            Tela.AJUSTES -> Ajustes(app)
        }
    }
}

@Composable
fun Cabeca(app: App, titulo: String, direita: @Composable () -> Unit = {}) = Row(Modifier.fillMaxWidth().padding(8.dp, 6.dp, 16.dp, 6.dp), verticalAlignment = Alignment.CenterVertically) {
    Box(Modifier.clip(RoundedCornerShape(10.dp)).clickable(role = Role.Button) { app.voltar() }.heightIn(min = 48.dp).padding(horizontal = 12.dp), Alignment.Center) { T("Voltar", cor = AZUL, forte = true) }
    T(titulo, Modifier.weight(1f).padding(horizontal = 6.dp), 17.sp, forte = true, linhas = 1)
    direita()
}

@Composable
private fun Rolagem(mod: Modifier = Modifier, dentro: @Composable ColumnScope.() -> Unit) =
    Column(mod.fillMaxSize().verticalScroll(rememberScrollState()).padding(16.dp, 8.dp, 16.dp, 24.dp), Arrangement.spacedBy(12.dp), content = dentro)

// ---- Quem vai cantar ----
@Composable
private fun Perfis(app: App) = Rolagem {
    var novo by remember { mutableStateOf(app.lista.isEmpty()) }
    var nome by remember { mutableStateOf("") }
    var voz by remember { mutableStateOf(2) }
    var apagar by remember { mutableStateOf<Perfil?>(null) }
    Spacer(Modifier.height(16.dp))
    T("Voz no Tom", tam = 30.sp, forte = true)
    T("Aprenda a cantar afinado, do zero, com o app ouvindo você.", cor = SUAVE)
    if (app.lista.isNotEmpty()) T("Quem vai cantar?", Modifier.padding(top = 8.dp), 20.sp, forte = true)
    for (x in app.lista) Cartao(acao = { app.entrar(x) }) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(42.dp).clip(CircleShape).background(AZUL), Alignment.Center) { T(x.nome.take(1).uppercase(), cor = PAPEL, forte = true, tam = 18.sp) }
            Column(Modifier.weight(1f).padding(horizontal = 14.dp)) {
                T(x.nome, tam = 18.sp, forte = true, linhas = 1)
                T("${x.melhores.count { it.value >= PASSA }} exercícios feitos", tam = 14.sp, cor = SUAVE)
            }
            Box(Modifier.clip(RoundedCornerShape(8.dp)).clickable { apagar = if (apagar === x) null else x }.heightIn(min = 48.dp).padding(10.dp), Alignment.Center) { T("Apagar", tam = 14.sp, cor = SUAVE) }
        }
        if (apagar === x) {
            T("Apagar ${x.nome} e todo o progresso? Não dá para desfazer.", Modifier.padding(vertical = 10.dp), 15.sp)
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Botao("Manter", Modifier.weight(1f)) { apagar = null }
                Botao("Apagar", Modifier.weight(1f), true, cor = VERMELHO) { app.apagar(x); apagar = null }
            }
        }
    }
    if (!novo) Botao("Adicionar pessoa", Modifier.fillMaxWidth()) { novo = true }
    else Cartao {
        T("Nova pessoa", tam = 18.sp, forte = true)
        T("Nome", Modifier.padding(top = 12.dp, bottom = 6.dp), 15.sp, SUAVE)
        val f = RoundedCornerShape(10.dp)
        BasicTextField(nome, { nome = it.take(30) }, Modifier.fillMaxWidth().clip(f).background(FUNDO).border(1.dp, BORDA, f).padding(14.dp), singleLine = true,
            textStyle = TextStyle(TINTA, 18.sp, fontFamily = Fonte.current), cursorBrush = SolidColor(AZUL), keyboardOptions = KeyboardOptions(KeyboardCapitalization.Words))
        T("Como é sua voz falando?", Modifier.padding(top = 14.dp, bottom = 6.dp), 15.sp, SUAVE)
        Escolha(listOf("Grossa", "Fina", "Não sei"), voz) { voz = it }
        T("É só um ponto de partida. Depois o app mede sua voz.", Modifier.padding(top = 8.dp), 14.sp, SUAVE)
        Botao("Começar", Modifier.fillMaxWidth().padding(top = 14.dp), true, nome.isNotBlank()) { app.criar(nome, voz) }
    }
    T("O som do microfone é analisado na hora, dentro do celular. Nada é gravado nem enviado.", tam = 14.sp, cor = SUAVE)
}

// ---- Início ----
@Composable
private fun Inicio(app: App) = Rolagem {
    app.versao
    val p = app.p
    Row(verticalAlignment = Alignment.CenterVertically) {
        T("Olá, ${p.nome}", Modifier.weight(1f), 26.sp, forte = true, linhas = 1)
        Box(Modifier.clip(RoundedCornerShape(8.dp)).clickable { app.ir(Tela.AJUSTES) }.heightIn(min = 48.dp).padding(8.dp), Alignment.Center) { T("Ajustes", cor = AZUL, forte = true) }
    }
    if (!p.medida) Cartao {
        T("Descubra sua voz", tam = 19.sp, forte = true)
        T("Dois minutos. O app acha sua nota mais grave e a mais aguda e põe os exercícios no seu tom.", Modifier.padding(vertical = 8.dp), cor = SUAVE)
        Botao("Medir minha voz", Modifier.fillMaxWidth(), true) { app.ir(Tela.EXTENSAO) }
    }
    app.seguinte()?.let { l ->
        Cartao {
            T(if (app.feito(l) > 0) "Continue de onde parou" else "Próxima lição", tam = 14.sp, cor = SUAVE)
            T("${l.numero}  ${l.titulo}", Modifier.padding(vertical = 6.dp), 19.sp, forte = true)
            Botao("Abrir lição", Modifier.fillMaxWidth(), p.medida) { app.abrir(l) }
        }
    }
    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
        Botao("Aquecer a voz", Modifier.weight(1f)) { app.ir(Tela.AQUECER) }
        Botao("Afinador", Modifier.weight(1f)) { app.ir(Tela.AFINADOR) }
    }
    for (m in CURRICULO) {
        T("${m.numero}. ${m.titulo}", Modifier.padding(top = 12.dp), 20.sp, forte = true)
        T(m.resumo, tam = 15.sp, cor = SUAVE)
        Cartao {
            m.licoes.forEachIndexed { i, l ->
                val f = app.feito(l)
                Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(8.dp)).clickable { app.abrir(l) }.heightIn(min = 52.dp).padding(vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                    T(l.numero, Modifier.width(38.dp), 15.sp, SUAVE)
                    T(l.titulo, Modifier.weight(1f).padding(end = 10.dp))
                    if (f >= 1f) T("Feita", tam = 14.sp, cor = VERDE, forte = true) else Barra(f, Modifier.width(48.dp))
                }
                if (i < m.licoes.size - 1) Box(Modifier.fillMaxWidth().height(1.dp).background(FUNDO))
            }
        }
    }
    val dias = remember(app.versao) { app.diasSeguidos() }
    if (dias > 1) T("$dias dias seguidos praticando.", cor = SUAVE)
}

@Composable
fun Barra(f: Float, mod: Modifier = Modifier, alto: Dp = 6.dp, cor: Color = AZUL) = Box(mod.height(alto).clip(CircleShape).background(BORDA)) {
    Box(Modifier.fillMaxHeight().fillMaxWidth(f.coerceIn(0f, 1f)).background(cor))
}

// ---- Lição ----
@Composable
private fun TelaLicao(app: App) {
    val x = app.pagina ?: return
    val l = app.licao
    Cabeca(app, if (l != null) "${l.numero}  ${l.titulo}" else x.titulo)
    if (l != null) Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp), Arrangement.spacedBy(5.dp)) {
        app.versao
        l.paginas.forEachIndexed { i, pg ->
            val ok = pg.exercicio && (app.p.melhores[pg.id] ?: 0) >= PASSA
            Box(Modifier.weight(1f).height(28.dp).clickable { app.paginaEm(i) }, Alignment.Center) {
                Box(Modifier.fillMaxWidth().height(if (i == app.indice) 8.dp else 5.dp).clip(CircleShape).background(if (i == app.indice) AZUL else if (ok) VERDE else BORDA))
            }
        }
    }
    when (x.tipo) {
        Tipo.TEXTO -> Leitura(app, x)
        Tipo.QUIZ -> Quiz(app, x)
        Tipo.OUVIDO -> Ouvido(app, x)
        else -> Exercicio(app, x)
    }
}

@Composable
private fun Leitura(app: App, x: Pagina) = Column(Modifier.fillMaxSize()) {
    key(x) {
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(16.dp), Arrangement.spacedBy(14.dp)) {
            T(x.titulo, tam = 25.sp, forte = true)
            for (s in x.texto.lines()) when {
                s.startsWith("* ") -> Row { T("•", Modifier.width(20.dp), 17.sp, AZUL, true); Rico(s.drop(2)) }
                s.startsWith("! ") || s.startsWith("> ") -> {
                    val c = if (s[0] == '!') VERMELHO else VERDE
                    Column(Modifier.fillMaxWidth().clip(RoundedCornerShape(10.dp)).background(c.copy(alpha = 0.09f)).padding(14.dp)) {
                        T(if (s[0] == '!') "Cuidado com a voz" else "Dica", tam = 15.sp, cor = c, forte = true)
                        Rico(s.drop(2), Modifier.padding(top = 4.dp))
                    }
                }
                else -> Rico(s)
            }
        }
    }
    Rodape(app, true)
}

@Composable
fun Rodape(app: App, forte: Boolean) = Row(Modifier.fillMaxWidth().padding(16.dp, 8.dp, 16.dp, 12.dp), Arrangement.spacedBy(10.dp)) {
    val l = app.licao
    if (l == null) { Botao("Outro aquecimento", Modifier.weight(1f), forte) { app.voltar() }; return@Row }
    if (app.indice > 0) Botao("Anterior", Modifier.weight(1f)) { app.paginaEm(app.indice - 1) }
    Botao(if (app.indice + 1 < l.paginas.size) "Próximo" else "Concluir lição", Modifier.weight(1.4f), forte) { app.proxima() }
}

@Composable
private fun Opcao(s: String, estado: Int, acao: () -> Unit) {  // 0 neutra, 1 certa, 2 errada
    val f = RoundedCornerShape(12.dp)
    val c = when (estado) { 1 -> VERDE; 2 -> VERMELHO; else -> BORDA }
    Box(Modifier.fillMaxWidth().clip(f).background(if (estado == 0) PAPEL else c.copy(alpha = 0.10f)).border(if (estado == 0) 1.dp else 2.dp, c, f)
        .clickable(role = Role.Button, onClick = acao).heightIn(min = 54.dp).padding(16.dp, 12.dp), Alignment.CenterStart) { T(s, tam = 17.sp) }
}

@Composable
private fun Quiz(app: App, x: Pagina) = Column(Modifier.fillMaxSize()) {
    Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(16.dp), Arrangement.spacedBy(12.dp)) {
        if (app.modo == Modo.FIM) { Placar(app); Botao("Repetir", Modifier.fillMaxWidth()) { app.repetirQuiz() } }
        else {
            val q = x.perguntas[app.pergunta]
            T("Pergunta ${app.pergunta + 1} de ${x.perguntas.size}", tam = 14.sp, cor = SUAVE)
            T(q.texto, tam = 21.sp, forte = true)
            for (i in app.ordem) Opcao(q.opcoes[i], if (app.respondida < 0) 0 else if (i == 0) 1 else if (i == app.respondida) 2 else 0) { app.responderQuiz(i) }
            if (app.respondida >= 0) Botao("Seguir", Modifier.fillMaxWidth(), true) { app.seguirQuiz() }
        }
    }
    Rodape(app, app.modo == Modo.FIM)
}

@Composable
private fun Ouvido(app: App, x: Pagina) = Column(Modifier.fillMaxSize()) {
    Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(16.dp), Arrangement.spacedBy(12.dp)) {
        T(x.titulo, tam = 23.sp, forte = true)
        val o = app.ouvido
        if (o == null) T(x.texto, cor = SUAVE)
        app.versao
        if (app.modo == Modo.FIM) { Placar(app); Botao("Repetir", Modifier.fillMaxWidth()) { app.comecarOuvido() } }
        else if (o == null) Botao("Começar", Modifier.fillMaxWidth(), true) { app.comecarOuvido() }
        else {
            T("${o.pergunta + 1} de ${o.total}    Certas: ${o.certas}", tam = 15.sp, cor = SUAVE)
            Botao("Ouvir de novo", Modifier.fillMaxWidth()) { app.tocarPar() }
            for ((r, s) in listOf(1 to "Mais aguda", 0 to "Igual", -1 to "Mais grave"))
                Opcao(s, if (o.resposta == null) 0 else if (r == o.correta) 1 else if (r == o.resposta) 2 else 0) { app.responderOuvido(r) }
            if (o.resposta != null) Botao("Seguir", Modifier.fillMaxWidth(), true) { app.seguirOuvido() }
        }
    }
    Rodape(app, app.modo == Modo.FIM)
}

@Composable
fun Placar(app: App) = Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
    T("${app.resultado}%", tam = 32.sp, forte = true, cor = if (app.resultado >= PASSA) VERDE else AMARELO)
    T(app.recado, Modifier.weight(1f).padding(start = 14.dp), 15.sp)
}

// ---- Exercício cantado ----
@Composable
private fun Exercicio(app: App, x: Pagina) = Column(Modifier.fillMaxSize()) {
    val segura = x.tipo == Tipo.SOPRO || x.tipo == Tipo.SUSTENTAR
    val rodando = app.modo != Modo.PARADO && app.modo != Modo.FIM
    Column(Modifier.padding(16.dp, 8.dp, 16.dp, 8.dp)) {
        T(x.titulo, tam = 21.sp, forte = true)
        if (!rodando) T(x.texto, Modifier.padding(top = 2.dp), 15.sp, SUAVE)
    }
    app.tique
    Box(Modifier.weight(1f).fillMaxWidth()) { if (segura) PalcoSustentar(app, x) else PalcoNotas(app) }
    Column(Modifier.fillMaxWidth().padding(16.dp, 10.dp, 16.dp, 0.dp), Arrangement.spacedBy(10.dp)) {
        if (app.modo == Modo.FIM) Placar(app)
        if (rodando) {
            T(aviso(app), Modifier.fillMaxWidth().heightIn(min = 30.dp), 20.sp, corAviso(app), true, TextAlign.Center)
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Botao(if (app.modo == Modo.SUSTENTAR) "Terminar" else "Parar", Modifier.weight(1f), true, cor = TINTA) { if (app.modo == Modo.SUSTENTAR && app.sustentar!!.melhor > 0) app.terminarSustentar() else app.parar() }
                if (app.modo == Modo.ESPERA || (app.modo == Modo.SUSTENTAR && x.alvo)) Botao("Ouvir nota", Modifier.weight(1.2f)) { app.repetirGuia() }
                if (app.modo == Modo.ESPERA) Botao("Pular") { app.pular() }
            }
        } else if (segura) Botao(if (app.modo == Modo.FIM) "Tentar de novo" else "Começar", Modifier.fillMaxWidth(), true) { app.comecarSustentar() }
        else if (x.tipo == Tipo.AQUECER) {
            if (!app.som.fone) T("Sem fone: o piano canta primeiro, você responde. Com fone, ele toca junto.", tam = 14.sp, cor = SUAVE)
            Botao(if (app.modo == Modo.FIM) "Repetir" else "Começar", Modifier.fillMaxWidth(), true) { app.noTempo() }
        } else {
            Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                Botao("Play", Modifier.weight(1.3f), true) { app.play() }
                Botao("No tempo", Modifier.weight(1.2f)) { app.noTempo() }
                Botao("Ouvir", Modifier.weight(1f)) { app.ouvir() }
            }
            if (app.modo != Modo.FIM) T("Play espera você acertar cada nota. No tempo segue sem esperar.", tam = 14.sp, cor = SUAVE)
        }
    }
    Rodape(app, app.modo == Modo.FIM && app.resultado >= PASSA)
}

private fun alvoAtual(app: App) = app.sustentar?.nota ?: app.sessao?.let { it.trecho.alvos.getOrNull(it.nota())?.midi }

/** A leitura mais recente, se a pessoa ainda está cantando. */
fun vozAgora(app: App) = app.voz?.takeIf { app.som.agora() - it.tempo < 0.25 }

private fun aviso(app: App): String {
    val v = vozAgora(app)
    when (app.modo) {
        Modo.OUVIR -> return "Escute"
        Modo.TEMPO -> {
            val s = app.sessao as SessaoTempo
            val pos = s.posicao(app.som.agora())
            if (pos < 0) return "Prepare-se: ${Math.ceil(-pos).toInt()}"
            val a = s.trecho.alvos.getOrNull(s.nota()) ?: return "Fim"
            if (pos < a.ini - 0.6) return if (app.pagina?.tipo == Tipo.AQUECER) "Escute e respire" else "Respire"
            if (pos < a.ini) return "Sua vez"
        }
        Modo.SUSTENTAR -> {
            val s = app.sustentar!!
            if (s.soAr) return if (s.agora > 0) "Isso, continue" else if (s.melhor > 0) "Respire e tente de novo" else "Solte o ar: sss"
            if (s.agora > 0) return "Segure"
            if (s.nota == null) return "Cante uma nota fácil"
        }
        else -> {}
    }
    val alvo = alvoAtual(app) ?: return ""
    if (v == null) {
        val s = app.sessao
        val letra = s?.trecho?.alvos?.getOrNull(s.nota())?.letra ?: ""
        return if (ehGrau(letra) && s!!.trecho.alvos.any { it.letra == "dó" }) "Cante: $letra" else "Cante: ${nomeNota(alvo, app.p.nomes)}"
    }
    val d = desvio(v.midi, alvo) * 100
    val t = app.p.tolerancia
    return when { d < -200 -> "Suba bastante"; d < -t -> "Suba um pouco"; d > 200 -> "Desça bastante"; d > t -> "Desça um pouco"; else -> "Isso, segure" }
}
private fun corAviso(app: App): Color {
    val a = aviso(app)
    return if (a.startsWith("Isso") || a == "Segure") VERDE else if (a.startsWith("Suba") || a.startsWith("Desça")) AMARELO else TINTA
}

// ---- Medir a voz ----
@Composable
private fun Extensao(app: App) = Column(Modifier.fillMaxSize()) {
    Cabeca(app, "Sua voz")
    app.tique
    when (app.etapa) {
        0 -> Rolagem {
            T("Vamos medir sua voz", tam = 25.sp, forte = true)
            Rico("Você vai cantar em \"ah\" e escorregar a voz: primeiro para baixo, depois para cima, como uma sirene bem lenta.")
            Rico("Segure um instante a última nota que sair **sem esforço**. É ela que conta.")
            T("Não force os extremos. Uma medida menor e confortável é melhor que uma grande e apertada.", cor = VERMELHO)
            T("Fique num lugar silencioso, com o celular a um palmo da boca.", cor = SUAVE)
            Botao("Começar pela nota grave", Modifier.fillMaxWidth(), true) { app.medirGrave() }
        }
        1, 2 -> {
            val grave = app.etapa == 1
            Column(Modifier.padding(horizontal = 16.dp)) {
                T(if (grave) "Desça até onde for fácil" else "Agora suba até onde for fácil", tam = 22.sp, forte = true)
                T(if (grave) "Comece numa nota normal e escorregue para o grave." else "Comece numa nota normal e escorregue para o agudo. Pode mudar para uma voz mais fina.", tam = 15.sp, cor = SUAVE)
            }
            Box(Modifier.weight(1f).fillMaxWidth().padding(top = 8.dp)) { PalcoLivre(app) }
            Column(Modifier.padding(16.dp), Arrangement.spacedBy(10.dp)) {
                val n = app.extremo.nota
                T(if (n == null) "Cante e segure" else "Sua nota mais ${if (grave) "grave" else "aguda"}: ${nomeOitava(n)}", Modifier.fillMaxWidth(), 20.sp, if (n == null) TINTA else VERDE, true, TextAlign.Center)
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    Botao("Refazer", Modifier.weight(1f)) { app.refazerExtremo() }
                    Botao(if (grave) "Pronto, agora o agudo" else "Pronto", Modifier.weight(1.6f), true, n != null) { if (grave) app.medirAgudo() else app.concluirExtensao() }
                }
            }
        }
        else -> Rolagem {
            if (app.extensaoValida()) {
                T("De ${nomeOitava(app.achadoGrave)} a ${nomeOitava(app.achadoAgudo)}", tam = 28.sp, forte = true)
                T("São ${app.achadoAgudo - app.achadoGrave} semitons. Os exercícios agora ficam no meio dessa região, sem encostar nos extremos.")
                T("A extensão muda com o treino e até com o dia. Meça de novo daqui a algumas semanas, em Ajustes.", cor = SUAVE)
                Botao("Ir para as lições", Modifier.fillMaxWidth(), true) { app.ir(Tela.INICIO) }
            } else {
                T("Ficou curto demais", tam = 25.sp, forte = true)
                T("As duas notas saíram muito perto uma da outra. Escorregue a voz mais devagar e segure o final de cada lado por um segundo.")
                Botao("Medir de novo", Modifier.fillMaxWidth(), true) { app.medirGrave() }
            }
        }
    }
}

// ---- Afinador livre ----
@Composable
private fun Afinador(app: App) = Column(Modifier.fillMaxSize()) {
    Cabeca(app, "Afinador")
    app.tique
    val v = vozAgora(app)
    Column(Modifier.fillMaxWidth().padding(16.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        val n = v?.let { Math.round(it.midi) }
        val c = if (v == null) 0 else Math.round((v.midi - n!!) * 100)
        T(if (n == null) "Cante uma nota" else nomeNota(n, app.p.nomes), tam = 38.sp, forte = true, cor = if (v == null) SUAVE else if (Math.abs(c) <= 20) VERDE else TINTA)
        T(if (v == null) " " else if (Math.abs(c) <= 20) "Afinado" else if (c < 0) "${-c} cents abaixo" else "$c cents acima", cor = SUAVE)
    }
    Box(Modifier.weight(1f).fillMaxWidth().padding(bottom = 12.dp)) { PalcoLivre(app) }
}

// ---- Aquecimentos ----
@Composable
private fun Aquecer(app: App) = Column(Modifier.fillMaxSize()) {
    Cabeca(app, "Aquecer a voz")
    Rolagem {
        T("Faça os três, nessa ordem, antes de cantar. Leva uns cinco minutos.", cor = SUAVE)
        for (a in AQUECIMENTOS) Cartao(acao = { app.abrirAvulsa(a) }) { T(a.titulo, tam = 18.sp, forte = true); T(a.texto, Modifier.padding(top = 4.dp), 15.sp, SUAVE) }
        T("Se alguma nota apertar, faça mais leve ou pare. Aquecer não deve cansar.", cor = VERMELHO, tam = 15.sp)
    }
}

// ---- Ajustes ----
@Composable
private fun Ajustes(app: App) = Column(Modifier.fillMaxSize()) {
    Cabeca(app, "Ajustes de ${app.p.nome}")
    app.versao
    val p = app.p
    Rolagem {
        T("Precisão da afinação", tam = 18.sp, forte = true)
        Escolha(listOf("Fácil", "Normal", "Exigente"), listOf(50, 35, 20).indexOf(p.tolerancia).coerceAtLeast(0)) { i -> app.ajustar { it.tolerancia = listOf(50, 35, 20)[i] } }
        T("Aceita até ${p.tolerancia} cents de desvio. Meio tom são 100.", tam = 14.sp, cor = SUAVE)
        T("Nomes das notas", Modifier.padding(top = 10.dp), 18.sp, forte = true)
        Escolha(listOf("Dó (C)", "Dó", "C"), p.nomes) { i -> app.ajustar { it.nomes = i } }
        T("No Play, tocar a nota antes", Modifier.padding(top = 10.dp), 18.sp, forte = true)
        Escolha(listOf("Sim", "Não"), if (p.guia) 0 else 1) { i -> app.ajustar { it.guia = i == 0 } }
        T("Sua voz", Modifier.padding(top = 10.dp), 18.sp, forte = true)
        T("${if (p.medida) "Medida" else "Estimada"}: de ${nomeOitava(p.grave)} a ${nomeOitava(p.agudo)}.", cor = SUAVE)
        Botao("Medir de novo", Modifier.fillMaxWidth()) { app.ir(Tela.EXTENSAO) }
        Botao("Trocar de pessoa", Modifier.fillMaxWidth()) { app.ir(Tela.PERFIS) }
        T("Piano: Salamander Grand Piano V3, de Alexander Holm (CC-BY 3.0). Letra: IBM Plex Sans (SIL OFL 1.1).", Modifier.padding(top = 10.dp), 13.sp, SUAVE)
    }
}
