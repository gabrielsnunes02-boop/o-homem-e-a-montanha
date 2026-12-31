package vocal

import java.io.File

class Perfil(val arquivo: File) {
    var nome = ""
    var grave = 48
    var agudo = 65
    var medida = false          // a extensão foi medida (e não só estimada)
    var tolerancia = 50         // cents
    var nomes = 0               // 0 Dó (C), 1 Dó, 2 C
    var guia = true             // o piano toca a nota antes
    val melhores = HashMap<String, Int>()
    val dias = HashSet<Long>()

    fun registrar(id: String, percentual: Int, dia: Long) {
        melhores[id] = maxOf(melhores[id] ?: 0, percentual)
        dias.add(dia)
        gravar()
    }
    fun sequencia(hoje: Long): Int {
        var d = if (hoje in dias) hoje else hoje - 1
        var n = 0
        while (d in dias) { n++; d-- }
        return n
    }
    fun gravar() {
        val t = buildString {
            appendLine("nome=$nome"); appendLine("grave=$grave"); appendLine("agudo=$agudo"); appendLine("medida=$medida")
            appendLine("tolerancia=$tolerancia"); appendLine("nomes=$nomes"); appendLine("guia=$guia")
            appendLine("dias=${dias.sorted().joinToString(",")}")
            for ((k, v) in melhores.toSortedMap()) appendLine("ex.$k=$v")
        }
        // Grava ao lado e troca: uma queda no meio não perde o progresso.
        val novo = File(arquivo.path + ".novo")
        arquivo.parentFile?.mkdirs()
        novo.writeText(t)
        if (!novo.renameTo(arquivo)) { arquivo.writeText(t); novo.delete() }
    }

    companion object {
        fun ler(f: File) = Perfil(f).apply {
            for (l in f.readLines()) {
                val k = l.substringBefore('=')
                val v = l.substringAfter('=', "")
                when {
                    k == "nome" -> nome = v
                    k == "grave" -> grave = v.toIntOrNull()?.coerceIn(30, 80) ?: grave
                    k == "agudo" -> agudo = v.toIntOrNull()?.coerceIn(36, 96) ?: agudo
                    k == "medida" -> medida = v == "true"
                    k == "tolerancia" -> tolerancia = v.toIntOrNull()?.coerceIn(10, 100) ?: tolerancia
                    k == "nomes" -> nomes = v.toIntOrNull()?.coerceIn(0, 2) ?: 0
                    k == "guia" -> guia = v == "true"
                    k == "dias" -> v.split(',').mapNotNullTo(dias) { it.toLongOrNull() }
                    k.startsWith("ex.") -> v.toIntOrNull()?.let { melhores[k.drop(3)] = it }
                }
            }
            if (agudo < grave + 7) agudo = grave + 7
        }
    }
}

class Perfis(private val pasta: File) {
    fun lista() = (pasta.listFiles { f -> f.name.endsWith(".perfil") } ?: emptyArray())
        .mapNotNull { runCatching { Perfil.ler(it) }.getOrNull() }.sortedBy { it.nome.lowercase() }

    fun criar(nome: String, voz: Int): Perfil {
        var i = 1
        while (File(pasta, "$i.perfil").exists()) i++
        return Perfil(File(pasta, "$i.perfil")).apply {
            this.nome = nome.replace('\n', ' ').trim().take(30)
            // Estimativa prudente até a pessoa medir a extensão: 0 grave, 1 aguda, 2 não sei.
            grave = intArrayOf(45, 55, 50)[voz]
            agudo = grave + 17
            gravar()
        }
    }
    fun apagar(p: Perfil) { p.arquivo.delete() }
}

private val SOLFEJO = listOf("Dó", "Dó♯", "Ré", "Mi♭", "Mi", "Fá", "Fá♯", "Sol", "Lá♭", "Lá", "Si♭", "Si")
private val CIFRA = listOf("C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B")

fun nomeNota(midi: Int, modo: Int): String {
    val i = Math.floorMod(midi, 12)
    return when (modo) { 0 -> "${SOLFEJO[i]} (${CIFRA[i]})"; 1 -> SOLFEJO[i]; else -> CIFRA[i] }
}
fun nomeCurto(midi: Int, modo: Int) = nomeNota(midi, if (modo == 2) 2 else 1)
/** A letra é um grau cantado (dó, ré, mi do tom da pessoa)? Então o nome fixo da nota só confundiria. */
fun ehGrau(letra: String) = letra in setOf("dó", "ré", "mi", "fá", "sol", "lá", "si")
/** Com oitava, para a extensão da voz: Lá2 (A2). O dó central é o 4. */
fun nomeOitava(midi: Int): String {
    val o = Math.floorDiv(midi, 12) - 1
    return "${SOLFEJO[Math.floorMod(midi, 12)]}$o"
}
