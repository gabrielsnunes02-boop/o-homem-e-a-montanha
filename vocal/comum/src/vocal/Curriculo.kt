package vocal

enum class Tipo { TEXTO, SOPRO, SUSTENTAR, CANTAR, AQUECER, OUVIDO, QUIZ }

class Pergunta(val texto: String, val opcoes: List<String>)  // a primeira opção é a certa

/** [texto]: parágrafos; "* " item, "! " cuidado com a voz, "> " dica. */
class Pagina(
    val tipo: Tipo,
    val titulo: String,
    val texto: String = "",
    val notas: List<Nota> = emptyList(),
    val bpm: Int = 70,
    val meta: Int = 0,            // segundos (sopro, sustentar), questões (ouvido) ou subidas (aquecer)
    val alvo: Boolean = false,    // sustentar: true = nota dada pelo piano; false = nota livre
    val perguntas: List<Pergunta> = emptyList(),
) {
    var id = ""; internal set
    val exercicio get() = tipo != Tipo.TEXTO
}

class Licao(val numero: String, val titulo: String, val paginas: List<Pagina>) {
    init { paginas.forEachIndexed { i, p -> p.id = "$numero/${i + 1}" } }
}
class Modulo(val numero: Int, val titulo: String, val resumo: String, val licoes: List<Licao>)

/** "0:1:mi 2:1:mi -:1 0:2" = semitons:tempos:sílaba; "-" é pausa. */
fun notas(s: String) = s.trim().split(Regex("\\s+")).map { n ->
    val p = n.split(":")
    Nota(if (p[0] == "-") null else p[0].toInt(), p[1].toDouble(), p.getOrElse(2) { "" })
}

private fun texto(titulo: String, t: String) = Pagina(Tipo.TEXTO, titulo, t.trimIndent())

val AQUECIMENTOS = listOf(
    Pagina(Tipo.AQUECER, "Boca fechada", "Faça \"hmm\" com os lábios encostados e os dentes separados. Volume de conversa.", notas("0:1:hm 2:1:hm 4:1:hm 2:1:hm 0:2:hm"), 80, 4).also { it.id = "aq/1" },
    Pagina(Tipo.AQUECER, "Vibração de lábios", "Solte o ar fazendo os lábios vibrarem, \"brrr\", enquanto canta a melodia. Se os lábios pararem, apoie as bochechas com dois dedos.", notas("0:0.5:br 2:0.5 4:0.5 5:0.5 7:1 5:0.5 4:0.5 2:0.5 0:1.5"), 76, 5).also { it.id = "aq/2" },
    Pagina(Tipo.AQUECER, "Cinco notas em \"mi\"", "Sílabas curtas e leves, com o rosto relaxado.", notas("0:0.5:mi 2:0.5:mi 4:0.5:mi 5:0.5:mi 7:1:mi 5:0.5:mi 4:0.5:mi 2:0.5:mi 0:1.5:mi"), 80, 6).also { it.id = "aq/3" },
)

