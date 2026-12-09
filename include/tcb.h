#ifndef TCB_H
#define TCB_H

/* ============================================================================
 * tcb.h — as estruturas de dados do sistema simulado
 *   TCB    .... tudo o que se sabe de UMA tarefa (req. 1.3)
 *   CPU    .... um processador
 *   Estado .... a "fotografia" do sistema inteiro num tick (relógio, tarefas
 *               e CPUs); o histórico guarda uma por tick (req. 1.5.2)
 * Notação do livro de tempo real: Ci = duracao, Pi = periodo, Di = prazo.
 * ==========================================================================*/

/* Toda tarefa periódica termina depois de 10 execuções (req. 4.4). */
#define MAX_ATIVACOES 10

/* Tamanho do texto da lista de eventos (usada só no Projeto B). */
#define MAX_EVENTOS_TXT 256

/* O TIPO da tarefa sai do sinal do período (req. B 1.2 e 1.3):
 *   periodo > 0  PERIODICA   chega a cada Pi, faz MAX_ATIVACOES execuções
 *   periodo = 0  APERIODICA  chega UMA vez, no ingresso
 *   periodo < 0  ESPORADICA  chega em cada instante da lista_eventos, com
 *                            pelo menos |periodo| ticks entre duas chegadas
 * Aperiódicas e esporádicas NÃO entram na fila de prontos: só um servidor
 * as executa (req. B 1.1).
 * Professor (26/11): SEM servidor no arquivo, elas concorrem DIRETO com as
 * periódicas pela CPU (vai_para_fila_de_prontos, kernel.c).
 *
 * SERVIDOR (req. B 2): é uma tarefa PERIÓDICA (duracao = capacidade Cs,
 * periodo = Ps), reconhecida pelo id BSxx/PSxx/DSxx/SSxx (config.c). */
typedef enum {
    TIPO_PERIODICA = 0, /* 0 de propósito: o memset do parser já deixa assim */
    TIPO_APERIODICA,
    TIPO_ESPORADICA,
    TIPO_SERVIDOR
} TipoTarefa;

/* Qual servidor (req. B 2, cap. 2.8.1). SERV_NENHUM em toda tarefa que não
 * é servidor (0: o memset do parser já deixa assim).
 *   BS  Background: sem capacidade nem período, segue o capítulo à risca
 *       (professor 26/11): só executa sem periódica pronta [7.3]
 *   PS  Polling: recarga total a cada período; sem pedido, perde [7.4]
 *   DS  Deferrable: conserva a capacidade no período [7.5]
 *   SS  Sporadic: recarga só do consumido, em início ativo + Ps [7.6] */
typedef enum {
    SERV_NENHUM = 0,
    SERV_BS,
    SERV_PS,
    SERV_DS,
    SERV_SS
} TipoServidor;

/* Recargas do SS pendentes ao mesmo tempo (uma por intervalo ativo ainda
 * não reposto). ponytail: vetor fixo para o TCB continuar copiável com '='
 * (estado_clonar não muda); se um caso de teste passar de 16, trocar por
 * vetor alocado, como 'instantes'. */
#define MAX_RECARGAS 16

/* O nome do tipo como texto ("PERIODICA"...), para o JSON e a página. */
const char *tipo_nome(TipoTarefa t);
/* "BS", "PS", "DS", "SS" ou "" (não é servidor). */
const char *servidor_tipo_nome(TipoServidor t);

/* proxima_ativacao de quem não chega mais (aperiódica que já chegou,
 * esporádica sem ocorrência pela frente). O tick nunca é negativo, então
 * nunca bate com o relógio. */
#define SEM_CHEGADA (-1)

/* Tamanho do id de uma tarefa: 15 letras + o '\0' do fim. O id é TEXTO
 * (ex. "t06"), e não número: é o que o professor pediu na defesa do A, e o
 * Projeto B identifica os servidores pelo id (BSxx, PSxx, DSxx, SSxx). */
#define MAX_ID 16

/* Os cinco estados do ciclo de vida (Maziero 4.4) e RECUSADA (req. B 3):
 * reprovada no teste de escalonabilidade, nunca chega (proxima_ativacao =
 * SEM_CHEGADA). Estado final; fica depois de CONCLUIDA para a edição manual
 * (que vai de INATIVA a CONCLUIDA) não alcançar. */
