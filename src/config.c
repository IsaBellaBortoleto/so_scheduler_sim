/* ============================================================================
 * config.c — leitura do arquivo de configuração (requisito 3.3)
 *
 * FORMATO
 *   1ª linha útil : algoritmo;quantum;qtde_cpus
 *   demais linhas : id;cor;ingresso;duracao;periodo;prazo;lista_eventos
 *
 * RESUMO
 *  - Recebe o TEXTO do arquivo, não um caminho. Quem escolhe o arquivo é o
 *    seletor da página, então funciona de qualquer lugar, inclusive do
 *    pendrive (req. 3.3.4). O C nunca abre arquivo.
 *  - Erro REPROVA o arquivo; aviso não. Todos os erros saem de uma vez, com
 *    o número da linha (req. 3.3.6).
 *  - Arquivo de outra máquina: aceita BOM e quebras do Windows (CRLF).
 *
 * ONDE CADA REGRA DO ENUNCIADO É TRATADA
 *   3.2   valores padrão ................. campo vazio em campo_int/campo_cor
 *   3.3.1 sem limite de tarefas .......... vetor que dobra (realloc)
 *   3.3.2 maiúsculas/minúsculas .......... str_igual_ci, str_maiuscula
 *   3.3.3 ';' final opcional ............. split_campos
 *   3.3.6 espaços e linhas em branco ..... trim
 *   B 1.2 período 0 ..................... tarefa APERIÓDICA
 *   B 1.3 período < 0 ................... tarefa ESPORÁDICA: lista de eventos
 *                                         e intervalo mínimo (ler_lista_eventos,
 *                                         intervalo_minimo_ok)
 *
 *   período vazio ...... padrão 0 = aperiódica, com aviso
 *   prazo vazio ou 0 ... periódica: vale o período (o 0 escrito gera aviso)
 *   quantum 0 .......... sem limite de quantum
 *   lista de eventos ... guardada inteira; na esporádica vira instantes[]
 * ==========================================================================*/
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>

/* ------------------------------ diagnósticos ----------------------------- */

/* Parte comum de diag_erro e diag_aviso: grava a mensagem em lista[*n]. */
static void diag_add(char lista[][MAX_DIAG_TXT], int *n, const char *fmt, va_list args)
{
    /* A lista tem tamanho fixo (MAX_DIAG). Cheia, as mensagens seguintes
     * são ignoradas: o usuário já tem muito o que corrigir. */
    if (*n >= MAX_DIAG)
        return;
    /* vsnprintf e não vsprintf: escreve no máximo MAX_DIAG_TXT bytes, então
     * uma mensagem longa é cortada em vez de passar do fim da linha. */
    vsnprintf(lista[*n], MAX_DIAG_TXT, fmt, args);
    (*n)++;
}

/* Acrescenta uma mensagem de ERRO à lista, formatada como no printf:
 *     diag_erro(d, "linha %d: quantum invalido \"%s\"", n, txt);
 * Erro reprova o arquivo. */
void diag_erro(Diagnostico *d, const char *fmt, ...)
{
    /* O '...' recebe os valores do formato, como no printf. va_start começa
     * a lê-los logo depois de 'fmt'; diag_add os repassa ao vsnprintf. */
    va_list args;
    va_start(args, fmt);
    diag_add(d->erros, &d->n_erros, fmt, args);
    /* Todo va_start precisa de um va_end, que encerra a leitura. */
    va_end(args);
}

/* Igual a diag_erro, mas na lista de AVISOS. Aviso NÃO reprova o arquivo:
 * é algo que o usuário precisa saber e que a simulação contorna sozinha
 * (ex.: esporádica que viola o intervalo mínimo, ignorada; req. B 1.3). */
void diag_aviso(Diagnostico *d, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    diag_add(d->avisos, &d->n_avisos, fmt, args);
    va_end(args);
}

/* ------------------------------ utilitários ------------------------------ */

/* Compara dois textos sem diferenciar maiúsculas: "rm" == "RM" (req. 3.3.2).
 * Devolve 1 se iguais, 0 se diferentes (o contrário do strcmp). */
int str_igual_ci(const char *a, const char *b)
{
    /* NULL não é igual a nada (nem a outro NULL), e não pode ser lido. */
    if (a == NULL || b == NULL)
    {
        return 0;
    }
    /* Compara letra a letra até uma das duas acabar. */
    while (*a && *b)
    {
        /* O cast para unsigned char é obrigatório: um byte de letra
         * acentuada vira número negativo num char, e tolower com número
         * negativo é comportamento indefinido em C. */
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
        {
            return 0;
        }

        a++;
        b++;
    }
    /* Iguais só se as DUAS acabaram juntas: "RM" e "RMS" param no 'S'. */
    return *a == *b;
}

/* Tira espaços, tabs e '\r' do começo e do fim (req. 3.3.6). Não copia
 * nada: corta o fim com '\0' e devolve um ponteiro para o começo de verdade.
 *
 * USE O RETORNO: linha = trim(linha). Texto só de espaços devolve "", e é
 * assim que uma linha em branco é pulada sem virar erro.
 *
 * O '\r' é o que sobra no fim das linhas de arquivos do Windows: tirá-lo
 * aqui é o que faz o parser aceitar CRLF.
 *
 * Aparar a linha não apara os campos: em " 1 ; 5 " sobram "1 " e " 5" depois
 * do split. Por isso o trim é chamado de novo em CADA campo. */
