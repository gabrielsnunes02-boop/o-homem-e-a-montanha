# Formato das lições

Texto UTF-8, uma `chave: valor` por linha. Linha começada por `#` é comentário.
Valide sempre: `/tmp/validar conteudo/*.txt` (compilado de `tests/validar.cpp`).

```
modulo: 1 | A pauta e o Dó central | Resumo de uma frase
licao: 1.1 | Título da lição
```

## Página de explicação
```
pagina: Título curto
p: Parágrafo. Aceita **negrito**.
item: Um item de lista.
dica: Conselho prático de estudo (caixa destacada).
ponte: Liga o assunto ao que quem toca por cifra já sabe (caixa destacada).
partitura: Legenda do exemplo (o aluno pode ouvir)
...
fim
```

## Exercícios (toda página de exercício tem `instrucao:`)
```
exercicio: tocar | Título          -> toca a partitura (esperando ou no tempo)
instrucao: O que fazer.
partitura:
...
fim

exercicio: ritmo | Título          -> só o ritmo conta, em qualquer tecla. Escreva todas as notas como B4.
instrucao: ...
partitura:
...
fim

exercicio: sorteio | Título        -> cartões sorteados: lê e toca
instrucao: ...
clave: sol                         (sol, fa ou duas)
itens: C4 D4 E4 C4+E4+G4:C         (nota, ou acorde com +; ":C" é a cifra opcional)
tom: G                             (opcional: mostra a armadura)
quantidade: 20                     (5 a 60)
ajuda: sim                         (opcional: mostra o nome e a tecla; só na primeira vez que a nota aparece)

exercicio: quiz | Título
instrucao: ...
pergunta: Texto?
certa: Resposta certa
errada: Outra
errada: Outra
(pode haver uma partitura logo depois da pergunta, e várias perguntas)

exercicio: leitura | Título        -> música inédita gerada na hora
instrucao: ...
nivel: 3                           (1 a 8)
```

## Partitura
```
clave: duas          (sol, fa ou duas)
tom: G               (maior "G", "Bb"; menor "Em"; padrão C)
compasso: 3/4        (padrão 4/4; também 2/4, 6/8, 12/8...)
bpm: 72              (sempre contado em semínimas)
anacruse: 1          (opcional: semínimas do compasso incompleto inicial)
swing: sim           (opcional)
md: C4q D4q E4h | F4w
me: C3w | F3w
fim
```
Mais de uma linha `md:`/`me:` continua a anterior (cada linha termina num fim de compasso).

Nota: `ALTURA DURAÇÃO [.] [t] [~] [_dedo]`, tudo junto.
- Altura: `C4` é o dó central; `F#4`, `Bb3`. Escreva SEMPRE a alteração real, mesmo que esteja na
  armadura (em Sol maior o fá é `F#4`); a tela decide se desenha o acidente.
- Acorde: `C4+E4+G4q`. Pausa: `rq`.
- Duração: `w` semibreve, `h` mínima, `q` semínima, `e` colcheia, `s` semicolcheia. `.` pontuada.
- `t` tercina (`C4et D4et E4et` = 1 tempo). `~` liga à próxima nota (igual). `_1` dedo.
- Cifra: `"Am7" A3q` (entre aspas, antes da nota).
- `|` separa compassos. Todo compasso tem que fechar.
