/* ============================================================================
 * gantt.c — O ÚNICO lugar onde o gráfico de Gantt é desenhado (req. 2)
 * ----------------------------------------------------------------------------
 * Decisão de projeto (opção A, ver gantt.h): a página web NÃO desenha. Ela
 * pede o SVG ao servidor e exibe. Esta mesma função gera:
 *   - a tela ao vivo (req. 2.3), só com os últimos GANTT_JANELA_TELA ticks;
 *   - o arquivo exportado (req. 2.4), com a simulação inteira.
 * Assim cada regra de desenho abaixo existe uma vez só, e a imagem exportada
 * é idêntica à da tela -- e, gerada no C, indiscutivelmente não é print.
 *
 * A legenda também é desenhada AQUI, dentro do SVG (e não no HTML): assim
 * ela aparece igual na tela e no arquivo exportado.
 *
 * CONVENÇÕES DE DESENHO, todas ditadas pelo requisito 2.1 e 2.5:
 *
 *   EXECUTANDO .......... preenchido com a COR da tarefa; dentro da célula vai
 *                         o número da CPU (requisito geral 3: a visualização
 *                         deve indicar em qual processador a tarefa executa).
 *   PRONTA (na fila) .... AUSÊNCIA de cor — apenas o contorno da célula.
 *   SUSPENSA ............ cor PRETA com preenchimento DIFERENTE do sólido
 *                         usado na execução (aqui: pontilhado).
 *   INATIVA/CONCLUIDA/RECUSADA ... nada desenhado.
 *
 * Eixo Y (requisito 2.5): "a ordem em que as tarefas aparecem no eixo Y deve
 * ser decrescente em relação ao ID" — o MENOR id fica encostado no eixo X
 * (embaixo) e os ids maiores empilham por cima.
 *
 * Os marcadores de evento são derivados COMPARANDO historico[t] com
 * historico[t-1]. Não guardamos uma lista separada de eventos: o histórico já
 * contém a informação, e duplicá-la só criaria duas fontes da verdade.
 * ==========================================================================*/
#include "gantt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Tipos de marcador de evento. O valor de cada um é o número do bit dele no
 * resultado de marca_em (1 << MARCA_x), e a posição nos vetores SIMBOLO,
 * COR_SIMBOLO e CANTO_DX/DY. */
typedef enum {
    MARCA_NENHUMA = 0,
    MARCA_SORTEIO,     /* a tarefa venceu um desempate por sorteio (4.3-5)   */
    MARCA_CHEGADA,     /* nova ativação da tarefa entrou no sistema (2.2)    */
    MARCA_TERMINO,     /* a ativação terminou (2.2)                          */
    MARCA_PRAZO,       /* deadline perdido: é um ERRO e deve aparecer (3.3)  */
    MARCA_RECUSADA,    /* [9.2] reprovada no teste de escalonabilidade (req.
                        * B 3): nunca executa; marcada no tick do ingresso  */
    MARCA_ENTRADA,     /* [9.2] o servidor começou um intervalo ativo (seta
                        * ↓, professor 19/11)                               */
    MARCA_RECARGA      /* [9.2] a capacidade do servidor subiu (PS/DS/SS)    */
} Marca;

/* [9.1] O servidor i está ativo no tick t: alguma aperiódica/esporádica
 * presa a ele (tarefa->servidor == i) está pronta ou executando. Contar a
 * PRONTA mantém o retângulo inteiro quando uma periódica toma a CPU no meio
 * do atendimento (o intervalo ativo do cap. 2.8). Só é chamada para linha
 * de servidor (quem chama confere tipo == TIPO_SERVIDOR). */
static int servidor_ativo(const Simulacao *s, int t, int i)
{
    const Estado *h = &s->historico[t];
    for (int j = 0; j < h->ntarefas; j++)
        if (h->tarefas[j].servidor == i &&
            (h->tarefas[j].estado == EST_PRONTA || h->tarefas[j].estado == EST_EXECUTANDO))
            return 1;
    return 0;
}

/* Descobre os eventos da tarefa `i` no instante `t`, comparando
 * historico[t] com historico[t-1]. Devolve um conjunto de bits (1 << MARCA_x
 * para cada evento): um tick pode ter mais de um (ex.: término e chegada
 * juntos), e TODOS aparecem, cada um no seu canto da célula. */