val CURRICULO = listOf(
    Modulo(1, "Respiração e a primeira nota", "Soltar o ar com calma, achar uma nota confortável e segurá-la sem tremer.", listOf(
        Licao("1.1", "O ar vem antes da voz", listOf(
            texto("Como o corpo faz a voz", """
                A voz é ar. Ele sai dos pulmões, passa pelas **pregas vocais** na garganta e faz as duas vibrarem. Boca e rosto dão forma ao som.
                Quem está começando costuma empurrar o ar todo de uma vez. A nota sai forte no início e murcha no fim. O primeiro treino é soltar o ar **devagar e por igual**.
                > Ponha a mão na barriga. Ao puxar o ar, a barriga e as costelas se abrem para os lados. Os ombros ficam quietos.
            """),
            texto("Cuide da sua voz", """
                * Beba água durante o dia, não só na hora de cantar.
                * Pratique de 10 a 15 minutos por vez. Pouco e sempre vale mais que muito num dia só.
                * Cante em volume de conversa. Afinação não depende de força.
                ! Cantar não deve doer. Se arder, apertar ou a voz ficar rouca, pare e descanse. Rouquidão por mais de duas semanas pede uma consulta com o otorrino.
            """),
            Pagina(Tipo.SOPRO, "Solte o ar em \"sss\"", "Puxe o ar em silêncio e solte num \"sss\" contínuo, sempre com a mesma força. Aproxime o celular da boca.", meta = 8),
            Pagina(Tipo.SOPRO, "Um pouco mais longo", "De novo em \"sss\". Comece mais fraco do que da primeira vez: o ar vai durar mais.", meta = 12),
        )),
        Licao("1.2", "Sua primeira nota", listOf(
            texto("A nota confortável", """
                Todo mundo tem uma região onde a voz sai sem esforço, perto do tom em que fala. É nela que você vai começar.
                Diga "hum-hum", como quem concorda com alguém. A altura desse som é quase sempre uma boa **nota de partida**.
                > No app, a linha mostra a altura da sua voz. Linha reta é nota parada. Linha que sobe ou desce é nota escorregando.
            """),
            Pagina(Tipo.SUSTENTAR, "Qualquer nota, bem parada", "Escolha uma nota fácil e segure em \"ah\". O app adota a nota que você começar a cantar.", meta = 4),
            Pagina(Tipo.SUSTENTAR, "A mesma ideia, em \"uh\"", "Segure em \"uh\", com os lábios arredondados. Tente deixar a linha reta.", meta = 6),
        )),
        Licao("1.3", "Nota firme do começo ao fim", listOf(
            texto("Por que a nota cai", """
                Quando o ar vai acabando, a altura costuma cair um pouco. Isso se chama **desafinar para baixo**, e é o desvio mais comum de quem começa.
                Duas coisas ajudam: respirar antes de precisar e gastar menos ar no início da nota.
                > Pense que o fim da nota é mais importante que o começo.
            """),
            Pagina(Tipo.SUSTENTAR, "Oito segundos", "Nota livre, em \"ah\". Se a linha começar a cair, cante mais leve em vez de empurrar.", meta = 8),
            Pagina(Tipo.SUSTENTAR, "Agora a nota é do piano", "Ouça a nota, espere o piano calar e cante a mesma altura. Pode ser na sua oitava.", meta = 4, alvo = true),
            Pagina(Tipo.QUIZ, "Conferindo", perguntas = listOf(
                Pergunta("A linha da sua voz está caindo no fim da nota. O que ajuda?", listOf("Gastar menos ar no começo", "Empurrar mais ar", "Levantar os ombros")),
                Pergunta("Em que volume treinar afinação?", listOf("Volume de conversa", "O mais forte possível", "Sussurrando")),
                Pergunta("A garganta ardeu durante o treino. O que fazer?", listOf("Parar e descansar", "Continuar até acostumar", "Cantar mais agudo")),
            )),
        )),
        Licao("1.4", "Aquecer sem forçar", listOf(
            texto("Para que serve o aquecimento", """
                Aquecer leva a voz aos poucos da fala para o canto. Você começa no meio da sua voz e o piano sobe de **meio em meio tom**, a menor distância entre duas teclas.
                O piano toca um acorde e o desenho. Depois é a sua vez, na mesma altura.
                ! Se uma nota ficar apertada, não insista: faça mais leve ou espere o piano descer.
            """),
            Pagina(Tipo.AQUECER, "Três notas de boca fechada", "Faça \"hmm\" e acompanhe o desenho: sobe duas notas e volta.", notas("0:1:hm 2:1:hm 4:1:hm 2:1:hm 0:2:hm"), 76, 3),
            Pagina(Tipo.SUSTENTAR, "Terminando relaxado", "Uma nota confortável em \"uh\", bem leve.", meta = 8),
        )),
    )),
    Modulo(2, "Afinar uma nota", "Ouvir se um som é mais agudo ou mais grave, corrigir a voz e cantar notas vizinhas.", listOf(
        Licao("2.1", "Mais agudo ou mais grave", listOf(
            texto("Duas palavras que confundem", """
                **Agudo** é o som fino, como o de um passarinho. **Grave** é o som grosso, como o de um trovão. Isso é a **altura** da nota.
                Volume é outra coisa. Uma nota aguda pode ser fraca, e uma grave pode ser forte.
                Quem ouve a diferença consegue corrigir a própria voz. Por isso o ouvido também treina.
            """),
            Pagina(Tipo.OUVIDO, "Qual é a segunda nota?", "O piano toca duas notas. Diga se a segunda é mais aguda, mais grave ou igual.", meta = 8),
            Pagina(Tipo.OUVIDO, "Mais uma rodada", "As distâncias vão diminuindo até meio tom. Cantarole as duas notas antes de responder.", meta = 10),
        )),
        Licao("2.2", "Escutar e repetir", listOf(
            texto("Primeiro ouvir, depois cantar", """
                Afinar é igualar sua voz a uma nota que você **já ouviu por dentro**. O erro comum é cantar antes de escutar.
                O caminho é sempre o mesmo: ouça, imagine a nota em silêncio, cante.
                No **Play**, a música espera por você. O piano toca a nota, você canta, e ela só segue quando sua voz estiver no lugar.
            """),
            Pagina(Tipo.CANTAR, "Uma nota de cada vez", "Cante cada nota em \"nu\". A barra enche enquanto você está afinado.", notas("0:2:nu -:1 0:2:nu -:1 2:2:nu -:1 2:2:nu -:1 0:4:nu"), 66),
            Pagina(Tipo.CANTAR, "Sobe uma, volta", "Repare que a segunda nota é vizinha da primeira. O passo é pequeno.", notas("0:2:nu 2:2:nu 0:2:nu -:1 0:2:nu 2:2:nu 0:3:nu"), 66),
        )),
        Licao("2.3", "Corrigir para cima e para baixo", listOf(
            texto("O que fazer quando está fora", """
                O app mostra uma seta. **Suba** quer dizer que sua voz está mais grave que a nota. **Desça** quer dizer que está mais aguda.
                Corrija escorregando devagar, como uma sirene, até a linha encostar na barra. Quando encaixar, memorize a sensação.
                > Para subir, não cante mais forte. Pense num som mais fino e leve.
            """),
            Pagina(Tipo.SUSTENTAR, "Encontrar e ficar", "Ouça a nota do piano, encontre-a e segure.", meta = 5, alvo = true),
            Pagina(Tipo.CANTAR, "Um salto maior", "Agora a segunda nota está mais longe. Ouça as duas antes de cantar.", notas("0:2:no 4:2:no 0:2:no -:1 4:2:no 0:2:no 4:3:no"), 66),
            Pagina(Tipo.QUIZ, "Conferindo", perguntas = listOf(
                Pergunta("O app diz \"Suba\". Onde está sua voz?", listOf("Mais grave que a nota", "Mais aguda que a nota", "Mais fraca que a nota")),
                Pergunta("O que vem antes de cantar a nota?", listOf("Escutar e imaginar o som", "Puxar o máximo de ar", "Cantar forte para achar")),
                Pergunta("Uma nota aguda é sempre forte?", listOf("Não, altura e volume são coisas diferentes", "Sim, sempre", "Só na voz feminina")),
            )),
        )),
        Licao("2.4", "Três notas que viram melodia", listOf(
            texto("Dó, ré, mi", """
                As três primeiras notas da escala são **dó, ré, mi**. Com elas já dá para cantar melodias inteiras.
                Aqui "dó" é a primeira nota do **seu** tom: o app escolhe a altura que cabe na sua voz. O desenho entre as notas é sempre o mesmo. A letra em cima de cada bloco é a nota real na cifra.
                > Cante o nome das notas. Isso liga o som ao lugar dele na escala, e vai ajudar muito quando você for ler partitura.
            """),
            Pagina(Tipo.CANTAR, "Degraus", "Suba e desça, uma nota por vez.", notas("0:1:dó 2:1:ré 4:2:mi 4:1:mi 2:1:ré 0:2:dó 0:1:dó 2:1:ré 4:1:mi 2:1:ré 0:4:dó"), 72),
            Pagina(Tipo.CANTAR, "Pequena melodia", "Agora há um salto do dó para o mi. Primeiro no Play; depois tente \"No tempo\".", notas("4:1:mi 2:1:ré 0:2:dó 0:1:dó 4:1:mi 2:2:ré 4:1:mi 4:1:mi 2:1:ré 2:1:ré 0:4:dó"), 76),
            Pagina(Tipo.AQUECER, "Subindo de tom", "O mesmo desenho em alturas diferentes. É assim que se ganha segurança em qualquer tom.", notas("0:1:dó 2:1:ré 4:1:mi 2:1:ré 0:2:dó"), 80, 4),
        )),
    )),
)