char *trim(char *s)
{
    /* Fim primeiro: anda de trás para frente trocando cada espaço por '\0'.
     * O tam > 0 vem antes para nunca ler s[-1] numa string vazia. */
    int tam = strlen(s);

    while (tam > 0 && isspace((unsigned char)s[tam - 1]))
    {
        s[tam - 1] = '\0';
        tam--;
    }

    /* Início: avança o ponteiro até o primeiro caractere que não é espaço.
     * Nada é apagado; quem chama passa a usar este ponteiro. */
    char *inicio = s;

    while (*inicio && isspace((unsigned char)*inicio))
    {
        inicio++;
    }

    return inicio;
}

/* Converte o texto para maiúsculas, no próprio lugar (req. 3.3.2: "rm",
 * "Rm" e "RM" são o mesmo algoritmo). NULL é ignorado.
 * Só letras ASCII mudam; bytes de letras acentuadas em UTF-8 ficam como
 * estão. O cast para unsigned char é pelo mesmo motivo do str_igual_ci. */
void str_maiuscula(char *s)
{
    if (s == NULL)
        return;
    /* O '\0' do fim do texto vale 0 (falso): o laço para nele. */
    while (*s)
    {
        *s = toupper((unsigned char)*s);
        s++;
    }
}

/* Quebra a linha nos ';'. Não copia nada: troca cada ';' por '\0' e guarda em
 * `campos` um ponteiro para o começo de cada pedaço. Devolve quantos achou.
 *
 * Por que NÃO strtok: ele junta separadores seguidos, e "1;;5" viraria dois
 * campos. O vazio do MEIO precisa existir: significa "use o valor padrão"
 * (req. 3.2). Se sumisse, os campos seguintes andariam uma casa.
 *
 * O vazio do FIM é descartado: é só o resto depois de um ';' final, que o
 * enunciado manda aceitar (req. 3.3.3). */
static int split_campos(char *linha, char *campos[], int max)
{
    int n = 0;

    /* 'linha' aponta sempre para o começo do próximo campo.
     * O n < max impede escrever além do fim de campos[]. */
    while (n < max)
    {
        /* O ÚLTIMO campo permitido não é cortado: fica com o resto da linha
         * inteiro, com os ';' que tiver (é a lista de eventos). */
        char *sep = (n == max - 1) ? NULL : strchr(linha, ';');

        if (sep == NULL)
        {
            /* Não há mais ';': o resto é o último campo. Se ele é vazio,
             * a linha terminava em ';' (ex.: "1;5;") e não há campo ali.
             * Um vazio no meio ("1;;5") já foi guardado antes. */
            if (*linha != '\0')
                campos[n++] = linha;

            break;
        }
        /* Troca o ';' por '\0': o pedaço até aqui vira um texto separado,
         * sem precisar copiar (campos[] só guarda onde cada um começa). */
        *sep = '\0';
        campos[n++] = linha;
        /* O próximo campo começa logo depois do ';'. */
        linha = sep + 1;
    }
    return n;
}

/* Converte 'txt' em inteiro. Devolve 1 se o texto INTEIRO é um número
 * ("12"), 0 se não é ("abc", "", "12x") ou não cabe num int
 * ("99999999999"). Usada aqui (campo_int) e na edição de tarefas (kernel.c).
 * strtol e não atoi: o atoi transforma "abc" em 0 sem avisar. */
int ler_inteiro(const char *txt, int *saida)
{
    /* O strtol diz em 'fim' onde parou de ler. */
    char *fim;
    long valor;

    /* O errno só é escrito quando há erro: zerado antes, um ERANGE depois
     * é com certeza deste strtol. */
    errno = 0;
    valor = strtol(txt, &fim, 10);

    /* fim == txt: nenhum dígito foi lido.
     * *fim != '\0': sobrou texto depois do número.
     * ERANGE/limites: número grande demais. */
    if (fim == txt || *fim != '\0' ||
        errno == ERANGE || valor < INT_MIN || valor > INT_MAX)
        return 0;

    *saida = (int)valor;
    return 1;
}

/* Converte "F0E0D0" em três componentes RGB.
 * Requisito 3.3: "cor é cor que identifica a execução da tarefa no formato
 * RGB em Hexadecimal, p.ex. 'F0E0D0' indica Red=F0, Green=E0, Blue=D0".
 * Campo vazio ou inválido devolve 0: quem chama usa cor_livre (req. 3.2). */
static int campo_cor(const char *txt, TCB *t)
{
    unsigned int r, g, b;

    /* '#' na frente é aceito, mas não exigido: quem está acostumado com
     * cores de páginas web costuma escrever "#F0E0D0". */
    if (*txt == '#')
        txt++;

    /* A cor deve ter exatamente 6 dígitos hexadecimais (0-9, A-F). */
    if (strlen(txt) != 6)
        return 0;

    for (int i = 0; i < 6; i++)
    {
        if (!isxdigit((unsigned char)txt[i]))
            return 0;
    }

    /* Exemplo: F0E0D0 -> F0, E0, D0. */
    sscanf(txt, "%2x%2x%2x", &r, &g, &b);
    /* O sscanf precisa de unsigned int, mas o TCB guarda cada cor em 1 byte.
     * A conversão é segura: com 2 dígitos hexadecimais o maior valor é FF
     * (255), que cabe em 1 byte. */
    t->r = (unsigned char)r;
    t->g = (unsigned char)g;
    t->b = (unsigned char)b;

    return 1;
}