static int marca_em(const Simulacao *s, int t, int i)
{
    const TCB *agora = &s->historico[t].tarefas[i];
    const TCB *antes = (t > 0) ? &s->historico[t - 1].tarefas[i] : NULL;
    int marcas = 0;
    int ativa = agora->estado == EST_PRONTA || agora->estado == EST_EXECUTANDO ||
                agora->estado == EST_SUSPENSA;

    /* PRAZO (a): a execução em andamento. O X vai no tick em que o prazo
     * dela vence. A passagem de 0 para 1 cobre os outros casos (ex.: uma
     * edição que diminuiu o prazo). */
    if (agora->perdeu_prazo &&
        (agora->deadline_abs == t || antes == NULL || !antes->perdeu_prazo))
        marcas |= 1 << MARCA_PRAZO;

    /* PRAZO (b): execuções ainda na fila. Cada uma vence 'prazo' ticks
     * depois da PRÓPRIA chegada (tcb_chegada_pendente: periódica e
     * esporádica). Sem esta regra, uma tarefa atrasada mostraria um X só,
     * por mais execuções que perdesse. */
    for (int j = 1; j <= agora->pendentes; j++)
        if (tcb_chegada_pendente(agora, j) + agora->prazo == t)
            marcas |= 1 << MARCA_PRAZO;

    if (antes != NULL && agora->ativacoes > antes->ativacoes)
        marcas |= 1 << MARCA_TERMINO;

    /* [9.2] Servidor: ↓ quando começa um intervalo ativo; ↻ quando a
     * capacidade sobe (o BS não tem capacidade, professor 26/11). Ele não
     * ganha o ▲: "ativa" a cada período como uma periódica, mas o que
     * importa nele é a entrada.
     * Demais tarefas, CHEGADA: uma execução nova começou agora, ou chegou e
     * foi para a fila porque a anterior ainda não tinha terminado
     * (pendentes subiu). */
    if (agora->tipo == TIPO_SERVIDOR)
    {
        if (servidor_ativo(s, t, i) && (t == 0 || !servidor_ativo(s, t - 1, i)))
            marcas |= 1 << MARCA_ENTRADA;
        if (antes != NULL && agora->tipo_servidor != SERV_BS &&
            agora->capacidade > antes->capacidade)
            marcas |= 1 << MARCA_RECARGA;
    }
    else if ((ativa && agora->ativacao == t) ||
             (antes != NULL && agora->pendentes > antes->pendentes))
        marcas |= 1 << MARCA_CHEGADA;

    if (agora->sorteada && agora->estado == EST_EXECUTANDO &&
        (antes == NULL || antes->estado != EST_EXECUTANDO))
        marcas |= 1 << MARCA_SORTEIO;

    /* [9.2] RECUSADA: a linha dela fica vazia (nunca executa); o símbolo no
     * tick em que ela entraria mostra que não foi esquecida, foi recusada. */
    if (agora->estado == EST_RECUSADA && agora->ingresso == t)
        marcas |= 1 << MARCA_RECUSADA;
    return marcas;
}

/* Ordem das linhas: índices das tarefas ordenados por id CRESCENTE.
 * linha 0 = menor id = mais próxima do eixo X (requisito 2.5).
 * O id é texto, então "crescente" é a ordem NATURAL de id_comparar (tcb.h):
 * t1, t2, ..., t9, t10. Com strcmp o t10 ficaria entre o t1 e o t2. */
static void ordem_por_id(const Estado *e, int *ordem)
{
    /* Insertion sort que já preenche: o índice i entra no fim e anda para
     * trás enquanto o id da vizinha for maior. Não usa qsort porque a
     * comparação precisa de e->tarefas, e o comparador do qsort não recebe
     * contexto (só por variável global). Os ids são únicos (config.c
     * renomeia o repetido), então não há empate.*/
    for (int i = 0; i < e->ntarefas; i++)
    {
        int j = i;
        while (j > 0 && id_comparar(e->tarefas[ordem[j - 1]].id, e->tarefas[i].id) > 0)
        {
            ordem[j] = ordem[j - 1];
            j--;
        }
        ordem[j] = i;
    }
}

