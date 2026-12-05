/* ============================================================================
 * main.c — Ponto de entrada do simulador
 * ----------------------------------------------------------------------------
 * Com a interface em HTML, o main.c deixa de SER a interface: quem mostra as
 * tarefas, o Gantt, os erros do arquivo e os botoes e a pagina em web/,
 * servida pelo proprio executavel (servidor.h). O main so monta as pecas e
 * sai do caminho:
 *
 *   1. registra os algoritmos de escalonamento;
 *   2. cria a Simulacao VAZIA -- o arquivo de configuracao e escolhido pelo
 *      usuario no seletor de arquivo da pagina, que envia o conteudo
 *      (POST /api/carregar). Funciona direto do pendrive do professor,
 *      sem copiar nada para a maquina;
 *   3. abre o navegador e entrega o controle ao servidor, que so devolve
 *      quando o programa for encerrado;
 *   4. libera a memoria da simulacao.
 *
 * O QUE SAIU DAQUI E POR QUE:
 * mostrar_diagnostico, mostrar_tarefas, mostrar_ajuda e mostrar_resumo eram
 * a interface de TEXTO. Na versao web cada uma virou um painel da pagina
 * (area-diagnostico, painel-tarefas, painel-cpus...), alimentado pelo JSON de
 * estado_json.h. Deixa-las aqui seria codigo morto concorrendo com a pagina:
 * duas implementacoes do mesmo painel, uma delas nunca executada.
 * O autoteste (antes "simulador --teste") foi para tests/autoteste.c e roda
 * com "make teste": codigo de teste nao vai no executavel da entrega.
 * ==========================================================================*/
#include "kernel.h"        /* traz tcb.h, config.h e escalonador.h */
#include "servidor.h"

#include <stdio.h>
#include <string.h>

/* Porta do servidor local. Fixa porque o usuario nunca precisa digita-la:
 * o proprio programa abre o navegador ja no endereco certo. */
#define PORTA_PADRAO 8080

int main(void)
{
    Simulacao sim;
    int porta = PORTA_PADRAO;

    /* Tem que ser a PRIMEIRA coisa. config_carregar_texto/sim_iniciar procuram o
     * algoritmo do arquivo pelo nome na tabela de escalonadores; com a
     * tabela vazia, todo arquivo valido falharia com "algoritmo inexistente"
     * -- e o erro apontaria para o arquivo, nao para a causa real. */
    escalonador_registrar_padroes();

    /* Simulacao zerada significa "nenhum arquivo carregado ainda". O
     * servidor precisa reconhecer esse caso: um /api/avancar antes de
     * /api/carregar deve responder com um erro claro (req. 5), nao
     * dereferenciar lixo. Com memset, esc == NULL e n_hist == 0 servem
     * exatamente como esse sinal. */
    memset(&sim, 0, sizeof sim);

    /* O endereco ("Simulador em http://...") e impresso pelo proprio
     * servidor_iniciar, so DEPOIS de a porta abrir: impresso aqui, ele
     * apareceria tambem quando a porta esta ocupada e o programa vai fechar. */

    /* O navegador NAO e aberto aqui: quem abre e o proprio servidor_iniciar,
     * depois que a porta ja esta escutando. Aberto antes, o navegador poderia
     * pedir a pagina cedo demais e mostrar "conexao recusada".
     *
     * servidor_iniciar so retorna se NAO conseguiu abrir a porta (devolve 0);
     * quando consegue, fica atendendo pedidos ate o programa ser fechado. */

    if (!servidor_iniciar(&sim, porta)) {
        /* Porta ocupada: quase sempre e outra janela do simulador, que ja
         * esta servindo a pagina. Em vez de so reclamar (com dois cliques a
         * janela fecharia antes de dar para ler), abre o navegador nessa
         * pagina. Caso raro: se quem ocupa a 8080 for OUTRO programa, o
         * navegador mostra a pagina dele ou um erro. */
        printf("O simulador ja esta aberto em outra janela; "
               "abrindo a pagina dele no navegador.\n");
        servidor_abrir_navegador(porta);
        sim_liberar(&sim);
        return 0;
    }

    sim_liberar(&sim);
    return 0;
}