/* Req. 2.1: no Gantt cada tarefa executa com a SUA cor. Antes, toda tarefa
 * sem cor (ou com cor inválida) ficava com o mesmo azul, e não dava para
 * distinguir uma da outra. Agora recebe a 1ª cor da paleta que nenhuma
 * tarefa anterior usa; a 1ª é o azul padrão (3.2), então quem tem uma
 * tarefa só não vê diferença. Sem preto (é a cor da SUSPENSA). Com a paleta
 * toda usada, repete pela ordem. Cor ESCRITA repetida fica: é escolha do
 * usuário (os arquivos de 50 e 200 tarefas repetem de propósito). */
static const unsigned char PALETA[][3] = {
    {PADRAO_COR_R, PADRAO_COR_G, PADRAO_COR_B},
    {0xE6, 0x39, 0x46}, {0x2A, 0x9D, 0x8F}, {0xF4, 0xA2, 0x61}, {0x9B, 0x5D, 0xE5},
    {0x84, 0xCC, 0x16}, {0xEC, 0x48, 0x99}, {0xFA, 0xCC, 0x15}, {0x8D, 0x6E, 0x63},
    {0x6B, 0x72, 0x80}, {0x06, 0xB6, 0xD4}, {0x1E, 0x3A, 0x8A},
};
#define N_PALETA ((int)(sizeof PALETA / sizeof *PALETA))

static void cor_livre(const Estado *e, TCB *t)
{
    int k, i;

    for (k = 0; k < N_PALETA; k++)
    {
        for (i = 0; i < e->ntarefas; i++)
        {
            const TCB *o = &e->tarefas[i];
            if (o->r == PALETA[k][0] && o->g == PALETA[k][1] && o->b == PALETA[k][2])
                break;
        }
        if (i == e->ntarefas)
            break;
    }
    if (k == N_PALETA)
        k = e->ntarefas % N_PALETA;
    t->r = PALETA[k][0];
    t->g = PALETA[k][1];
    t->b = PALETA[k][2];
}

/* ----------------------------- carga principal --------------------------- */

/* id;cor;ingresso;duracao;periodo;prazo;lista_eventos
 * O 7º campo é a lista de eventos e fica com TODO o resto da linha (ver
 * split_campos), então nenhum evento é perdido. */
#define MAX_CAMPOS 7

/* Acha a POSIÇÃO de uma tarefa no vetor a partir do ID que o usuário vê.
 * São coisas diferentes: o ID é o TEXTO do arquivo ("t06", "7"...), a
 * posição é 0, 1, 2... Dentro do núcleo tudo anda pela posição (CPU.tarefa,
 * candidatos do escalonador); o id só aparece na entrada (arquivo, edição)
 * e na saída (JSON, Gantt). Devolve -1 se o ID não existe.
 * str_igual_ci: "T06" acha "t06" (req. 3.3.2). Busca simples, uma por uma:
 * com ~190 tarefas, não vale nada mais elaborado. Usada aqui para achar id
 * repetido e no kernel.c para a edição manual. */
int indice_por_id(const Estado *e, const char *id)
{
    for (int i = 0; i < e->ntarefas; i++)
        if (str_igual_ci(e->tarefas[i].id, id))
            return i;
    return -1;
}

/* Converte o texto de um campo em número, que tem que ser um inteiro
 * >= minimo. Campo vazio => devolve 'padrao', sem aviso (req. 3.2).
 * Valor inválido NÃO recusa o arquivo (req. 3.3.7; os arquivos de teste do
 * professor têm erros de propósito): vira AVISO e usa o padrão, ou o
 * mínimo se o padrão estiver abaixo dele (duração: padrão 0, mínimo 1).
 * A mensagem diz a linha, o campo, o que foi lido, o que era esperado e o
 * valor usado (req. 3.3.6). */
static int campo_int_min(Diagnostico *d, int linha, const char *nome,
                         const char *txt, int padrao, int minimo)
{
    int valor = padrao;
    int leu = (*txt == '\0') || ler_inteiro(txt, &valor);

    /* Dois motivos: não é número ("abc"), ou é número abaixo do mínimo
     * (ex.: duração 0, 0 CPUs). */
    if (!leu || valor < minimo)
    {
        valor = padrao > minimo ? padrao : minimo;
        diag_aviso(d, "linha %d: %s invalido \"%s\" (esperado um inteiro >= %d); usado %d",
                   linha, nome, txt, minimo, valor);
    }
    return valor;
}

/* ------------------- Projeto B: aperiódicas e esporádicas ----------------- */

/* Para o qsort: ordem crescente. (x > y) - (x < y) e não x - y, que pode
 * estourar com números grandes. */