/* ==========================================================================
 *  DESENHO — SVG da tela ao vivo e do arquivo exportado
 * ========================================================================*/

#define CEL_W  14   /* largura de 1 tick, em pixels                          */
#define LIN_H  22   /* altura de uma linha do gráfico                        */
#define MARG_E 120  /* margem esquerda, onde vão os rótulos das linhas: cabe
                     * um id de 15 letras (MAX_ID - 1), alinhado à direita   */
#define MARG_T 50   /* margem superior, para o título                        */
#define LEG_W  110  /* largura de um item da legenda                         */

/* Símbolo de cada marcador, na ordem do enum Marca. São caracteres de texto
 * (UTF-8), não desenhos: o SVG vai com charset=utf-8 e o navegador os
 * desenha com a fonte. */
static const char *const SIMBOLO[] = { "", "★", "▲", "▼", "✖", "⊘", "↓", "↻" };
static const char *const COR_SIMBOLO[] = { "", "#fca311", "black", "black", "red", "#b00020",
                                           "black", "#2a9d8f" };

/* CONTORNO de cada símbolo: o marcador fica por cima do bloco da tarefa,
 * cuja cor vem do arquivo e pode ser qualquer uma; sem contorno, um ▲ preto
 * some sobre uma tarefa escura e um ✖ vermelho sobre uma vermelha.
 * Os escuros ganham contorno branco. A estrela amarela ganha contorno
 * escuro: com contorno branco ela sumiria nas células brancas (pronta) e no
 * fundo do gráfico. */
static const char *const CONTORNO_SIMBOLO[] = { "", "#5a3a00", "white", "white", "white", "white",
                                                "white", "white" };

/* Cor do destaque do sorteio (req. 4.3): a célula sorteada ganha uma borda
 * desta cor, além da estrela. É o evento mais raro do gráfico e o
 * enunciado pede que ele apareça; a borda o torna visível de longe. */
#define COR_SORTEIO "#fca311"

/* Escreve o símbolo do marcador m centrado em (x, y), com o contorno.
 * paint-order="stroke": pinta o contorno ANTES do preenchimento, então ele
 * fica em volta da letra em vez de cobri-la. */
static void simbolo(FILE *f, int x, int y, int m, int tamanho)
{
    fprintf(f, "<text x=\"%d\" y=\"%d\" text-anchor=\"middle\" font-size=\"%d\" "
               "fill=\"%s\" stroke=\"%s\" stroke-width=\"2\" paint-order=\"stroke\">%s</text>\n",
            x, y, tamanho, COR_SIMBOLO[m], CONTORNO_SIMBOLO[m], SIMBOLO[m]);
}

/* Borda de destaque de uma célula sorteada (também usada na legenda). */
static void borda_sorteio(FILE *f, int x, int y, int largura, int altura)
{
    fprintf(f, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" fill=\"none\" "
               "stroke=\"%s\" stroke-width=\"2\"/>\n",
            x, y, largura, altura, COR_SORTEIO);
}

/* Posição de cada marcador dentro da célula (na ordem do enum Marca): um
 * canto para cada, para vários eventos no mesmo tick não se cobrirem.
 *   sorteio: inferior direito    chegada: inferior esquerdo
 *   término: superior esquerdo   prazo:   superior direito
 *   recusada: centro (a linha está vazia, nada a cobrir)
 *   entrada:  na borda esquerda do retângulo, como no esboço do professor
 *             (no meio cobriria o número da CPU)
 *   recarga:  inferior direito
 * As duas do servidor não colidem: ele não tem término, sorteio nem recusa. */
static const int CANTO_DX[] = { 0, CEL_W - 3, 3, 3, CEL_W - 3, CEL_W / 2, 0, CEL_W - 3 };
static const int CANTO_DY[] = { 0, LIN_H - 3, LIN_H - 3, 10, 10, LIN_H / 2 + 4, 9, LIN_H - 3 };

/* Itens da legenda (requisito 2.1). 'marca' != MARCA_NENHUMA desenha o
 * símbolo do marcador em vez da amostra de preenchimento. */