typedef enum {
    EST_INATIVA = 0, /* esperando a próxima chegada (ou antes do ingresso) */
    EST_PRONTA,      /* chegou e espera CPU na fila global                 */
    EST_EXECUTANDO,  /* ocupa uma CPU                                      */
    EST_SUSPENSA,    /* parada; no Projeto A só pela edição manual         */
    EST_CONCLUIDA,   /* fez as 10 execuções                                */
    EST_RECUSADA     /* reprovada no teste de escalonabilidade (req. B 3)  */
} EstadoTarefa;

/* O nome do estado como texto ("PRONTA"...), para a página e a edição. */
const char *estado_nome(EstadoTarefa e);


/* Compara dois ids em ordem NATURAL: os trechos de números valem como
 * números, então "t2" vem antes de "t10" (com strcmp, "t10" viria antes,
 * porque '1' < '2'). Ignora maiúsculas/minúsculas (req. 3.3.2).
 * Devolve <0, 0 ou >0, como o strcmp.
 * Usada onde a ORDEM importa: eixo Y do Gantt (req. 2.5) e sorteio.
 * Para saber se dois ids são O MESMO, use str_igual_ci (config.h). */
int id_comparar(const char *a, const char *b);

/* TCB — Task Control Block: UMA struct com tudo sobre a tarefa, antes,
 * durante e depois da simulação (req. 1.3). Não há campo de prioridade: o
 * algoritmo só compara campos daqui (escalonador.c). */
typedef struct {
    /* ---- vem do arquivo de configuração (não muda na simulação, exceto
     *      duracao e prazo, que a edição manual pode alterar) ---- */
    char id[MAX_ID];                 /* identificador em TEXTO, como no
                                      * arquivo (ex. "t06"); guardado como
                                      * foi escrito, comparado sem
                                      * diferenciar maiúsculas              */
    unsigned char r, g, b;           /* cor no Gantt (RRGGBB)               */
    int  ingresso;                   /* tick em que entra no sistema        */
    int  duracao;                    /* Ci: ticks de CPU por execução       */
    int  periodo;                    /* Pi: chega uma execução a cada Pi    */
    int  prazo;                      /* Di: prazo contado da chegada        */
    char eventos[MAX_EVENTOS_TXT];   /* lista de eventos (Projeto B)        */
    TipoTarefa tipo;                 /* pelo sinal do período (ver acima)   */
    /* Chegadas da ESPORÁDICA em tick ABSOLUTO (ingresso + instante do
     * arquivo), em ordem crescente; NULL nos outros tipos. Vetor alocado,
     * sem limite de tamanho (req. A 3.3.5: "inúmeros eventos"). Cada foto
     * do histórico tem a SUA cópia: estado_clonar duplica e estado_liberar
     * libera (tcb.c), então nunca há duas fotos com o mesmo ponteiro. */
    int *instantes;
    int  n_instantes;

    /* ---- muda a cada tick (núcleo, kernel.c) ---- */
    EstadoTarefa estado;
    int  exec_restante;     /* quanto falta da execução atual (Ci rest.)     */
    int  proxima_ativacao;  /* tick da PRÓXIMA chegada, nos três tipos, ou
                             * SEM_CHEGADA. Fica guardado (em vez de
                             * calculado por tick % periodo) para o
                             * período poder mudar no meio da simulação
                             * sem bagunçar as chegadas (ver ativar())    */
    int  quantum_restante;  /* quanto falta do quantum na CPU atual          */
    int  ativacao;          /* tick da chegada da execução atual             */
    int  deadline_abs;      /* prazo absoluto = ativacao + prazo             */
    int  ativacoes;         /* execuções já concluídas (a 10ª encerra)       */
    int  perdeu_prazo;      /* 1 se a execução atual passou do prazo (✖)     */
    int  cpu;               /* CPU em uso, ou -1 = nenhuma                   */
    int  sorteada;          /* 1 se ganhou a CPU num sorteio (★ no Gantt)    */
    int  pendentes;   /* execuções que chegaram enquanto a anterior ainda não
                       * tinha terminado; esperam a vez, em ordem de chegada */
    int  prox_evento; /* ESPORÁDICA: índice em instantes[] da PRÓXIMA chegada;
                       * == n_instantes quando todas já chegaram */

    /* ---- Projeto B: servidores [7] ---- */
    TipoServidor tipo_servidor; /* SERV_NENHUM se não é servidor          */
    int  capacidade;   /* SERVIDOR: capacidade restante no período (Cs
                        * cheia = duracao). BS não usa (cap. 2.8.1).
                        * É GLOBAL e POR SERVIDOR (professor 03/12): as
                        * aperiódicas de um mesmo servidor gastam dela
                        * ao mesmo tempo em CPUs diferentes, em qualquer
                        * tipo de servidor                              */
    int  servidor;     /* APERIÓDICA/ESPORÁDICA: índice do servidor que a
                        * atende, -1 = nenhum. Fica presa a ele até
                        * terminar (professor 26/11). Guardado na
                        * aperiódica, e não "tarefa atendida" no servidor,
                        * porque um servidor atende VÁRIAS ao mesmo tempo
                        * (capacidade global, professor 03/12)           */
    /* SS [7.6]: intervalo ativo atual e recargas agendadas. O livro
     * define o intervalo ativo por pss <= ps, que só vale com 1 CPU.
     * Generalização proposta pelo Vinícius (o professor confirmou o
     * exemplo, não a regra): termina quando acabam as aperiódicas OU a
     * capacidade; recarga em inicio_ativo + Ps.
     * DECISÃO: começa no 1º tick em que o SS GASTA capacidade
     * (servidor_consumir). No livro começa quando o nível de prioridade do
     * SS fica ativo, o que pode ser antes (uma mais prioritária rodando com
     * aperiódica pendente): aqui a reposição sai igual ou MAIS TARDE, nunca
     * antes, então a capacidade nunca passa da do livro (lado seguro). */
    int  inicio_ativo; /* tick em que o intervalo ativo começou, -1 = inativo */
    int  consumido;    /* capacidade gasta no intervalo ativo atual          */
    int  n_recargas;
    int  recarga_tick[MAX_RECARGAS]; /* quando repor (início ativo + Ps)     */
    int  recarga_qtd[MAX_RECARGAS];  /* quanto repor (o consumido)           */
} TCB;