static int comparar_int(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

/* [6.2] Lista de eventos da esporádica (req. B 1.3): "0,5,12" com ingresso
 * 10 vira t->instantes = {10, 15, 22}. O arquivo traz instantes RELATIVOS
 * ao ingresso; o TCB guarda o tick ABSOLUTO, que é o que o núcleo compara.
 * 'texto' é o campo do arquivo INTEIRO (não o t->eventos, que é cortado em
 * 255 caracteres para a tela): nenhum instante se perde. O corte é feito
 * nele mesmo; o parser não usa esse campo depois daqui.
 * Devolve 1 (n_instantes pode ser 0: lista vazia); 0 só sem memória.
 *
 * O enunciado define só "instante01,instante02,...". Para nunca recusar um
 * arquivo nesse formato (req. 3.3.7), tudo que tem um sentido claro é
 * aceito:
 *   - sem limite de ocorrências (req. 3.3.5, "inúmeros eventos");
 *   - fora de ordem: ORDENADA com aviso (o intervalo mínimo é entre
 *     ocorrências consecutivas no TEMPO);
 *   - pedaço vazio (",," ou vírgula no fim): ignorado, como espaços e
 *     linhas em branco (req. 3.3.6) e o ';' final (3.3.3).
 *   - pedaço que não é instante ("x", negativo, ou ingresso + instante
 *     acima de INT_MAX): só ESSE pedaço é ignorado, com aviso.
 * Instantes iguais ("5,5") passam daqui: quem
 * acusa é o intervalo mínimo (6.3). */
static int ler_lista_eventos(Diagnostico *d, int linha, TCB *t, char *texto)
{
    char *pedaco, *sep;
    int cap = 1, fora_de_ordem = 0;

    /* O enunciado separa com ',' ("instante01,instante02,..."), mas ';' é o
     * separador do resto da linha e é um engano comum: o texto chega aqui
     * inteiro ("0;5;10", o último campo leva o resto da linha). Em vez de
     * ignorar a esporádica, lê como ',' e avisa (req. 3.3.7). */
    if (strchr(texto, ';') != NULL)
    {
        for (char *c = texto; *c; c++)
            if (*c == ';')
                *c = ',';
        diag_aviso(d, "linha %d: tarefa \"%s\": lista_eventos separada por ';'; lida como ','",
                   linha, t->id);
    }

    /* Cada vírgula separa no máximo mais um instante: aloca uma vez só. */
    for (const char *c = texto; *c; c++)
        cap += (*c == ',');
    t->n_instantes = 0;
    t->instantes = malloc((size_t)cap * sizeof *t->instantes);
    if (t->instantes == NULL)
    {
        diag_erro(d, "falta de memoria na linha %d", linha);
        return 0;
    }

    /* Corte com strchr, como em split_campos: pedaço vazio aparece como "". */
    for (pedaco = texto; pedaco != NULL; pedaco = sep)
    {
        int valor;
        char *txt;

        sep = strchr(pedaco, ',');
        if (sep != NULL)
            *sep++ = '\0';
        txt = trim(pedaco);
        if (*txt == '\0')
            continue;

        if (!ler_inteiro(txt, &valor) || valor < 0)
        {
            diag_aviso(d, "linha %d: tarefa \"%s\": evento \"%s\" invalido (esperado um "
                          "inteiro >= 0); ignorado",
                       linha, t->id, txt);
            continue;
        }
        /* Testa antes de somar: estouro de int é comportamento indefinido. */
        if (valor > INT_MAX - t->ingresso)
        {
            diag_aviso(d, "linha %d: tarefa \"%s\": evento %d grande demais; ignorado",
                       linha, t->id, valor);
            continue;
        }
        if (t->n_instantes > 0 && t->ingresso + valor < t->instantes[t->n_instantes - 1])
            fora_de_ordem = 1;
        t->instantes[t->n_instantes++] = t->ingresso + valor;
    }
    if (fora_de_ordem)
    {
        qsort(t->instantes, (size_t)t->n_instantes, sizeof *t->instantes, comparar_int);
        diag_aviso(d, "linha %d: tarefa \"%s\": eventos fora de ordem; usados em ordem crescente",
                   linha, t->id);
    }
    return 1;
}

/* [6.3] Intervalo mínimo da esporádica (req. B 1.3): ocorrências
 * CONSECUTIVAS a pelo menos |periodo| ticks (>=: "mínimo" inclui o valor).
 * O ingresso é a criação da tarefa, não uma ocorrência: fica fora da conta.
 * Devolve 1 se respeita; 0 se não, com AVISO em d.
 *
 * Quem viola é IGNORADA com aviso e o resto do arquivo carrega (sugestão do
 * professor, 19/11). Por quê: o |periodo| é a promessa de pior caso da
 * esporádica: no máximo C a cada |P|, o que permite dimensionar o servidor
 * que vai atendê-la (Cs/Ps >= C/|P|). Uma
 * tarefa que quebra a promessa não pode ser analisada, mas as outras
 * tarefas do arquivo continuam válidas. O aviso mostra os instantes do
 * arquivo (sem o ingresso), que é o que o usuário escreveu. */
static int intervalo_minimo_ok(Diagnostico *d, int linha, const TCB *t)
{
    int minimo = -t->periodo;

    for (int k = 1; k < t->n_instantes; k++)
    {
        int distancia = t->instantes[k] - t->instantes[k - 1];
        if (distancia < minimo)
        {
            diag_aviso(d,
                       "linha %d: tarefa \"%s\" esporadica ignorada: ocorrencias em %d e %d "
                       "estao a %d ticks; o intervalo minimo e %d",
                       linha, t->id, t->instantes[k - 1] - t->ingresso,
                       t->instantes[k] - t->ingresso, distancia, minimo);
            return 0;
        }
    }
    return 1;
}

/* [7.1] O id diz se a linha é um SERVIDOR (req. B 2): BSxx, PSxx, DSxx ou
 * SSxx, sem diferenciar maiúsculas (req. 3.3.2), "xx" um inteiro.
 * DECISÃO: "BS" sem número ou "BSx" com letra vira tarefa COMUM, com aviso,
 * e o arquivo carrega (preferir aviso a recusar, req. 3.3.7; teste 15). */
static TipoServidor servidor_pelo_id(const char *id, Diagnostico *d, int linha)
{
    char upper[MAX_ID];
    TipoServidor tipo = SERV_NENHUM;
    const char *sufixo;
    size_t len_sufixo;

    if (strlen(id) < 2)
        return SERV_NENHUM;

    /* Normaliza uma cópia em maiúsculas ("bs01", "Bs01", "bS01" -> "BS01")
     * sem alterar t->id, que guarda a grafia original do arquivo. */
    snprintf(upper, sizeof upper, "%s", id);
    str_maiuscula(upper);

    if (strncmp(upper, "BS", 2) == 0)      tipo = SERV_BS;
    else if (strncmp(upper, "PS", 2) == 0) tipo = SERV_PS;
    else if (strncmp(upper, "DS", 2) == 0) tipo = SERV_DS;
    else if (strncmp(upper, "SS", 2) == 0) tipo = SERV_SS;
    else
        return SERV_NENHUM;

    /* O sufixo "xx" precisa existir e conter apenas dígitos (0-9) */
    sufixo = upper + 2;
    len_sufixo = strlen(sufixo);
    if (len_sufixo == 0 || strspn(sufixo, "0123456789") != len_sufixo)
    {
        if (d != NULL)
            diag_aviso(d,
                       "linha %d: id \"%s\" usa prefixo de servidor sem sufixo "
                       "numerico inteiro (esperado XX<num>); tratada como tarefa comum",
                       linha, id);
        return SERV_NENHUM;
    }

    return tipo;
}
/* Lê o texto de configuração linha a linha e preenche *e.
 *   1ª linha válida = cabeçalho (algoritmo;quantum;qtde_cpus)
 *   demais linhas   = uma tarefa (TCB) cada
 * 'tem_cabecalho' diz em qual das duas partes a leitura está.
 * Devolve 1 se carregou sem erros; senão 0, com tudo já liberado e os
 * erros em d. */
int config_carregar_texto(const char *conteudo, Estado *e, Diagnostico *d)
{
    char vazio[1] = "";
    char *copia, *linha, *prox;
    int num = 0;
    int tem_cabecalho = 0;
    int capacidade = 0;
    int valido = 1;
    /* Começa tudo zerado: ponteiros NULL e contadores 0. */
    memset(e, 0, sizeof *e);

    /* Os padrões valem até o cabeçalho dizer outra coisa (req. 3.2). */
    strcpy(e->algoritmo, PADRAO_ALGORITMO);
    e->quantum = PADRAO_QUANTUM;
    e->ncpus = PADRAO_CPUS;

    if (conteudo == NULL || *conteudo == '\0')
    {
        diag_erro(d, "arquivo vazio");
        return 0;
    }

    /* BOM: o Bloco de Notas e outros editores podem gravar 3 bytes
     * invisíveis (EF BB BF) no começo de um arquivo UTF-8. Sem pular, o
     * algoritmo seria lido como "\xEF\xBB\xBFRM" e o RM do arquivo seria
     * acusado de inexistente. */
    if (strncmp(conteudo, "\xEF\xBB\xBF", 3) == 0)
        conteudo += 3;

    /* Arquivo binário (imagem, .exe...) continua ERRO: com os campos
     * inválidos virando aviso, o lixo viraria tarefas inventadas. Texto não
     * tem caractere de controle além de tab, CR e LF. */
    for (const char *c = conteudo; *c; c++)
    {
        if ((unsigned char)*c < 0x20 && !isspace((unsigned char)*c))
        {
            diag_erro(d, "o arquivo nao parece texto (caractere de controle 0x%02X); "
                         "esperado um .txt com algoritmo;quantum;qtde_cpus e as tarefas",
                      (unsigned char)*c);
            return 0;
        }
    }

    /* A leitura corta o texto no lugar (troca '\n' e ';' por '\0'), e o
     * 'conteudo' é const: por isso uma cópia. */
    copia = malloc(strlen(conteudo) + 1);

    if (copia == NULL)
    {
        diag_erro(d, "falta de memoria ao ler o arquivo");
        return 0;
    }

    strcpy(copia, conteudo);

    /* Fim de linha: Windows (CRLF), Linux (LF) ou Mac antigo (só CR). O CR
     * sozinho vira LF, senão o arquivo inteiro seria uma linha só e seria
     * recusado (req. 3.3.7). O CR do CRLF fica: o trim já o tira, e assim a
     * numeração das linhas nos avisos não muda. */
    for (char *c = copia; *c; c++)
        if (*c == '\r' && c[1] != '\n')
            *c = '\n';

    /* Uma linha por volta: strchr acha o '\n', que vira '\0', e 'prox'
     * aponta para o começo da linha seguinte. */
    for (linha = copia; linha != NULL; linha = prox)
    {
        char *campos[MAX_CAMPOS];
        char *txt;
        int n, i;
        TCB t;

        prox = strchr(linha, '\n');

        if (prox != NULL)
            *prox++ = '\0';

        num++;

        txt = trim(linha);
        /* Linha em branco ou comentário ('#'): pula (req. 3.3.6). */
        if (*txt == '\0' || *txt == '#')
            continue;

        n = split_campos(txt, campos, MAX_CAMPOS);
        /* Apara cada campo; os que faltam viram "" (valor padrão). */
        for (i = 0; i < MAX_CAMPOS; i++)
            campos[i] = (i < n) ? trim(campos[i]) : vazio;

        /* ----------------------------- cabeçalho ----------------------------- */
        /* Falta o cabeçalho? Ele tem 3 campos; com 4 ou mais preenchidos, a
         * linha é uma TAREFA. Antes ela virava cabeçalho ("t1" como nome de
         * algoritmo) e a 1ª tarefa sumia. Agora valem os padrões (3.2), com
         * aviso, e a linha segue abaixo como tarefa (req. 3.3.7). */
        if (!tem_cabecalho)
        {
            int cheios = 0;

            for (i = 0; i < MAX_CAMPOS; i++)
                cheios += (*campos[i] != '\0');
            if (cheios >= 4)
            {
                tem_cabecalho = 1;
                diag_aviso(d,
                           "linha %d: falta a linha de parametros (algoritmo;quantum;qtde_cpus); "
                           "usados %s;%d;%d e a linha lida como tarefa",
                           num, PADRAO_ALGORITMO, PADRAO_QUANTUM, PADRAO_CPUS);
            }
        }
        if (!tem_cabecalho)
        {
            /* primeira linha nao vazia/comentario = cabecalho, nao tarefa */
            tem_cabecalho = 1;

            /* O nome vai para um vetor de 16 posições: maior que isso seria
             * escrito além do fim dele. */
            if (strlen(campos[0]) >= sizeof e->algoritmo)
            {
                diag_aviso(d, "linha %d: nome de algoritmo longo demais \"%s\"; usado %s",
                           num, campos[0], PADRAO_ALGORITMO);
            }
            else if (*campos[0] != '\0')
            {
                str_maiuscula(campos[0]);
                strcpy(e->algoritmo, campos[0]);
            }

            e->quantum = campo_int_min(d, num, "quantum", campos[1],
                                       PADRAO_QUANTUM, 0);

            e->ncpus = campo_int_min(d, num, "qtde_cpus", campos[2],
                                     PADRAO_CPUS, 1);

            continue;
        }

        /* ------------------------------ tarefas ------------------------------ */
        memset(&t, 0, sizeof t);

        /* Começa sem CPU, sem servidor atendendo e (SS) sem intervalo
         * ativo: -1 nos três, porque 0 seria uma posição válida. */
        t.cpu = -1;
        t.servidor = -1;
        t.inicio_ativo = -1;

        /* PERÍODO: qualquer inteiro vale, e o SINAL dá o tipo (req. B 1.2 e
         * 1.3; ver TipoTarefa em tcb.h). Não usa campo_int_min porque não há
         * mínimo. INT_MIN fica de fora: |INT_MIN| não cabe num int. */
        t.periodo = PADRAO_PERIODO;
        if (*campos[4] != '\0' &&
            (!ler_inteiro(campos[4], &t.periodo) || t.periodo == INT_MIN))
        {
            diag_aviso(d, "linha %d: periodo invalido \"%s\" (esperado um inteiro: "
                          ">0 periodica, 0 aperiodica, <0 esporadica); usado %d",
                       num, campos[4], PADRAO_PERIODO);
            t.periodo = PADRAO_PERIODO; /* nada abaixo faz conta com INT_MIN */
        }
        t.tipo = t.periodo > 0    ? TIPO_PERIODICA
                 : t.periodo == 0 ? TIPO_APERIODICA
                                  : TIPO_ESPORADICA;

        /* [6.1] Período em branco vira 0 pelo padrão (req. 3.2), e 0 agora é
         * uma APERIÓDICA de verdade. Como o usuário pode só ter esquecido o
         * campo, avisa. O 0 ESCRITO é intencional: sem aviso. */
        if (*campos[4] == '\0')
            diag_aviso(d,
                       "linha %d: tarefa \"%s\": periodo nao informado; "
                       "padrao 0, tratada como aperiodica",
                       num, campos[0]);

        /* ID da tarefa: TEXTO (ex. "t06"), e não número. Id ruim não recusa
         * o arquivo (req. 3.3.7): é CONSERTADO, com aviso que diz a linha e
         * o id usado (req. 3.3.6):
         *   - vazio            -> "L<linha>";
         *   - caractere fora de letras, números, '_' e '-' -> '_'. Com esse
         *     alfabeto o id nunca precisa de escape: vai direto para o
         *     JSON, para o SVG do Gantt e para o pedido de edição;
         *   - maior que o campo do TCB (MAX_ID - 1 letras) -> cortado.
         * Se o conserto gerar um id repetido, quem acusa é a checagem de id
         * repetido, mais abaixo. O id é guardado como foi escrito;
         * maiúsculas só são ignoradas nas comparações (req. 3.3.2). */
        {
            const char *txt = campos[0];
            const char *ok_chars = "abcdefghijklmnopqrstuvwxyz"
                                   "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";

            if (*txt == '\0')
            {
                snprintf(t.id, sizeof t.id, "L%d", num);
                diag_aviso(d, "linha %d: id vazio; usado \"%s\"", num, t.id);
            }
            else
            {
                snprintf(t.id, sizeof t.id, "%s", txt); /* corta se passar */
                for (char *c = t.id; *c; c++)
                    if (strchr(ok_chars, *c) == NULL)
                        *c = '_';
                if (strcmp(t.id, txt) != 0)
                    diag_aviso(d, "linha %d: id \"%s\" invalido (ate %d letras, numeros, "
                                  "'_' e '-'); usado \"%s\"",
                               num, txt, MAX_ID - 1, t.id);
            }
        }

        /* [7.1] Servidor: tipo pelo id; duracao = Cs e periodo = Ps
         * (req. B 2.1). A capacidade começa cheia na chegada do servidor
         * (ativar, kernel.c).
         * PS, DS e SS precisam de periodo > 0: a capacidade é recarregada a
         * cada período (cap. 2.8.1). Sem ele o servidor gastaria a primeira
         * capacidade e nunca mais recarregaria. Como nas listas de eventos,
         * isso não recusa o arquivo (req. 3.3.7): só esta linha é ignorada,
         * com aviso. O BS fica de fora: não usa capacidade nem período
         * (professor 26/11). */
        t.tipo_servidor = servidor_pelo_id(t.id, d, num);
        if (t.tipo_servidor != SERV_NENHUM)
            t.tipo = TIPO_SERVIDOR;
        if (t.tipo_servidor != SERV_NENHUM && t.tipo_servidor != SERV_BS && t.periodo <= 0)
        {
            diag_aviso(d, "linha %d: servidor \"%s\" ignorado: periodo %d (PS, DS e SS "
                          "precisam de periodo > 0 para recarregar a capacidade)",
                       num, t.id, t.periodo);
            continue;
        }

        /* Vazia (req. 3.2) ou inválida: uma cor que nenhuma outra usa. */
        if (!campo_cor(campos[1], &t))
        {
            if (*campos[1] != '\0')
                diag_aviso(d,
                           "linha %d: cor invalida \"%s\" (esperado RRGGBB em hexadecimal); "
                           "usada uma cor da paleta",
                           num, campos[1]);
            cor_livre(e, &t);
        }

        t.ingresso = campo_int_min(d, num, "ingresso", campos[2], 0, 0);
        /* A 1ª chegada é no ingresso (a esporádica troca pelo 1º instante
         * da lista, mais abaixo); as seguintes, agendar_proxima (kernel.c). */
        t.proxima_ativacao = t.ingresso;

        /* BS não tem capacidade (cap. 2.8.1): a duração dele não é usada,
         * então 0 é aceito sem aviso; das outras, o mínimo é 1. */
        t.duracao = campo_int_min(d, num, "duracao", campos[3], 0,
                                  t.tipo_servidor == SERV_BS ? 0 : 1);

        if (t.periodo > 0)
        {
            t.prazo = campo_int_min(d, num, "prazo", campos[5], t.periodo, 0);

            if (t.prazo == 0)
            {
                /* Prazo 0 não faz sentido (venceria na própria chegada).
                 * Vale o período, como no RM (Di = Pi), e o usuário é
                 * avisado. Recusar o arquivo impediria a simulação. */
                diag_aviso(d,
                           "linha %d: tarefa \"%s\" com prazo 0; assumido prazo = periodo (%d)",
                           num, campos[0], t.periodo);

                t.prazo = t.periodo;
            }
        }
        else
        {
            /* [6.5] Esporádica é hard: vazio vale |periodo| (como o Di = Pi
             * acima) e o 0 escrito também, com aviso. Aperiódica é soft:
             * vazio ou 0 = SEM prazo (tem_prazo, kernel.c). */
            int padrao = (t.tipo == TIPO_ESPORADICA) ? -t.periodo : 0;
            t.prazo = campo_int_min(d, num, "prazo", campos[5], padrao, 0);
            if (t.prazo == 0 && padrao > 0)
            {
                diag_aviso(d,
                           "linha %d: tarefa \"%s\" com prazo 0; assumido prazo = |periodo| (%d)",
                           num, campos[0], padrao);
                t.prazo = padrao;
            }
        }

        /* campo 7 (eventos) leva o resto da linha; aqui so poda ';'/espacos no fim */
        {
            size_t tam = strlen(campos[6]);

            while (tam > 0 &&
                   (campos[6][tam - 1] == ';' ||
                    isspace((unsigned char)campos[6][tam - 1])))
            {
                campos[6][--tam] = '\0';
            }
            /* O TCB guarda até 255 caracteres do TEXTO; o que passar disso
             * é cortado, com aviso. Na esporádica isso só afeta a tela:
             * os instantes são lidos do campo inteiro (ler_lista_eventos). */
            if (tam >= sizeof t.eventos)
            {
                if (t.tipo == TIPO_ESPORADICA)
                    diag_aviso(d,
                               "linha %d: lista de eventos longa; todos os instantes foram lidos, "
                               "mas a tela mostra so os primeiros %d caracteres",
                               num, (int)sizeof t.eventos - 1);
                else
                    diag_aviso(d,
                               "linha %d: lista de eventos longa demais; guardados so os primeiros %d caracteres",
                               num, (int)sizeof t.eventos - 1);
            }

            snprintf(t.eventos, sizeof t.eventos, "%s", campos[6]);
        }

        /* [6.2] e [6.3] ESPORÁDICA: interpretar a lista e conferir o
         * intervalo mínimo. Lista vazia (nenhuma ocorrência) ou intervalo
         * violado só IGNORAM esta tarefa, com aviso. Nos outros tipos a
         * lista é só guardada, como no A. */
        if (t.tipo == TIPO_ESPORADICA)
        {
            if (!ler_lista_eventos(d, num, &t, campos[6])) /* sem memória */
            {
                valido = 0;
                continue;
            }
            else if (t.n_instantes == 0 || !intervalo_minimo_ok(d, num, &t))
            {
                if (t.n_instantes == 0)
                    diag_aviso(d, "linha %d: tarefa \"%s\" esporadica ignorada: "
                                  "lista_eventos sem nenhuma ocorrencia",
                               num, t.id);
                free(t.instantes);
                continue;
            }
            else
                t.proxima_ativacao = t.instantes[0];
        }

        /* Id repetido não recusa o arquivo (req. 3.3.7): a tarefa ganha o
         * id "<id>_<linha>", com aviso. str_igual_ci: "T06" e "t06" são O
         * MESMO id (req. 3.3.2). Se nem assim ficar único (caso
         * artificial), só esta linha é ignorada. */
        int k = indice_por_id(e, t.id);
        if (k >= 0)
        {
            char novo[MAX_ID];
            int sufixo = snprintf(NULL, 0, "_%d", num);

            snprintf(novo, sizeof novo, "%.*s_%d",
                     (int)sizeof novo - 1 - sufixo, t.id, num);
            if (indice_por_id(e, novo) >= 0)
            {
                diag_aviso(d, "linha %d: id \"%s\" repetido (ja usado por \"%s\"); "
                              "tarefa ignorada",
                           num, t.id, e->tarefas[k].id);
                free(t.instantes);
                continue;
            }
            diag_aviso(d, "linha %d: id \"%s\" repetido (ja usado por \"%s\"); usado \"%s\"",
                       num, t.id, e->tarefas[k].id, novo);
            strcpy(t.id, novo);
        }
        /* vetor de tarefas cresce dobrando a capacidade (amortizado O(1)) */
        if (e->ntarefas == capacidade)
        {
            int nova = capacidade ? capacidade * 2 : 16;

            TCB *maior = realloc(e->tarefas,
                                 (size_t)nova * sizeof *maior);

            if (maior == NULL)
            {
                diag_erro(d, "falta de memoria na linha %d", num);
                free(t.instantes);
                valido = 0;
                break;
            }

            e->tarefas = maior;
            capacidade = nova;
        }
        e->tarefas[e->ntarefas++] = t;
    }

    free(copia);

    /* ---------------------------- verificação final -------------------------- */

    if (!tem_cabecalho)
    {
        diag_erro(d,
                  "arquivo sem a linha de parametros (algoritmo;quantum;qtde_cpus)");
        valido = 0;
    }
    else if (valido)
    {
        /* Com servidor, aperiódica e esporádica executam DENTRO dele (req.
         * B 1.1). Sem servidor, concorrem DIRETO com as periódicas
         * (professor 26/11), como num Background Server implícito: só
         * quando não há periódica pronta (professor 08/12, comparar_sem_sorteio
         * em escalonador.c). O usuário é avisado, porque o enunciado fala
         * em servidor. Por isso um arquivo só de aperiódicas também é
         * simulável, e recusá-lo seria recusar arquivo válido (req. 3.3.7);
         * erro só sem tarefa nenhuma. Servidor não é tarefa: só reserva
         * capacidade para elas. Só com servidores não há o que simular
         * (tests/projeto_b/erro_10). */
        int aperiodicas = 0, servidores = 0;

        for (int i = 0; i < e->ntarefas; i++)
        {
            TipoTarefa tipo = e->tarefas[i].tipo;
            servidores += tipo == TIPO_SERVIDOR;
            aperiodicas += tipo == TIPO_APERIODICA || tipo == TIPO_ESPORADICA;
        }
        if (e->ntarefas == servidores)
        {
            diag_erro(d, "nenhuma tarefa para simular%s",
                      servidores ? ": so ha servidor(es), que so reservam capacidade" : "");
            valido = 0;
        }
        else if (aperiodicas > 0 && servidores == 0)
            diag_aviso(d, "%d tarefa(s) aperiodica(s)/esporadica(s) e nenhum servidor "
                          "(BS, PS, DS, SS): elas rodam como no Background Server, "
                          "so quando nao ha periodica pronta",
                       aperiodicas);
    }

    /* so aloca e->cpus (qtde definida no cabecalho) se tudo ate aqui foi valido */
    if (valido)
    {
        /* calloc já devolve tudo zerado (ticks_desligada = 0). */
        e->cpus = calloc((size_t)e->ncpus, sizeof *e->cpus);

        if (e->cpus == NULL)
        {
            diag_erro(d, "falta de memoria para %d CPUs", e->ncpus);
            valido = 0;
        }
    }
    /* Com erro, libera o que já foi alocado: quem chamou não recebe nada. */
    if (!valido)
    {
        estado_liberar(e);
        return 0;
    }
    /* Cada CPU começa com o seu número e sem tarefa (-1 = desligada). */
    for (int i = 0; i < e->ncpus; i++)
    {
        e->cpus[i].id = i;
        e->cpus[i].tarefa = -1;
    }

    return 1;
}