static const struct {
    const char *fill;
    Marca marca;
    const char *texto;
} LEGENDA[] = {
    { "#4a90d9",    MARCA_NENHUMA, "executando" },
    { "none",       MARCA_NENHUMA, "pronta" },
    { "url(#susp)", MARCA_NENHUMA, "suspensa" },
    { "url(#desl)", MARCA_NENHUMA, "CPU desligada" },
    { "#e4e4e4",    MARCA_NENHUMA, "CPU inexistente" },
    { NULL,         MARCA_CHEGADA, "chegada" },
    { NULL,         MARCA_TERMINO, "término" },
    { NULL,         MARCA_PRAZO,   "prazo perdido" },
    { NULL,         MARCA_SORTEIO, "sorteio" },
    { NULL,         MARCA_RECUSADA, "recusada" },
    { NULL,         MARCA_ENTRADA, "entrada servidor" }, /* cabe em LEG_W */
    { NULL,         MARCA_RECARGA, "recarga" },
    /* "servidor ativo" (borda preta grossa) não é amostra nem símbolo: vai
     * como item extra, depois da "troca de algoritmo" (gantt_svg). */
};
#define N_LEGENDA ((int)(sizeof LEGENDA / sizeof LEGENDA[0]))

/* Número da CPU dentro da célula de quem executa (requisito geral 3).
 * Texto preto em cor clara, branco em cor escura (luminância percebida,
 * pesos da ITU-R BT.601). */
static void texto_cpu(FILE *f, int x, int y, const TCB *a, const Estado *h)
{
    int claro = (a->r * 299 + a->g * 587 + a->b * 114) / 1000 > 150;

    if (a->cpu < 0 || a->cpu >= h->ncpus)
        return;
    fprintf(f, "<text x=\"%d\" y=\"%d\" text-anchor=\"middle\" "
               "font-size=\"9\" fill=\"%s\">%d</text>\n",
            x + CEL_W / 2, y + LIN_H / 2 + 3,
            claro ? "black" : "white", h->cpus[a->cpu].id);
}

/* [9.1] Req. B 4: ver no Gantt quando o SERVIDOR executa e quando a
 * aperiódica executa. Esboço do professor (docs/gantt_sugestao_professor.png):
 * na linha do servidor, um retângulo de borda preta em todo o intervalo
 * ativo; dentro dele, as aperiódicas atendidas, cada uma com a sua cor e o
 * número da CPU; seta ↓ na entrada do servidor [9.2].
 * Desenha UMA célula (o tick t) da linha do servidor i. O retângulo sai
 * contínuo porque cada tick ativo desenha só as bordas de cima e de baixo;
 * a esquerda vai no tick em que o intervalo começa e a direita no tick em
 * que ele acaba. A linha do servidor não usa o desenho comum (gantt_svg):
 * esta função é o único desenho dela. */
static void desenhar_servidor(FILE *f, const Simulacao *s, int t, int i,
                              int x, int y)
{
    const Estado *h = &s->historico[t];
    const char *L = "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" "
                    "stroke=\"black\" stroke-width=\"2\"/>\n";
    int comeca, acaba, n = 0, k = 0, alt;

    if (!servidor_ativo(s, t, i))
        return;
    comeca = t == 0 || !servidor_ativo(s, t - 1, i);
    acaba = t + 1 >= s->n_hist || !servidor_ativo(s, t + 1, i);
    fprintf(f, L, x, y + 1, x + CEL_W, y + 1);                 /* em cima  */
    fprintf(f, L, x, y + LIN_H - 1, x + CEL_W, y + LIN_H - 1); /* embaixo  */
    if (comeca)
        fprintf(f, L, x, y + 1, x, y + LIN_H - 1);             /* esquerda */
    if (acaba)
        fprintf(f, L, x + CEL_W, y + 1, x + CEL_W, y + LIN_H - 1); /* direita */

    /* Dentro: as aperiódicas dele que EXECUTAM neste tick, cada uma na sua
     * cor. Com N CPUs podem ser várias ao mesmo tempo (capacidade global,
     * professor 03/12): a altura é dividida entre elas. Pronta não aparece
     * aqui: ela já tem o contorno na própria linha. */
    for (int j = 0; j < h->ntarefas; j++)
        n += h->tarefas[j].servidor == i && h->tarefas[j].estado == EST_EXECUTANDO;
    if (n == 0)
        return;
    alt = (LIN_H - 8) / n; /* 3 px de folga dentro da borda, em cima e embaixo */
    for (int j = 0; j < h->ntarefas; j++)
    {
        const TCB *a = &h->tarefas[j];
        if (a->servidor != i || a->estado != EST_EXECUTANDO)
            continue;
        fprintf(f, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" "
                   "fill=\"#%02X%02X%02X\"/>\n",
                x + 2, y + 4 + k * alt, CEL_W - 4, alt, a->r, a->g, a->b);
        if (n == 1) /* uma só: cabe o número da CPU */
            texto_cpu(f, x, y, a, h);
        k++;
    }
}