/* Tick em que chegou a j-ésima execução PENDENTE (1 = a mais antiga, que é a
 * próxima a executar; j <= pendentes). O prazo dela conta de lá. Usada pelo
 * núcleo (ao começar a pendente) e pelo Gantt (X de prazo das pendentes).
 * A aperiódica nunca tem pendente: chega uma vez só. */
int tcb_chegada_pendente(const TCB *t, int j);

/* Um processador. */
typedef struct {
    int id;               /* número da CPU (0, 1, ...)                       */
    int tarefa;           /* índice no vetor de tarefas, ou -1 = DESLIGADA   */
    int ticks_desligada;  /* ticks sem tarefa desde o início (req. 1.2)      */
} CPU;


/* Fotografia do sistema num tick: tudo o que muda com o tempo. Os dois
 * vetores são alocados; por isso copiar exige estado_clonar (cópia
 * profunda), e não '='. */
typedef struct {
    char algoritmo[16];   /* nome do algoritmo ("RM", "EDF" ou um criado
                           * pelo usuário, até 15 letras); vai junto em cada foto, para a
                           * troca de algoritmo ser desfeita ao retroceder  */
    int  quantum;         /* 0 = sem limite                                  */
    int  ncpus;
    int  ntarefas;
    int  tick;            /* o relógio global (req. 1.1)                     */
    TCB *tarefas;         /* vetor com ntarefas TCBs                         */
    CPU *cpus;            /* vetor com ncpus CPUs                            */
} Estado;

/* Cópia profunda (também os vetores). Se faltar memória, o vetor que falhou
 * volta vazio, com o contador em 0. */
Estado estado_clonar(const Estado *e);
/* Libera os vetores e zera o Estado; seguro chamar duas vezes. */
void   estado_liberar(Estado *e);

#endif