/* Uma célula de LIN_H - 4 de altura, com 2 px de folga em cima e embaixo. */
static void celula(FILE *f, int x, int y, const char *fill, const char *contorno)
{
    fprintf(f, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" fill=\"%s\" "
               "stroke=\"%s\" stroke-width=\"0.5\"/>\n",
            x, y + 2, CEL_W, LIN_H - 4, fill, contorno);
}

/* LAYOUT, de cima para baixo:
 *   título
 *   uma linha por CPU (requisito 1.2: CPU desligada aparece hachurada)
 *   uma linha por tarefa, MAIOR id em cima e menor encostado no eixo X (2.5)
 *   eixo X, com o número REAL do tick a cada 5
 *   legenda
 * Coluna de um tick: x = MARG_E + (t - tick_ini) * CEL_W. Subtrair tick_ini
 * é o que faz a janela da tela ao vivo começar na borda do desenho. */
int gantt_svg(const Simulacao *s, FILE *saida, int tick_ini, int tick_fim)
{
    const Estado *e;
    int nt, nc, n_ticks, largura, altura, y_eixo, *ordem;

    if (s->n_hist <= 0 || tick_ini < 0 || tick_ini > tick_fim ||
        tick_fim >= s->n_hist)
        return 0;

    /* As tarefas são as mesmas em todas as fotos do histórico. As CPUs NÃO:
     * o usuário pode ter mudado a quantidade no meio (sim_alterar_cpus), e
     * cada foto guarda o seu ncpus. O gráfico tem uma linha para cada CPU
     * que existiu em algum tick da janela: nc = o MAIOR ncpus. */
    e = &s->historico[tick_fim];
    nt = e->ntarefas;
    nc = 0;
    for (int t = tick_ini; t <= tick_fim; t++)
    {
        if (s->historico[t].ncpus > nc)
            nc = s->historico[t].ncpus;
    }
    ordem = malloc((nt > 0 ? nt : 1) * sizeof *ordem);
    if (ordem == NULL)
        return 0;
    ordem_por_id(e, ordem);

    n_ticks = tick_fim - tick_ini + 1;
    largura = MARG_E + n_ticks * CEL_W + 10;
    /* A legenda precisa caber: os itens do vetor + os dois extras (troca de
     * algoritmo e servidor ativo). */
    if (largura < 10 + (N_LEGENDA + 2) * LEG_W)
        largura = 10 + (N_LEGENDA + 2) * LEG_W;
    y_eixo = MARG_T + (nc + nt) * LIN_H;
    altura = y_eixo + 60; /* números do eixo + legenda */

    /* Cabeçalho, fundo branco e os dois padrões de preenchimento:
     * 'desl' = hachura cinza (CPU desligada), 'susp' = pontilhado preto
     * (SUSPENSA: preta, mas diferente do sólido da execução). */
    fprintf(saida,
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" "
            "font-family=\"sans-serif\" font-size=\"11\">\n"
            "<defs>\n"
            "<pattern id=\"desl\" width=\"4\" height=\"4\" patternUnits=\"userSpaceOnUse\" "
            "patternTransform=\"rotate(45)\"><rect width=\"2\" height=\"4\" fill=\"#999\"/></pattern>\n"
            "<pattern id=\"susp\" width=\"4\" height=\"4\" patternUnits=\"userSpaceOnUse\">"
            "<circle cx=\"2\" cy=\"2\" r=\"1\" fill=\"black\"/></pattern>\n"
            "</defs>\n"
            "<rect width=\"100%%\" height=\"100%%\" fill=\"white\"/>\n"
            "<text x=\"10\" y=\"25\" font-size=\"14\">%s, ticks %d a %d</text>\n",
            largura, altura, s->historico[tick_ini].algoritmo, tick_ini, tick_fim);

    /* Faixa das CPUs: na cor da tarefa que a ocupa, ou hachurada. */
    for (int c = 0; c < nc; c++)
    {
        int y = MARG_T + c * LIN_H;
        fprintf(saida, "<text x=\"%d\" y=\"%d\" text-anchor=\"end\">CPU %d</text>\n",
                MARG_E - 8, y + LIN_H / 2 + 4, c); /* id da CPU = posição */
        for (int t = tick_ini; t <= tick_fim; t++)
        {
            const Estado *h = &s->historico[t];
            int x = MARG_E + (t - tick_ini) * CEL_W;
            int idx;
            char cor[8];
            /* Neste tick o sistema tinha menos CPUs: esta não existia.
             * Célula cinza claro, diferente da hachura de "desligada"
             * (existia, mas sem tarefa). O teste vem ANTES de ler
             * h->cpus[c]: ler além de h->ncpus seria sair do vetor. */
            if (c >= h->ncpus)
            {
                celula(saida, x, y, "#e4e4e4", "#e4e4e4");
                continue;
            }
            idx = h->cpus[c].tarefa;
            if (idx < 0)
            {
                celula(saida, x, y, "url(#desl)", "#ccc");
                continue;
            }
            snprintf(cor, sizeof cor, "#%02X%02X%02X",
                     h->tarefas[idx].r, h->tarefas[idx].g, h->tarefas[idx].b);
            celula(saida, x, y, cor, "#ccc");
        }
    }

    /* Tarefas: linha k = k-ésimo menor id, contada de baixo para cima. */
    for (int k = 0; k < nt; k++)
    {
        int i = ordem[k];
        int y = MARG_T + (nc + nt - 1 - k) * LIN_H;
        /* Rótulo da linha = o id como está no arquivo ("t06"). Se o id
         * começa com número ("6", como nos arquivos do Projeto A), ganha um
         * "T" na frente, para não parecer um valor do eixo. Não precisa de
         * escape: o config.c só aceita letras, números, '_' e '-'. */
        fprintf(saida, "<text x=\"%d\" y=\"%d\" text-anchor=\"end\">%s%s</text>\n",
                MARG_E - 8, y + LIN_H / 2 + 4,
                (e->tarefas[i].id[0] >= '0' && e->tarefas[i].id[0] <= '9') ? "T" : "",
                e->tarefas[i].id);
        for (int t = tick_ini; t <= tick_fim; t++)
        {
            const Estado *h = &s->historico[t];
            const TCB *tc = &h->tarefas[i];
            int x = MARG_E + (t - tick_ini) * CEL_W;
            int marcas = marca_em(s, t, i);
            /* [9.1] O servidor tem desenho próprio: retângulo de borda
             * preta com as aperiódicas atendidas dentro. */
            if (tc->tipo == TIPO_SERVIDOR)
                desenhar_servidor(saida, s, t, i, x, y);
            else if (tc->estado == EST_EXECUTANDO)
            {
                char cor[8];
                snprintf(cor, sizeof cor, "#%02X%02X%02X", tc->r, tc->g, tc->b);
                celula(saida, x, y, cor, "#555");
                texto_cpu(saida, x, y, tc, h);
            }
            else if (tc->estado == EST_PRONTA)
                celula(saida, x, y, "none", "#555");
            else if (tc->estado == EST_SUSPENSA)
                celula(saida, x, y, "url(#susp)", "black");
            /* INATIVA/CONCLUIDA/RECUSADA: célula vazia (a RECUSADA ganha
             * o ⊘ no ingresso, marca_em). */

            /* Sorteio: a borda vem ANTES dos símbolos, para eles ficarem
             * por cima dela. Mesma posição e tamanho da célula. */
            if (marcas & (1 << MARCA_SORTEIO))
                borda_sorteio(saida, x, y + 2, CEL_W, LIN_H - 4);
            for (int m = MARCA_SORTEIO; m <= MARCA_RECARGA; m++)
                if (marcas & (1 << m))
                    simbolo(saida, x + CANTO_DX[m], y + CANTO_DY[m], m, 8);
        }
    }
    free(ordem);

    /* Eixo X e o número REAL do tick (t, não t - tick_ini) a cada 5. */
    fprintf(saida, "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" stroke=\"black\"/>\n",
            MARG_E, y_eixo, MARG_E + n_ticks * CEL_W, y_eixo);
    for (int t = tick_ini; t <= tick_fim; t++)
        if (t % 5 == 0)
            fprintf(saida, "<text x=\"%d\" y=\"%d\" text-anchor=\"middle\">%d</text>\n",
                    MARG_E + (t - tick_ini) * CEL_W + CEL_W / 2, y_eixo + 14, t);

    /* Troca de algoritmo (req. 3.1): onde o nome muda de uma foto para a
     * seguinte. A foto t já diz o algoritmo novo, mas as CPUs do tick t foram
     * distribuídas pelo antigo; por isso a linha fica na borda DIREITA do tick
     * t: à esquerda dela, algoritmo antigo; à direita, o novo. */
    for (int t = (tick_ini > 0 ? tick_ini : 1); t <= tick_fim; t++)
    {
        if (strcmp(s->historico[t].algoritmo, s->historico[t - 1].algoritmo) == 0)
            continue;
        int x = MARG_E + (t - tick_ini + 1) * CEL_W;
        fprintf(saida, "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" "
                       "stroke=\"#c00\" stroke-width=\"1.5\" stroke-dasharray=\"4 3\"/>\n",
                x, MARG_T - 4, x, y_eixo);
        fprintf(saida, "<text x=\"%d\" y=\"%d\" fill=\"#c00\" font-size=\"10\">%s</text>\n",
                x + 3, MARG_T - 6, s->historico[t].algoritmo);
    }

    /* Legenda (obrigatória), dentro do SVG para sair igual na tela e no
     * arquivo exportado. */
    for (int k = 0; k < N_LEGENDA; k++)
    {
        int x = 10 + k * LEG_W, y = y_eixo + 28;
        if (LEGENDA[k].marca == MARCA_NENHUMA)
            fprintf(saida, "<rect x=\"%d\" y=\"%d\" width=\"12\" height=\"12\" "
                           "fill=\"%s\" stroke=\"#555\"/>\n",
                    x, y, LEGENDA[k].fill);
        else
        {
            /* Na legenda, o sorteio aparece como no gráfico: a célula com a
             * borda de destaque e a estrela dentro. */
            if (LEGENDA[k].marca == MARCA_SORTEIO)
                borda_sorteio(saida, x, y, 12, 12);
            simbolo(saida, x + 6, y + 10, LEGENDA[k].marca, 11);
        }
        fprintf(saida, "<text x=\"%d\" y=\"%d\">%s</text>\n", x + 17, y + 10, LEGENDA[k].texto);
    }

    /* Itens extras da legenda, fora do vetor LEGENDA (e do laço acima)
     * porque não são preenchimento nem símbolo. Vão nas posições seguintes à
     * do último item do vetor.
     * [9.2] "servidor ativo": a borda preta grossa do retângulo do servidor
     * (desenhar_servidor). Depois, a linha da troca de algoritmo, por
     * último: o texto dela passa um pouco da largura de um item, e no fim
     * não cobre nenhum vizinho. */
    {
        int x = 10 + N_LEGENDA * LEG_W, y = y_eixo + 28;
        fprintf(saida, "<rect x=\"%d\" y=\"%d\" width=\"12\" height=\"12\" fill=\"none\" "
                       "stroke=\"black\" stroke-width=\"2\"/>\n",
                x, y);
        fprintf(saida, "<text x=\"%d\" y=\"%d\">servidor ativo</text>\n", x + 17, y + 10);
        x += LEG_W;
        fprintf(saida, "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" "
                       "stroke=\"#c00\" stroke-width=\"1.5\" stroke-dasharray=\"4 3\"/>\n",
                x + 6, y, x + 6, y + 12);
        fprintf(saida, "<text x=\"%d\" y=\"%d\">troca de algoritmo</text>\n",
                x + 17, y + 10);
    }

    fprintf(saida, "</svg>\n");
    return 1;
}
