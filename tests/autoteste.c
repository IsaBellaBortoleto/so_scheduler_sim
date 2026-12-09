/* ============================================================================
 * tests/autoteste.c — testes automatizados do simulador (make teste)
 * ----------------------------------------------------------------------------
 * Fica FORA do código entregue: o main.c só monta o programa, e este arquivo
 * tem o próprio main. O Makefile liga este arquivo aos mesmos objetos de
 * build/ que o simulador usa (menos main.o e servidor.o): testa o código da
 * entrega.
 *
 * Pirâmide de testes (Engenharia de Software Moderna, cap. 8):
 *   UNIDADE      um módulo sozinho: teste_escalonador (escalonador.c),
 *                teste_config (config.c), teste_diagnostico_json e
 *                teste_estado_json (estado_json.c).
 *   INTEGRAÇÃO   parser + núcleo + escalonador juntos, pela interface
 *                pública (config_carregar_texto + sim_iniciar): as demais
 *                baterias. As funções static do kernel.c (ex. carga) não
 *                são visíveis daqui; são testadas pelo que produzem.
 *   SISTEMA      tests/regressao.c (make regressao): cada arquivo de tests/
 *                do começo ao fim.
 * Cada bateria imprime "... ok"; um assert que falha para o programa na
 * hora, com arquivo e linha.
 * ==========================================================================*/
#include "kernel.h"        /* traz tcb.h, config.h e escalonador.h */
#include "gantt.h"
#include "estado_json.h"

#include <stdio.h>
#include <string.h>
#include <assert.h>

/* Sem os assert o autoteste passaria sempre, sem testar nada. Por isso
 * chamadas com efeito ficam FORA do assert (ok = f(...); assert(ok);): com
 * -DNDEBUG o assert some, e a chamada dentro dele sumiria junto. */
#ifdef NDEBUG
#error "o autoteste precisa dos assert: compile sem -DNDEBUG"
#endif

/* FILA: algoritmo criado pelo usuario (req. 4.2), FIFO nao preemptivo, sem
 * teste de escalonabilidade conhecido. Varias baterias precisam dele: as que
 * sobrecarregam de proposito (RM e EDF recusariam a tarefa, req. B 3) e a
 * que confere a lista de algoritmos no JSON.
 * INDEPENDENTE DA ORDEM (principios FIRST, Engenharia de Software Moderna,
 * cap. 8): cada bateria que usa a FILA chama esta funcao, em vez de contar
 * com outra bateria ter rodado antes. A tabela de escalonadores e global e
 * nao tem "desregistrar", entao a FILA entra na 1a chamada e e reaproveitada
 * nas outras; nao vale criar um reset no codigo da entrega so para o teste.
 * O texto usa tudo o que o formato tolera (comentario, linha em branco,
 * minusculas, espacos, ';' no fim e \r\n do Windows): a 1a chamada, venha de
 * qual bateria vier, confere que esse texto e aceito. */
static const Escalonador *garantir_fila(void)
{
    const Escalonador *fila = escalonador_buscar("FILA");
    char motivo[160];
    int ok;

    if (fila != NULL)
        return fila;
    /* Fora do assert: ver o #error do NDEBUG no topo. */
    ok = escalonador_carregar_texto("# fila simples\r\n\r\n"
                                    "fila ; First In First Out ; NAO ;\r\n"
                                    "Ativacao;Menor;\r\n", motivo, sizeof motivo);
    assert(ok);
    fila = escalonador_buscar("FILA");
    assert(fila != NULL);
    return fila;
}

/* Interface plugavel do escalonador (escalonador.h). */
static void teste_escalonador(void)
{
    /* Comparacao sem diferenciar maiusculas (requisito 3.3.2). O caso
     * "RM" x "RMS" e o que pega uma comparacao que para na string mais curta. */
    assert(str_igual_ci("RM", "rm") == 1);
    assert(str_igual_ci("RM", "RMS") == 0);
    assert(str_igual_ci("RMS", "RM") == 0);
    assert(str_igual_ci(NULL, "RM") == 0);

    /* O main ja chamou escalonador_registrar_padroes(): RM e EDF tem que
     * estar na tabela e ser encontrados com qualquer combinacao de caixa. */
    assert(escalonador_qtde() >= 2);
    assert(escalonador_buscar("rm") != NULL);
    assert(escalonador_buscar("Edf") != NULL);
    assert(escalonador_buscar("RMS") == NULL);   /* nome parecido nao serve */
    assert(escalonador_buscar(NULL) == NULL);

    /* EDF e um algoritmo CRIADO PELO USUARIO (escalonador_carregar_texto):
     * o que e recusado, o que e aceito, e a flag preemptivo. */
    {
        const Escalonador *edf = escalonador_buscar("EDF");
        const Escalonador *fila;
        char motivo[160];
        TCB t[2];
        Estado e;
        int ind[2], antes = escalonador_qtde();

        memset(t, 0, sizeof t);
        memset(&e, 0, sizeof e);
        e.tarefas = t; e.ntarefas = 2; e.ncpus = 1;
        strcpy(t[0].id, "1"); strcpy(t[1].id, "2");

        /* EDF: deadline absoluto MAIS CEDO vem na frente. A prioridade e
         * dinamica: quando o deadline muda (nova ativacao), a ordem vira. */
        t[0].deadline_abs = 20; t[1].deadline_abs = 15;
        ind[0] = 0; ind[1] = 1;
        escalonador_ordenar(edf, &e, ind, 2);
        assert(ind[0] == 1);
        t[1].deadline_abs = 30;
        ind[0] = 0; ind[1] = 1;
        escalonador_ordenar(edf, &e, ind, 2);
        assert(ind[0] == 0);

        /* Definicoes recusadas: cada uma com o seu motivo, e NADA entra na
         * tabela. */
        assert(!escalonador_carregar_texto("", motivo, sizeof motivo));
        assert(!escalonador_carregar_texto(";sem nome;sim\nperiodo;menor", motivo, sizeof motivo));
        assert(strstr(motivo, "nome") != NULL);
        assert(!escalonador_carregar_texto("rm;nome repetido;sim\nperiodo;menor", motivo, sizeof motivo));
        assert(!escalonador_carregar_texto("X;sem criterio;sim", motivo, sizeof motivo));
        assert(!escalonador_carregar_texto("X;campo que nao existe;sim\ncor;menor", motivo, sizeof motivo));
        assert(strstr(motivo, "cor") != NULL);
        assert(!escalonador_carregar_texto("X;sentido errado;sim\nperiodo;medio", motivo, sizeof motivo));
        assert(!escalonador_carregar_texto("X;faltou o preemptivo\nperiodo;menor", motivo, sizeof motivo));
        assert(!escalonador_carregar_texto("NOME_COM_MAIS_DE_15;x;sim\nperiodo;menor", motivo, sizeof motivo));
        assert(escalonador_qtde() == antes);

        /* Definicao aceita, com tudo o que o formato tolera (o texto esta em
         * garantir_fila). O nome fica em maiusculas, e a flag e o criterio
         * sao os do texto. */
        fila = garantir_fila();
        assert(strcmp(fila->nome, "FILA") == 0);
        assert(fila->preemptivo == 0 && fila->n_criterios == 1);

        /* O criterio vale: quem foi ativada antes vem na frente. */
        t[0].ativacao = 5; t[1].ativacao = 3;
        ind[0] = 0; ind[1] = 1;
        escalonador_ordenar(fila, &e, ind, 2);
        assert(ind[0] == 1);

        /* NAO preemptivo: a tarefa que ja esta na CPU fica, mesmo perdendo
         * no criterio do algoritmo. */
        t[0].estado = EST_EXECUTANDO;
        ind[0] = 0; ind[1] = 1;
        escalonador_ordenar(fila, &e, ind, 2);
        assert(ind[0] == 0);

        /* Preemptivo (EDF), mesma situacao: quem tem o deadline mais cedo
         * passa na frente de quem esta executando. */
        t[1].deadline_abs = 10;
        ind[0] = 0; ind[1] = 1;
        escalonador_ordenar(edf, &e, ind, 2);
        assert(ind[0] == 1);
    }

    /* Ordenacao e criterios de desempate (requisito 4.3). 'ind' guarda
     * POSICOES no vetor de tarefas; depois de ordenar, ind[0] e a posicao da
     * tarefa mais prioritaria. */
    {
        const Escalonador *rm = escalonador_buscar("RM");
        TCB t[3];
        Estado e;
        int ind[3], primeiro;

        memset(t, 0, sizeof t);
        memset(&e, 0, sizeof e);
        e.tarefas = t;
        e.ntarefas = 3;
        e.ncpus = 1;
        /* Ids em texto; sem eles as tres tarefas teriam o MESMO id ("") e
         * o sorteio nao teria como escolher. */
        strcpy(t[0].id, "1"); strcpy(t[1].id, "2"); strcpy(t[2].id, "3");

        /* Sem empate: periodos 12, 6 e 9 -> posicoes na ordem 1, 2, 0. */
        t[0].periodo = 12; t[1].periodo = 6; t[2].periodo = 9;
        ind[0] = 0; ind[1] = 1; ind[2] = 2;
        escalonador_ordenar(rm, &e, ind, 3);
        assert(ind[0] == 1 && ind[1] == 2 && ind[2] == 0);

        /* Daqui em diante todas tem o MESMO periodo: o RM empata, e so os
         * criterios de desempate decidem. Cada bloco muda UM campo. */
        t[0].periodo = t[1].periodo = t[2].periodo = 10;
        t[0].prazo   = t[1].prazo   = t[2].prazo   = 10;
        t[0].duracao = t[1].duracao = t[2].duracao = 2;

        t[2].estado = EST_EXECUTANDO;            /* (1) quem ja executava */
        ind[0] = 0; ind[1] = 1; ind[2] = 2;
        escalonador_ordenar(rm, &e, ind, 3);
        assert(ind[0] == 2);
        t[2].estado = EST_INATIVA;

        t[1].prazo = 5;                          /* (2) menor prazo */
        ind[0] = 0; ind[1] = 1; ind[2] = 2;
        escalonador_ordenar(rm, &e, ind, 3);
        assert(ind[0] == 1);
        t[1].prazo = 10;

        t[0].ingresso = 4; t[1].ingresso = 4;    /* (3) quem chegou antes */
        ind[0] = 0; ind[1] = 1; ind[2] = 2;
        escalonador_ordenar(rm, &e, ind, 3);
        assert(ind[0] == 2);
        t[0].ingresso = 0; t[1].ingresso = 0;

        t[0].duracao = 1;                        /* (4) menor duracao */
        ind[0] = 0; ind[1] = 1; ind[2] = 2;
        escalonador_ordenar(rm, &e, ind, 3);
        assert(ind[0] == 0);
        t[0].duracao = 2;

        /* (5) empate em tudo: o sorteio decide. O vencedor tem que ser o
         * mesmo se as duas tarefas entrarem na ordem contraria, e o mesmo
         * se a ordenacao for repetida (a simulacao retrocede e avanca). */
        ind[0] = 0; ind[1] = 1;
        escalonador_ordenar(rm, &e, ind, 2);
        primeiro = ind[0];
        ind[0] = 1; ind[1] = 0;
        escalonador_ordenar(rm, &e, ind, 2);
        assert(ind[0] == primeiro);
        escalonador_ordenar(rm, &e, ind, 2);
        assert(ind[0] == primeiro);

        /* Marcador do sorteio (4.3-5): com 1 CPU so a vencedora e marcada;
         * com 2 CPUs as duas executam, ninguem ganhou nada na sorte, e a
         * marca antiga tem que ser apagada. */
        assert(t[ind[0]].sorteada == 1 && t[ind[1]].sorteada == 0);
        e.ncpus = 2;
        escalonador_ordenar(rm, &e, ind, 2);
        assert(t[0].sorteada == 0 && t[1].sorteada == 0);
        e.ncpus = 1;

        /* Tres empatadas, 1 CPU: so a que ficou com a vaga e marcada. A
         * segunda tambem empata com a terceira, mas as duas estao esperando. */
        ind[0] = 0; ind[1] = 1; ind[2] = 2;
        escalonador_ordenar(rm, &e, ind, 3);
        assert(t[ind[0]].sorteada == 1);
        assert(t[ind[1]].sorteada == 0 && t[ind[2]].sorteada == 0);

        /* Tres empatadas, 2 CPUs: as duas com vaga ganharam da terceira na
         * sorte, entao as duas sao marcadas. */
        e.ncpus = 2;
        ind[0] = 0; ind[1] = 1; ind[2] = 2;
        escalonador_ordenar(rm, &e, ind, 3);
        assert(t[ind[0]].sorteada == 1 && t[ind[1]].sorteada == 1);
        assert(t[ind[2]].sorteada == 0);
        e.ncpus = 1;

        /* Quem ganhou a vaga por um criterio (aqui, menor duracao) NAO e
         * marcada: nao houve sorteio na disputa pela CPU. */
        t[0].duracao = 1;
        ind[0] = 0; ind[1] = 1; ind[2] = 2;
        escalonador_ordenar(rm, &e, ind, 3);
        assert(ind[0] == 0);
        assert(t[0].sorteada == 0 && t[1].sorteada == 0 && t[2].sorteada == 0);
        t[0].duracao = 2;

        /* Marca antiga em tarefa que nem e mais candidata (terminou): tem
         * que ser apagada mesmo estando fora de 'ind'. */
        t[2].sorteada = 1;
        ind[0] = 0; ind[1] = 1;
        escalonador_ordenar(rm, &e, ind, 2);
        assert(t[2].sorteada == 0);

        /* Vetor vazio ou com uma tarefa: nao pode quebrar. */
        escalonador_ordenar(rm, &e, ind, 0);
        escalonador_ordenar(rm, &e, ind, 1);
    }

    printf("autoteste: interface do escalonador ... ok\n");
}

/* Parser do arquivo de configuracao (config.h). Como config_carregar_texto
 * recebe TEXTO, o teste nao precisa de arquivo nenhum. */
static void teste_config(void)
{
    /* Uma string com as regras que mais quebram: algoritmo em minusculas
     * (3.3.2), linha com e sem ';' final (3.3.3), linha em branco, espacos
     * nos campos e comentario (3.3.6), CRLF de arquivo do Windows, cor e
     * prazo vazios (3.2) e uma tarefa aperiodica (req. B 1.2). */
    static const char texto[] =
        "\xEF\xBB\xBF"                       /* BOM: tem que ser pulado */
        "# comentario\r\n"
        " edf ; 3 ; 2 ;\r\n"
        "\r\n"
        "1;FF0000;0;3;10;8;\r\n"
        " 2 ; ; 1 ; 2 ; 5 \r\n"
        "3;00FF00;0;1;0;7\r\n";
    static Diagnostico d;                    /* static: sao ~25 KB */
    static char grande[8192];
    Estado e;
    int i, pos;

    memset(&d, 0, sizeof d);
    assert(config_carregar_texto(texto, &e, &d) == 1);
    assert(d.n_erros == 0 && d.n_avisos == 1);          /* sem servidor */
    assert(strcmp(e.algoritmo, "EDF") == 0);
    assert(e.quantum == 3 && e.ncpus == 2 && e.tick == 0);
    assert(e.ntarefas == 3);
    assert(e.tarefas[0].tipo == TIPO_PERIODICA);
    assert(e.tarefas[2].tipo == TIPO_APERIODICA && e.tarefas[2].prazo == 7);
    assert(strcmp(e.tarefas[0].id, "1") == 0 && e.tarefas[0].r == 0xFF && e.tarefas[0].prazo == 8);
    assert(strcmp(e.tarefas[1].id, "2") == 0 && e.tarefas[1].r == PADRAO_COR_R);
    assert(e.tarefas[1].ingresso == 1 && e.tarefas[1].duracao == 2);
    assert(e.tarefas[1].prazo == 5);                    /* vazio = periodo */
    assert(e.tarefas[0].cpu == -1 && e.tarefas[0].estado == EST_INATIVA);
    /* O 0 ESCRITO e intencional: o unico aviso e o de que nenhum servidor
     * vai executar a aperiodica (req. B 1.1). */
    assert(strstr(d.avisos[0], "nenhum servidor") != NULL);
    assert(e.cpus[1].id == 1 && e.cpus[1].tarefa == -1);
    estado_liberar(&e);

    /* Fim de linha so CR (Mac antigo): cada CR e uma linha, e os avisos
     * dizem a linha certa (a 3a, com duracao 0). */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;2;1\rt1;;0;2;10;10\rt2;;0;0;20\r", &e, &d) == 1);
    assert(e.ntarefas == 2 && strcmp(e.tarefas[1].id, "t2") == 0);
    assert(d.n_avisos == 1 && strstr(d.avisos[0], "linha 3: duracao"));
    estado_liberar(&e);

    /* Sem a linha de parametros: a 1a linha tem 5 campos, entao e TAREFA.
     * Valem os padroes RM;2;1, com aviso, e a t1 nao some. */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("# so tarefas\nt1;;0;1;4\nt2;;0;1;5", &e, &d) == 1);
    assert(e.ntarefas == 2 && strcmp(e.tarefas[0].id, "t1") == 0);
    assert(strcmp(e.algoritmo, "RM") == 0 && e.quantum == 2 && e.ncpus == 1);
    assert(d.n_avisos == 1 && strstr(d.avisos[0], "linha 2: falta a linha de parametros"));
    estado_liberar(&e);

    /* Cabecalho vazio: valem os padroes (3.2). */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto(";;\n7;;0;1;4", &e, &d) == 1);
    assert(strcmp(e.algoritmo, PADRAO_ALGORITMO) == 0);
    assert(e.quantum == PADRAO_QUANTUM && e.ncpus == PADRAO_CPUS);
    estado_liberar(&e);

    /* Periodo em branco: vale o padrao 0 (aperiodica), e o aviso diz que o
     * 0 veio do padrao (o usuario pode ter esquecido o campo). */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("rm;2;1\n1;;0;1;5;5\n2;;0;1;;", &e, &d) == 1);
    assert(e.ntarefas == 2 && d.n_avisos == 2);
    assert(e.tarefas[1].tipo == TIPO_APERIODICA);
    assert(strstr(d.avisos[0], "periodo nao informado") != NULL);
    estado_liberar(&e);

    /* Arquivo com campos ruins CARREGA (req. 3.3.7; os arquivos do
     * professor tem erros de proposito): um aviso por problema, cada campo
     * com o valor usado. Cor -> padrao; duracao "abc" -> 1 (minimo);
     * id repetido -> "<id>_<linha>". */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;2;1\n1;XYZ;0;1;4\n2;;0;abc;4\n3;;0;1;4\n3;;0;1;4",
                                 &e, &d) == 1);
    assert(d.n_erros == 0 && d.n_avisos == 3 && e.ntarefas == 4);
    assert(e.tarefas[0].r == PADRAO_COR_R && e.tarefas[0].g == PADRAO_COR_G);
    assert(e.tarefas[1].duracao == 1 && strstr(d.avisos[1], "usado 1"));
    assert(strcmp(e.tarefas[3].id, "3_5") == 0 && strstr(d.avisos[2], "repetido"));
    /* Req. 2.1: sem cor (ou cor invalida), cada uma recebe uma cor da
     * paleta que nenhuma outra usa; as 4 ficam com cores diferentes. */
    for (i = 0; i < 4; i++)
        for (pos = i + 1; pos < 4; pos++)
            assert(e.tarefas[i].r != e.tarefas[pos].r || e.tarefas[i].g != e.tarefas[pos].g ||
                   e.tarefas[i].b != e.tarefas[pos].b);
    estado_liberar(&e);

    /* Cor escrita fica, e a paleta pula a que ja esta em uso: a 2 (sem cor)
     * nao fica com o azul padrao, que a 1 escreveu. */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;2;1\n1;3B82F6;0;1;4\n2;;0;1;4", &e, &d) == 1);
    assert(e.tarefas[0].r == PADRAO_COR_R && e.tarefas[1].r != PADRAO_COR_R);
    estado_liberar(&e);

    /* Continua ERRO so o que nao tem valor adequado: vazio, sem tarefas e
     * binario (caractere de controle). */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("", &e, &d) == 0 && d.n_erros == 1);
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;2;1\n", &e, &d) == 0);           /* sem tarefas */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;2;1\n1;;0;1;4\x01\x02", &e, &d) == 0);
    assert(d.n_erros == 1 && strstr(d.erros[0], "nao parece texto"));

    /* 0 CPUs: aviso, e vale o minimo (1). */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;2;0\n1;;0;1;4", &e, &d) == 1);
    assert(e.ncpus == 1 && d.n_erros == 0 && strstr(d.avisos[0], "qtde_cpus"));
    estado_liberar(&e);

    /* Periodo que nao e numero: aviso com o padrao (0, aperiodica), e a
     * mensagem traz o numero da linha contando as linhas em branco, para
     * bater com o editor do usuario. */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;2;1\n\n1;;0;1;x", &e, &d) == 1);
    assert(d.n_erros == 0 && strstr(d.avisos[0], "linha 3") != NULL);
    assert(e.tarefas[0].tipo == TIPO_APERIODICA);
    estado_liberar(&e);

    /* [6.2] Lista da esporadica: instantes RELATIVOS ao ingresso viram tick
     * ABSOLUTO (ingresso 10: 0,5,12 -> 10,15,22), com espacos aceitos. Os 3
     * instantes tem que estar la: pega um laco que para no primeiro. */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;0;1\n1;;0;1;4\ne1;;10;1;-5;;0, 5 ,12", &e, &d) == 1);
    assert(e.tarefas[1].tipo == TIPO_ESPORADICA && e.tarefas[1].n_instantes == 3);
    assert(e.tarefas[1].instantes[0] == 10 && e.tarefas[1].instantes[1] == 15 &&
           e.tarefas[1].instantes[2] == 22);
    assert(strcmp(e.tarefas[1].eventos, "0, 5 ,12") == 0); /* o texto fica inteiro */
    estado_liberar(&e);

    /* [6.2] Pedaco que nao e instante ("x", negativo, "5a"): so ELE e
     * ignorado, com aviso que cita o pedaco ruim (e nao o id no lugar
     * dele). Sem nenhum instante bom ("-3"), a esporadica e ignorada. */
    {
        static const char *ruins[] = {"0,x", "-3", "0,5a"};
        static const int sobram[] = {1, 0, 1};
        static char linha[2048];
        int k, pos;

        for (k = 0; k < (int)(sizeof ruins / sizeof *ruins); k++)
        {
            snprintf(linha, sizeof linha, "RM;0;1\n1;;0;1;4\ne1;;10;1;-5;;%s", ruins[k]);
            memset(&d, 0, sizeof d);
            assert(config_carregar_texto(linha, &e, &d) == 1 && d.n_erros == 0);
            assert(e.ntarefas == 1 + sobram[k]);
            estado_liberar(&e);
        }
        memset(&d, 0, sizeof d);
        assert(config_carregar_texto("RM;0;1\n1;;0;1;4\ne1;;0;1;-5;;0,x", &e, &d) == 1);
        assert(strstr(d.avisos[0], "evento \"x\"") != NULL);
        estado_liberar(&e);

        /* Lista separada por ';' (engano comum): lida como ',', com aviso,
         * e a esporadica carrega com os 3 instantes. */
        memset(&d, 0, sizeof d);
        assert(config_carregar_texto("RM;0;1\n1;;0;1;4\ne1;;0;1;-5;;0;5;10", &e, &d) == 1);
        assert(e.ntarefas == 2 && e.tarefas[1].n_instantes == 3 && e.tarefas[1].instantes[2] == 10);
        assert(strstr(d.avisos[0], "separada por ';'") != NULL);
        estado_liberar(&e);

        /* Arquivo no formato do enunciado nunca e recusado (req. 3.3.7):
         * fora de ordem e ORDENADA com aviso; ",," e virgula no fim sao
         * ignorados (como espacos, 3.3.6); lista vazia so IGNORA a tarefa. */
        memset(&d, 0, sizeof d);
        assert(config_carregar_texto("RM;0;1\n1;;0;1;4\ne1;;0;1;-5;;10,,0,5,\ne2;;0;1;-5;;",
                                     &e, &d) == 1);
        assert(e.ntarefas == 2 && e.tarefas[1].n_instantes == 3);
        assert(e.tarefas[1].instantes[0] == 0 && e.tarefas[1].instantes[2] == 10);
        assert(strstr(d.avisos[0], "fora de ordem; usados em ordem crescente"));
        assert(strstr(d.avisos[1], "\"e2\" esporadica ignorada: lista_eventos sem nenhuma"));
        estado_liberar(&e);

        /* Sem limite de ocorrencias (req. 3.3.5): 300 instantes, um texto bem
         * maior que os 255 caracteres que a tela guarda. Todos sao lidos, e o
         * aviso diz que so a TELA foi cortada. */
        pos = snprintf(linha, sizeof linha, "RM;0;1\n1;;0;1;4\ne1;;0;1;-1;;0");
        for (k = 1; k < 300; k++)
            pos += snprintf(linha + pos, sizeof linha - (size_t)pos, ",%d", k);
        memset(&d, 0, sizeof d);
        assert(config_carregar_texto(linha, &e, &d) == 1);
        assert(e.tarefas[1].n_instantes == 300 && e.tarefas[1].instantes[299] == 299);
        assert(strstr(d.avisos[0], "todos os instantes foram lidos"));

        /* Cada foto tem a SUA copia dos instantes (estado_clonar): liberar
         * o original nao estraga o clone. */
        {
            Estado c = estado_clonar(&e);
            assert(c.ntarefas == 2 && c.tarefas[1].instantes != e.tarefas[1].instantes);
            estado_liberar(&e);
            assert(c.tarefas[1].instantes[299] == 299);
            estado_liberar(&c);
        }
    }

    /* [6.3] Intervalo minimo violado (|P| = 5, ocorrencias a 3 ticks): so a
     * esporadica e IGNORADA, com aviso; o arquivo carrega. Iguais ("5,5",
     * distancia 0) tambem violam. Exatamente |P| (0,5,10) passa: e ">=". */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;0;1\n1;;0;1;4\ne1;;10;1;-5;;0,5,8\ne2;;0;1;-5;;5,5", &e, &d) == 1);
    assert(e.ntarefas == 1 && d.n_erros == 0);
    assert(strstr(d.avisos[0], "\"e1\" esporadica ignorada") &&
           strstr(d.avisos[0], "em 5 e 8 estao a 3 ticks; o intervalo minimo e 5"));
    assert(strstr(d.avisos[1], "\"e2\" esporadica ignorada"));
    estado_liberar(&e);

    /* [6.5] Prazo padrao: esporadica vazio = |P| e 0 escrito = |P| com aviso;
     * aperiodica vazio = 0 (sem prazo). A 1a chegada da esporadica e o 1o
     * instante da lista, e nao o ingresso. */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;0;1\n1;;0;1;4\ne1;;10;1;-5;;3,8\ne2;;0;1;-5;0;0,10\na1;;0;1;0",
                                 &e, &d) == 1);
    assert(e.ntarefas == 4 && e.tarefas[1].instantes[0] == 13 && e.tarefas[1].instantes[1] == 18);
    assert(e.tarefas[1].proxima_ativacao == 13);
    assert(e.tarefas[1].prazo == 5 && e.tarefas[2].prazo == 5 && e.tarefas[3].prazo == 0);
    assert(strstr(d.avisos[0], "assumido prazo = |periodo| (5)"));
    estado_liberar(&e);

    /* Tres decisoes de projeto, na mesma leitura:
     *  - quantum 0 e aceito (significa "sem limite de quantum");
     *  - prazo 0 escrito NAO recusa o arquivo: vira o periodo, com aviso;
     *  - a lista de eventos fica inteira, com os ';' do meio, e sem o ';'
     *    final (3.3.3 e 3.3.5). */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;0;1\n"
                                 "1;;0;1;6;0\n"
                                 "2;;0;1;8;8;IO:2-1;IO:3-2;ML1:4;\n"
                                 "3;;0;1;9;9;\n", &e, &d) == 1);
    assert(e.quantum == 0);
    assert(e.tarefas[0].prazo == 6 && d.n_avisos == 1 && d.n_erros == 0);
    assert(strcmp(e.tarefas[1].eventos, "IO:2-1;IO:3-2;ML1:4") == 0);
    assert(e.tarefas[2].eventos[0] == '\0');
    estado_liberar(&e);

    /* O arquivo do professor tem ~4 KB: ~190 tarefas tem que caber, o vetor
     * cresce sozinho (3.3.1). */
    pos = snprintf(grande, sizeof grande, "RM;2;4\n");
    for (i = 1; i <= 190; i++)
        pos += snprintf(grande + pos, sizeof grande - (size_t)pos, "%d;A0B0C0;0;1;%d;%d;\n", i, i + 5, i + 5);
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto(grande, &e, &d) == 1);
    assert(e.ntarefas == 190 && strcmp(e.tarefas[189].id, "190") == 0 && e.tarefas[189].periodo == 195);
    estado_liberar(&e);

    /* ID EM TEXTO (ajuste da defesa A). Ordem natural: os trechos de numero
     * valem como numero, e maiusculas nao contam. */
    assert(id_comparar("t2", "t10") < 0);     /* com strcmp daria > 0 */
    assert(id_comparar("t10", "t2") > 0);
    assert(id_comparar("2", "10") < 0);       /* ids so de numeros (Projeto A) */
    assert(id_comparar("a", "B") < 0);        /* sem diferenciar maiusculas */
    assert(id_comparar("t1", "t1x") < 0);     /* o mais curto vem antes */
    assert(id_comparar("t06", "t06") == 0);

    /* O id entra como foi escrito, com letras, numeros, '_' e '-'. */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;0;1\nt06;;0;1;4\nBS_01;;0;1;5\n7;;0;1;6", &e, &d) == 1);
    assert(e.ntarefas == 3 && strcmp(e.tarefas[0].id, "t06") == 0);
    assert(strcmp(e.tarefas[1].id, "BS_01") == 0 && strcmp(e.tarefas[2].id, "7") == 0);
    estado_liberar(&e);

    /* BS nao tem capacidade: duracao 0 e aceita SEM aviso de duracao; numa
     * tarefa comum continua o minimo 1, com aviso. */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;0;1\nt1;;0;1;4\nBS01;;0;0;0\nt2;;0;0;4", &e, &d) == 1);
    assert(e.tarefas[1].tipo_servidor == SERV_BS && e.tarefas[1].duracao == 0);
    assert(e.tarefas[2].duracao == 1 && d.n_avisos == 1 && strstr(d.avisos[0], "linha 4: duracao"));
    estado_liberar(&e);

    /* "T06" e "t06" sao o MESMO id (3.3.2): a segunda vira "T06_3". */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;0;1\nt06;;0;1;4\nT06;;0;1;4", &e, &d) == 1);
    assert(d.n_erros == 0 && strstr(d.avisos[0], "repetido") != NULL);
    assert(e.ntarefas == 2 && strcmp(e.tarefas[1].id, "T06_3") == 0);
    estado_liberar(&e);

    /* Ids consertados, cada um com aviso: vazio -> "L<linha>", caractere
     * proibido -> '_', maior que 15 letras -> cortado. */
    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;0;1\n;;0;1;4\nt 1;;0;1;4\n"
                                 "abcdefghijklmnop;;0;1;4", &e, &d) == 1);
    assert(d.n_erros == 0 && d.n_avisos == 3 && e.ntarefas == 3);
    assert(strcmp(e.tarefas[0].id, "L2") == 0 && strcmp(e.tarefas[1].id, "t_1") == 0 &&
           strcmp(e.tarefas[2].id, "abcdefghijklmno") == 0);
    assert(strstr(d.avisos[0], "vazio") && strstr(d.avisos[1], "letras") &&
           strstr(d.avisos[2], "15"));
    estado_liberar(&e);

    printf("autoteste: arquivo de configuracao ... ok\n");
}

/* sim_iniciar (kernel.h): monta a simulacao a partir do Estado lido. */
static void teste_sim_iniciar(void)
{
    static Diagnostico d;
    Simulacao s;
    Estado e;

    memset(&d, 0, sizeof d);
    assert(config_carregar_texto("RM;2;1\n1;;0;2;5\n2;;3;1;4", &e, &d) == 1);

    /* Algoritmo inexistente NAO recusa (req. 3.3.7): aviso com a lista dos
     * disponiveis, e a simulacao roda com o padrao (RM). */
    memset(&s, 0, sizeof s);
    strcpy(e.algoritmo, "XYZ");
    assert(sim_iniciar(&s, &e, &d) == 1);
    assert(d.n_erros == 0 && strstr(d.avisos[0], "XYZ") && strstr(d.avisos[0], "EDF"));
    assert(s.esc == escalonador_buscar(PADRAO_ALGORITMO));
    assert(strcmp(s.atual.algoritmo, PADRAO_ALGORITMO) == 0);
    sim_liberar(&s);

    /* Algoritmo valido (em minusculas): historico comeca no tick 0, e a
     * tarefa que ingressa em 0 ja foi ativada; a que ingressa em 3, nao. */
    memset(&s, 0, sizeof s);
    strcpy(e.algoritmo, "rm");
    assert(sim_iniciar(&s, &e, &d) == 1);
    assert(s.esc == escalonador_buscar("RM") && s.terminada == 0);
    assert(s.n_hist == 1 && s.historico[0].tick == 0);
    /* So confere a ATIVACAO. Se ela ja ganhou CPU depende da escalonar(), que
     * e de outro card; este teste nao pode depender dela. */
    assert(s.atual.tarefas[0].estado != EST_INATIVA && s.atual.tarefas[0].deadline_abs == 5);
    assert(s.atual.tarefas[1].estado == EST_INATIVA);

    /* Copia independente: liberar o Estado original nao afeta a simulacao. */
    assert(s.atual.tarefas != e.tarefas);

    /* Carregar POR CIMA de uma simulacao que ja existe: o arquivo novo
     * substitui (e libera) a antiga. */
    strcpy(e.algoritmo, "edf");
    assert(sim_iniciar(&s, &e, &d) == 1);
    assert(s.esc == escalonador_buscar("EDF") && s.n_hist == 1 && s.atual.ntarefas == 2);

    estado_liberar(&e);
    assert(s.atual.ntarefas == 2 && strcmp(s.atual.tarefas[1].id, "2") == 0);

    /* sim_liberar deixa a Simulacao zerada ("nada carregado") e pode ser
     * chamada duas vezes sem quebrar. */
    sim_liberar(&s);
    assert(s.historico == NULL && s.n_hist == 0 && s.cap_hist == 0);
    assert(s.esc == NULL && s.atual.tarefas == NULL && s.atual.ntarefas == 0);
    sim_liberar(&s);

    printf("autoteste: sim_iniciar ... ok\n");
}

/* Carrega um texto e inicia a simulacao; o Estado lido e liberado aqui
 * porque sim_iniciar guarda uma copia. */
static void iniciar_de_texto(Simulacao *s, const char *texto)
{
    static Diagnostico d;
    Estado e;

    memset(&d, 0, sizeof d);
    memset(s, 0, sizeof *s);
    assert(config_carregar_texto(texto, &e, &d) == 1);
    assert(sim_iniciar(s, &e, &d) == 1);
    estado_liberar(&e);
}

/* Atribuicao de CPUs (escalonar, em kernel.c), vista pelo estado do tick. */
static void teste_escalonar(void)
{
    Simulacao s;
    TCB *t;
    CPU *c;

    /* 3 tarefas, 2 CPUs, RM: periodos 12, 6 e 9 -> rodam a de 6 e a de 9,
     * nessa ordem de CPU; a de 12 espera PRONTA. Nenhuma CPU ociosa. */
    iniciar_de_texto(&s, "RM;2;2\n1;;0;2;12\n2;;0;2;6\n3;;0;2;9");
    t = s.atual.tarefas; c = s.atual.cpus;
    assert(t[1].estado == EST_EXECUTANDO && t[1].cpu == 0 && c[0].tarefa == 1);
    assert(t[2].estado == EST_EXECUTANDO && t[2].cpu == 1 && c[1].tarefa == 2);
    assert(t[0].estado == EST_PRONTA && t[0].cpu == -1);
    assert(t[1].quantum_restante == 2);
    assert(c[0].ticks_desligada == 0 && c[1].ticks_desligada == 0);
    sim_liberar(&s);

    /* 1 tarefa, 3 CPUs: duas ficam desligadas e contam o tick ocioso. */
    iniciar_de_texto(&s, "RM;2;3\n1;;0;2;5");
    c = s.atual.cpus;
    assert(c[0].tarefa == 0 && c[1].tarefa == -1 && c[2].tarefa == -1);
    assert(c[0].ticks_desligada == 0 && c[1].ticks_desligada == 1 && c[2].ticks_desligada == 1);
    sim_liberar(&s);

    /* PREEMPCAO: a tarefa 1 (periodo 10) roda sozinha no tick 0; no tick 1
     * chega a tarefa 2 (periodo 4, mais prioritaria no RM) e toma a CPU. A
     * tarefa 1 volta a PRONTA guardando o que faltava executar. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;3;10\n2;;1;1;4");
    t = s.atual.tarefas; c = s.atual.cpus;
    assert(t[0].estado == EST_EXECUTANDO && c[0].tarefa == 0);
    assert(sim_avancar(&s) == 1);
    t = s.atual.tarefas; c = s.atual.cpus;
    assert(t[1].estado == EST_EXECUTANDO && t[1].cpu == 0 && c[0].tarefa == 1);
    assert(t[0].estado == EST_PRONTA && t[0].cpu == -1 && t[0].exec_restante == 2);
    /* Tick 2: a tarefa 2 terminou e a 1 retoma a CPU. */
    assert(sim_avancar(&s) == 1);
    t = s.atual.tarefas; c = s.atual.cpus;
    assert(t[1].estado == EST_INATIVA && t[0].estado == EST_EXECUTANDO && c[0].tarefa == 0);
    assert(s.n_hist == 3);
    sim_liberar(&s);

    /* FIM DA SIMULACAO: so termina quando TODAS as tarefas concluem as
     * MAX_ATIVACOES (req. 4.4). A tarefa 1 (periodo 2) acaba bem antes da 2
     * (periodo 5): enquanto a 2 nao acabar, a simulacao tem que continuar. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;1;2\n2;;0;1;5");
    while (s.atual.tarefas[0].estado != EST_CONCLUIDA)
        assert(sim_avancar(&s) == 1);
    assert(s.terminada == 0 && s.atual.tarefas[1].estado != EST_CONCLUIDA);
    while (sim_avancar(&s))
        ;
    assert(s.terminada == 1 && s.atual.tick < MAX_TICKS);
    assert(s.atual.tarefas[0].ativacoes == MAX_ATIVACOES);
    assert(s.atual.tarefas[1].ativacoes == MAX_ATIVACOES);
    assert(sim_avancar(&s) == 0);                 /* terminada: nao anda mais */
    sim_liberar(&s);

    printf("autoteste: escalonar (CPUs e preempcao) ... ok\n");
}

/* Perda de prazo (verificar_prazos) e regras que valem em TODO tick. */
static void teste_prazos(void)
{
    Simulacao s;
    int i, c, prontas, livres;

    garantir_fila(); /* usada nos dois casos que sobrecarregam (abaixo) */

    /* Prazo 4, duracao 4: termina exatamente no prazo. NAO perdeu. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;4;20;4");
    for (i = 0; i < 6; i++) {
        sim_avancar(&s);
        assert(s.atual.tarefas[0].perdeu_prazo == 0);
    }
    sim_liberar(&s);

    /* Prazo 4, duracao 5: quando o relogio chega a 4 ela ainda esta ativa,
     * entao perdeu. A marca aparece NO tick 4, o momento exato (req. 2.2),
     * e nao no 5. Com "tick > prazo" esse caso nunca seria detectado.
     * FILA, e nao RM: C 5 com prazo 4 tem densidade 1,25 e o teste de
     * escalonabilidade recusaria a tarefa (req. B 3). A FILA (garantir_fila)
     * nao tem teste, entao aceita; aqui so importa a marca de prazo
     * perdido. */
    iniciar_de_texto(&s, "FILA;0;1\n1;;0;5;20;4");
    for (i = 0; i < 3; i++)
        sim_avancar(&s);
    assert(s.atual.tick == 3 && s.atual.tarefas[0].perdeu_prazo == 0);
    sim_avancar(&s);
    assert(s.atual.tick == 4 && s.atual.tarefas[0].perdeu_prazo == 1);
    /* Quem perdeu o prazo continua executando ate terminar (req. 3.3). */
    assert(s.atual.tarefas[0].estado == EST_EXECUTANDO);
    sim_avancar(&s);
    assert(s.atual.tarefas[0].ativacoes == 1);
    sim_liberar(&s);

    /* Conta feita a mao: periodo 6, duracao 2. A 10a ativacao comeca no tick
     * 54 e termina no 56. O historico tem uma foto por tick, mais a do 0. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;2;6");
    while (sim_avancar(&s))
        ;
    assert(s.atual.tick == 56 && s.n_hist == 57);
    sim_liberar(&s);

    /* Req. 2.4: sem tempo maximo fixo. Periodo 800: a 10a chegada e no
     * tick 7200, depois dos antigos 5000. O limite vem do arquivo, entao a
     * simulacao termina sozinha, com as 10 execucoes. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;1;800");
    assert(s.limite_ticks > 7201);
    sim_executar_tudo(&s);
    assert(s.atual.tick == 7201 && s.atual.tarefas[0].ativacoes == MAX_ATIVACOES);
    assert(strstr(s.ultimo_evento, "concluida") != NULL);
    sim_liberar(&s);

    /* O limite continua existindo para o que nao termina sozinho: tarefa
     * suspensa a mao e nunca retomada. Para no limite, com aviso. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;2;5");
    {
        char m[256];
        assert(sim_editar_tarefa(&s, "1", "estado", "suspensa", m, sizeof m));
    }
    sim_executar_tudo(&s);
    assert(s.terminada == 1 && s.atual.tick == s.limite_ticks);
    assert(strstr(s.ultimo_evento, "interrompida") != NULL);
    sim_liberar(&s);

    /* Requisito 1.2: em nenhum tick pode haver tarefa PRONTA e CPU ociosa
     * ao mesmo tempo. Conferido do tick 0 ate o fim da simulacao. */
    iniciar_de_texto(&s, "RM;2;2\n1;;0;2;6\n2;;0;3;9\n3;;0;2;12;10\n4;;4;1;8");
    do {
        prontas = livres = 0;
        for (i = 0; i < s.atual.ntarefas; i++)
            prontas += (s.atual.tarefas[i].estado == EST_PRONTA);
        for (c = 0; c < s.atual.ncpus; c++)
            livres += (s.atual.cpus[c].tarefa == -1);
        assert(prontas == 0 || livres == 0);
    } while (sim_avancar(&s));
    sim_liberar(&s);

    /* Nenhuma chegada some (execucoes pendentes). Carga de 120% em 1 CPU:
     * a T3 ainda esta atrasada quando chega o proximo periodo dela. Cada
     * chegada tem de estar em UM de tres lugares: ja terminou (ativacoes),
     * esta em andamento (1, se ativa) ou esta na fila (pendentes). Por isso
     * a conta fecha em TODO tick; se uma chegada fosse descartada, o lado
     * direito ficaria menor. Tarefa CONCLUIDA fica de fora: depois das 10
     * execucoes as chegadas deixam de contar. FILA pelo mesmo motivo do
     * prazo 4 acima: com RM a T2 seria recusada (0,9 > 0,828). */
    iniciar_de_texto(&s, "FILA;0;1\n1;;0;2;4;4\n2;;0;2;5;5\n3;;0;3;10;10");
    do {
        for (i = 0; i < s.atual.ntarefas; i++) {
            const TCB *x = &s.atual.tarefas[i];
            int chegadas, ativa;

            if (s.atual.tick < x->ingresso || x->estado == EST_CONCLUIDA)
                continue;
            chegadas = (s.atual.tick - x->ingresso) / x->periodo + 1;
            ativa = x->estado == EST_PRONTA || x->estado == EST_EXECUTANDO ||
                    x->estado == EST_SUSPENSA;
            assert(chegadas == x->ativacoes + ativa + x->pendentes);
        }
    } while (sim_avancar(&s));
    /* E a T3 (posicao 2) fez as 10 execucoes, nenhuma perdida. */
    assert(s.atual.tarefas[2].ativacoes == 10);
    sim_liberar(&s);

    printf("autoteste: prazos e simulacao completa ... ok\n");
}

/* Edicao manual (req. 3.4): recusas com motivo e aceites. */
static void teste_editar(void)
{
    Simulacao s;
    char m[256];

    /* Tarefa 1 ativa no tick 0; tarefa 2 so ingressa no 3 (INATIVA). */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;2;6\n2;;3;1;8");
    assert(!sim_editar_tarefa(&s, "1", "prazo", "abc", m, sizeof m));
    assert(!sim_editar_tarefa(&s, "1", "prazo", "99999999999", m, sizeof m));
    assert(strstr(m, "inteiro valido"));
    assert(!sim_editar_tarefa(&s, "1", "prazo", "-1", m, sizeof m));
    assert(!sim_editar_tarefa(&s, "1", "cor", "1", m, sizeof m) && strstr(m, "Campo"));
    assert(!sim_editar_tarefa(&s, "1", "estado", "executando", m, sizeof m));
    assert(!sim_editar_tarefa(&s, "1", "estado", "xyz", m, sizeof m));
    assert(!sim_editar_tarefa(&s, "2", "exec_restante", "1", m, sizeof m));

    /* Nome do estado em minusculas vale; INATIVA -> PRONTA e chegada antecipada. */
    assert(sim_editar_tarefa(&s, "2", "estado", "pronta", m, sizeof m));
    assert(s.atual.tarefas[1].estado == EST_PRONTA);
    assert(s.atual.tarefas[1].exec_restante == 1);
    assert(sim_editar_tarefa(&s, "1", "prazo", "7", m, sizeof m));
    assert(s.atual.tarefas[0].prazo == 7);

    /* Troca de algoritmo NO TICK 0: vale ja para o primeiro intervalo. A
     * tarefa 1 tem o menor periodo (ganha no RM); a 2 tem o menor prazo
     * (ganha no EDF). Uma CPU so: da para ver quem ficou com ela. */
    {
        Simulacao z;
        memset(&z, 0, sizeof z);
        iniciar_de_texto(&z, "RM;0;1\n1;;0;1;5;5\n2;;0;1;10;3");
        assert(z.atual.tarefas[0].estado == EST_EXECUTANDO);
        assert(sim_trocar_algoritmo(&z, "edf", m, sizeof m));
        assert(z.atual.tarefas[1].estado == EST_EXECUTANDO && z.atual.cpus[0].tarefa == 1);
        assert(z.atual.tarefas[0].estado == EST_PRONTA && z.atual.tarefas[0].cpu == -1);
        assert(z.atual.cpus[0].ticks_desligada == 0);
        /* A foto do tick 0 foi trocada: o Gantt mostra a escolha nova. */
        assert(z.n_hist == 1 && z.historico[0].tarefas[1].estado == EST_EXECUTANDO);
        assert(strstr(z.ultimo_evento, "tick 0") != NULL);
        /* Depois do tick 0 a troca NAO mexe no intervalo em curso. */
        assert(sim_avancar(&z));
        {
            int na_cpu = z.atual.cpus[0].tarefa;
            assert(sim_trocar_algoritmo(&z, "rm", m, sizeof m));
            assert(z.atual.cpus[0].tarefa == na_cpu);
        }
        sim_liberar(&z);
    }

    /* Troca de algoritmo (req. 3.1): nome oficial, recusa com a lista. */
    assert(!sim_trocar_algoritmo(&s, "fifo", m, sizeof m) && strstr(m, "EDF"));
    assert(sim_avancar(&s));
    assert(sim_trocar_algoritmo(&s, "edf", m, sizeof m));
    assert(strcmp(s.atual.algoritmo, "EDF") == 0);
    assert(strcmp(s.historico[s.n_hist - 1].algoritmo, "EDF") == 0);
    /* Retroceder para antes da troca desfaz a troca. */
    assert(sim_avancar(&s) && sim_retroceder(&s) && sim_retroceder(&s));
    assert(strcmp(s.atual.algoritmo, "RM") == 0 && s.esc == escalonador_buscar("RM"));
    sim_liberar(&s);
    assert(!sim_trocar_algoritmo(&s, "RM", m, sizeof m)); /* nada carregado */

    /* Duracao (req. 1.5.2, "caracteristicas"): vale a partir da PROXIMA
     * chegada; a execucao em andamento nao muda. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;3;10;10");
    assert(s.atual.tarefas[0].exec_restante == 3);
    assert(!sim_editar_tarefa(&s, "1", "duracao", "0", m, sizeof m));   /* < 1 */
    assert(!sim_editar_tarefa(&s, "1", "duracao", "abc", m, sizeof m)); /* texto */
    assert(sim_editar_tarefa(&s, "1", "duracao", "5", m, sizeof m));
    assert(s.atual.tarefas[0].duracao == 5);
    assert(s.atual.tarefas[0].exec_restante == 3); /* a atual nao mudou */

    /* Avanca ate a proxima chegada (periodo 10): a execucao nova ja vem
     * com a duracao nova. */
    while (s.atual.tick < 10)
        assert(sim_avancar(&s));
    assert(s.atual.tarefas[0].exec_restante == 5);

    /* O limite do tempo restante e a duracao da execucao EM ANDAMENTO:
     * com duracao 2 e 5 restantes, o restante 4 tem de ser aceito, e o 6
     * (mais que os 5 da execucao atual) recusado. */
    assert(sim_editar_tarefa(&s, "1", "duracao", "2", m, sizeof m));
    assert(sim_editar_tarefa(&s, "1", "exec_restante", "4", m, sizeof m));
    assert(s.atual.tarefas[0].exec_restante == 4);
    assert(!sim_editar_tarefa(&s, "1", "exec_restante", "6", m, sizeof m));
    sim_liberar(&s);

    /* EDITAR O PERIODO (ajuste da defesa A). A proxima chegada fica guardada
     * no TCB; o periodo novo conta a partir da ULTIMA chegada. */
    {
        Simulacao z;
        int k;
        memset(&z, 0, sizeof z);
        iniciar_de_texto(&z, "RM;0;1\n1;;0;1;10;10");
        /* Chegou no tick 0; a seguinte ja esta agendada para o 10. */
        assert(z.atual.tarefas[0].proxima_ativacao == 10);
        for (k = 0; k < 4; k++)
            assert(sim_avancar(&z));                       /* tick 4 */
        assert(!sim_editar_tarefa(&z, "1", "periodo", "0", m, sizeof m));   /* aperiodica: Projeto B */
        assert(!sim_editar_tarefa(&z, "1", "periodo", "abc", m, sizeof m));
        /* 10 -> 6: ultima chegada no 0, entao a proxima passa a ser no 6. */
        assert(sim_editar_tarefa(&z, "1", "periodo", "6", m, sizeof m));
        assert(z.atual.tarefas[0].periodo == 6 && z.atual.tarefas[0].proxima_ativacao == 6);
        /* O prazo era igual ao periodo (Di = Pi): acompanha. A execucao em
         * andamento (chegou no tick 0) mantem o deadline antigo, 0 + 10. */
        assert(z.atual.tarefas[0].prazo == 6 && z.atual.tarefas[0].deadline_abs == 10);
        assert(sim_avancar(&z) && sim_avancar(&z));        /* tick 6: chegou */
        assert(z.atual.tarefas[0].ativacao == 6 && z.atual.tarefas[0].proxima_ativacao == 12);
        assert(z.atual.tarefas[0].deadline_abs == 12);     /* chegada nova: prazo novo (6 + 6) */
        for (k = 0; k < 5; k++)
            assert(sim_avancar(&z));                       /* tick 11 */
        /* 6 -> 3: a conta daria tick 9, que ja passou. Chega no tick seguinte. */
        assert(sim_editar_tarefa(&z, "1", "periodo", "3", m, sizeof m));
        assert(z.atual.tarefas[0].proxima_ativacao == 12);
        /* Retroceder desfaz a edicao: a foto do tick 10 ainda tem periodo 6. */
        assert(sim_retroceder(&z) && z.atual.tarefas[0].periodo == 6);
        sim_liberar(&z);

        /* Prazo DIFERENTE do periodo (Di = 4 < Pi = 10): escolha explicita
         * do arquivo, nao acompanha a edicao do periodo. */
        memset(&z, 0, sizeof z);
        iniciar_de_texto(&z, "RM;0;1\n1;;0;1;10;4");
        assert(sim_editar_tarefa(&z, "1", "periodo", "8", m, sizeof m));
        assert(z.atual.tarefas[0].periodo == 8 && z.atual.tarefas[0].prazo == 4);
        sim_liberar(&z);

        /* Editar ANTES do ingresso: a 1a chegada continua no ingresso. */
        memset(&z, 0, sizeof z);
        iniciar_de_texto(&z, "RM;0;1\n1;;5;1;10;10");
        assert(sim_editar_tarefa(&z, "1", "periodo", "4", m, sizeof m));
        assert(z.atual.tarefas[0].proxima_ativacao == 5 && z.atual.tarefas[0].periodo == 4);
        for (k = 0; k < 9; k++)
            assert(sim_avancar(&z));                       /* tick 9: chegou no 5 e no 9 */
        assert(z.atual.tarefas[0].proxima_ativacao == 13);
        sim_liberar(&z);
    }

    /* ALTERAR A QUANTIDADE DE CPUs (ajuste da defesa A). Tres tarefas de
     * duracao 3 e uma CPU: so a de menor periodo executa. */
    {
        Simulacao z;
        FILE *g;
        static char svg[60000];
        size_t n;
        int k, exec = 0;
        memset(&z, 0, sizeof z);
        assert(!sim_alterar_cpus(&z, 2, m, sizeof m));     /* nada carregado */
        iniciar_de_texto(&z, "RM;0;1\n1;;0;3;10\n2;;0;3;12\n3;;0;3;14");
        assert(!sim_alterar_cpus(&z, 0, m, sizeof m));
        assert(!sim_alterar_cpus(&z, 1, m, sizeof m) && strstr(m, "ja tem"));
        assert(!sim_alterar_cpus(&z, MAX_CPUS + 1, m, sizeof m));
        assert(z.atual.ncpus == 1);                        /* recusada: nada mudou */

        /* 1 -> 3: as duas que esperavam ganham CPU NA HORA (req. 1.2), e a
         * foto do tick 0 passa a ter 3 CPUs. */
        assert(sim_alterar_cpus(&z, 3, m, sizeof m));
        assert(z.atual.ncpus == 3 && z.historico[0].ncpus == 3);
        for (k = 0; k < 3; k++)
        {
            assert(z.atual.tarefas[k].estado == EST_EXECUTANDO);
            assert(z.atual.cpus[k].tarefa >= 0 && z.atual.cpus[k].ticks_desligada == 0);
        }

        /* 3 -> 1 no tick 1: sobra uma executando; as outras voltam para a
         * fila, sem CPU. */
        assert(sim_avancar(&z));
        assert(sim_alterar_cpus(&z, 1, m, sizeof m));
        for (k = 0; k < 3; k++)
        {
            exec += (z.atual.tarefas[k].estado == EST_EXECUTANDO);
            assert(z.atual.tarefas[k].estado == EST_EXECUTANDO ||
                   (z.atual.tarefas[k].estado == EST_PRONTA && z.atual.tarefas[k].cpu == -1));
        }
        assert(exec == 1 && z.atual.cpus[0].tarefa >= 0);

        /* Retroceder desfaz: a foto do tick 0 tem 3 CPUs. */
        assert(sim_retroceder(&z) && z.atual.ncpus == 3 && z.atual.cpus[2].tarefa >= 0);

        /* 3 -> 5: as duas novas ficam desligadas, contadas UMA vez; as
         * antigas nao sao contadas de novo. */
        assert(sim_alterar_cpus(&z, 5, m, sizeof m));
        assert(z.atual.cpus[3].ticks_desligada == 1 && z.atual.cpus[4].ticks_desligada == 1);
        assert(z.atual.cpus[0].ticks_desligada == 0);
        /* Aumentar de novo no MESMO tick: as que ja estavam vazias continuam
         * com 1 (o tick nao vale por dois). */
        assert(sim_alterar_cpus(&z, 6, m, sizeof m));
        assert(z.atual.cpus[3].ticks_desligada == 1 && z.atual.cpus[5].ticks_desligada == 1);

        /* Gantt com quantidade de CPUs diferente ao longo do tempo: 6 CPUs
         * nos ticks 0 e 1, 2 CPUs do tick 2 em diante. Tem que desenhar as 6
         * linhas, marcar as que deixaram de existir e NAO ler fora do vetor. */
        assert(sim_avancar(&z) && sim_avancar(&z));
        assert(sim_alterar_cpus(&z, 2, m, sizeof m));
        assert(sim_avancar(&z));
        g = fopen("autoteste_gantt3.svg", "w+b");
        assert(g != NULL);
        assert(gantt_svg(&z, g, 0, z.n_hist - 1) == 1);
        rewind(g);
        n = fread(svg, 1, sizeof svg - 1, g);
        svg[n] = '\0';
        fclose(g);
        remove("autoteste_gantt3.svg");
        assert(strstr(svg, ">CPU 5<") != NULL && strstr(svg, ">CPU 6<") == NULL);
        assert(strstr(svg, "CPU inexistente") != NULL);
        assert(strstr(svg, "fill=\"#e4e4e4\"") != NULL);
        sim_liberar(&z);
    }

    /* [9.6] Capacidade do servidor na edição: de 0 a Cs, só PS/DS/SS. */
    {
        Simulacao v;
        char m[200];

        iniciar_de_texto(&v, "RM;0;1\nPS01;;0;2;20\nBS01;;0;1;20\nt1;;0;3;10");
        assert(sim_editar_tarefa(&v, "PS01", "capacidade", "1", m, sizeof m));
        assert(v.atual.tarefas[0].capacidade == 1);
        assert(!sim_editar_tarefa(&v, "PS01", "capacidade", "3", m, sizeof m));  /* > Cs */
        assert(!sim_editar_tarefa(&v, "PS01", "capacidade", "-1", m, sizeof m));
        assert(!sim_editar_tarefa(&v, "BS01", "capacidade", "1", m, sizeof m));
        assert(!sim_editar_tarefa(&v, "t1", "capacidade", "1", m, sizeof m));
        assert(v.atual.tarefas[0].capacidade == 1); /* recusa não muda nada */
        sim_liberar(&v);
    }

    printf("autoteste: editar tarefa ... ok\n");
}

/* Quantas vezes agulha aparece em [de, ate); ate NULL = ate o fim. */
static int contar(const char *de, const char *ate, const char *agulha)
{
    int n = 0;
    for (const char *p = strstr(de, agulha); p && (!ate || p < ate); p = strstr(p + 1, agulha))
        n++;
    return n;
}

/* gantt_svg (gantt.h): inteira, janela e intervalo invalido. Arquivo de nome
 * fixo na pasta atual: tmpfile() falha no Windows (ver gantt.h). */
static void teste_gantt(void)
{
    Simulacao s;
    FILE *f = fopen("autoteste_gantt.svg", "w+b");

    assert(f != NULL);
    iniciar_de_texto(&s, "RM;0;2\n1;FF0000;0;2;6\n2;;1;3;8");
    while (sim_avancar(&s))
        ;
    assert(gantt_svg(&s, f, 0, s.n_hist - 1) == 1);
    {
        /* Marcadores (marca_em): as tarefas chegam e terminam, então o
         * desenho completo tem de trazer ▲ (chegada) e ▼ (término). */
        static char svg[1 << 16];
        size_t n;
        rewind(f);
        n = fread(svg, 1, sizeof svg - 1, f);
        svg[n] = '\0';
        fseek(f, 0, SEEK_END); /* ler -> escrever exige reposicionar */
        assert(strstr(svg, ">▲<") != NULL && strstr(svg, ">▼<") != NULL);
        /* [9.2] Nenhuma recusada: o ⊘ so aparece uma vez, na legenda. */
        assert(strstr(svg, ">⊘<") != NULL && strstr(strstr(svg, ">⊘<") + 1, ">⊘<") == NULL);
    }
    assert(gantt_svg(&s, f, 3, 5) == 1);
    assert(gantt_svg(&s, f, 5, 3) == 0);
    assert(gantt_svg(&s, f, 0, s.n_hist) == 0);
    assert(ftell(f) > 0);
    fclose(f);
    remove("autoteste_gantt.svg");
    sim_liberar(&s);

    /* [9.2] Tarefa RECUSADA no teste de escalonabilidade (como em
     * 07_recusa_rm): t3 ganha o ⊘ no tick do ingresso (2), alem do da
     * legenda. */
    f = fopen("autoteste_gantt.svg", "w+b");
    assert(f != NULL);
    iniciar_de_texto(&s, "RM;0;1\nt1;;0;2;5\nt2;;0;2;7\nt3;;2;2;8");
    assert(s.atual.tarefas[2].estado == EST_RECUSADA);
    while (sim_avancar(&s))
        ;
    assert(gantt_svg(&s, f, 0, s.n_hist - 1) == 1);
    {
        static char svg[1 << 17];
        size_t n;
        rewind(f);
        n = fread(svg, 1, sizeof svg - 1, f);
        svg[n] = '\0';
        assert(strstr(svg, ">⊘<") != NULL && strstr(strstr(svg, ">⊘<") + 1, ">⊘<") != NULL);
    }
    fclose(f);
    remove("autoteste_gantt.svg");
    sim_liberar(&s);

    /* Troca de algoritmo (req. 3.1): a linha tracejada aparece no grafico
     * so quando ha troca. Sem troca, "stroke-dasharray" aparece UMA vez (o
     * item da legenda); com troca, DUAS (legenda + linha), com o nome novo. */
    {
        static char svg2[1 << 16];
        char m[200];
        size_t n2;
        int k;
        FILE *g = fopen("autoteste_gantt2.svg", "w+b");

        assert(g != NULL);
        iniciar_de_texto(&s, "RM;0;2\n1;FF0000;0;2;6\n2;;1;3;8");
        for (k = 0; k < 5; k++)
            assert(sim_avancar(&s));
        assert(sim_trocar_algoritmo(&s, "edf", m, sizeof m));
        while (sim_avancar(&s))
            ;
        assert(gantt_svg(&s, g, 0, s.n_hist - 1) == 1);
        rewind(g);
        n2 = fread(svg2, 1, sizeof svg2 - 1, g);
        svg2[n2] = '\0';
        assert(strstr(svg2, ">EDF<") != NULL);
        assert(strstr(strstr(svg2, "stroke-dasharray") + 1, "stroke-dasharray") != NULL);
        /* Janela que comeca DEPOIS da troca: nada a marcar, so a legenda. */
        rewind(g);
        assert(gantt_svg(&s, g, 8, s.n_hist - 1) == 1);
        n2 = (size_t)ftell(g);
        rewind(g);
        n2 = fread(svg2, 1, n2, g);
        svg2[n2] = '\0';
        assert(strstr(strstr(svg2, "stroke-dasharray") + 1, "stroke-dasharray") == NULL);
        fclose(g);
        remove("autoteste_gantt2.svg");
        sim_liberar(&s);
    }

    /* [9.1][9.2][9.3] Servidor no Gantt. O nucleo ainda nao faz o servidor
     * atender (grupo 7), entao o historico e montado a mao: PS01 (indice 0)
     * atende a1 nos ticks 3 a 5 e recarrega no tick 7. O SVG (o mesmo da
     * exportacao) traz o retangulo, a ↓ e a ↻ uma vez cada no grafico, alem
     * dos itens da legenda; a linha do servidor NAO ganha o ▲ de chegada. */
    {
        static char svg3[1 << 16];
        size_t n3;
        int a1 = 2;
        const char *ini, *fim;
        FILE *g = fopen("autoteste_gantt3.svg", "w+b");

        assert(g != NULL);
        iniciar_de_texto(&s, "RM;0;1\nPS01;;0;2;20\nt1;;0;3;10\na1;;0;4;0");
        assert(s.atual.tarefas[0].tipo == TIPO_SERVIDOR &&
               strcmp(s.atual.tarefas[a1].id, "a1") == 0);
        for (int k = 0; k < 10; k++)
            sim_avancar(&s);
        for (int t = 0; t < s.n_hist; t++)
        {
            TCB *a = &s.historico[t].tarefas[a1];
            a->servidor = (t >= 3 && t <= 5) ? 0 : -1;
            a->estado = (t >= 3 && t <= 5) ? EST_EXECUTANDO : EST_INATIVA;
            s.historico[t].tarefas[0].capacidade = (t >= 7) ? 2 : 0;
        }
        assert(gantt_svg(&s, g, 0, s.n_hist - 1) == 1);
        rewind(g);
        n3 = fread(svg3, 1, sizeof svg3 - 1, g);
        svg3[n3] = '\0';
        /* grafico + legenda */
        assert(contar(svg3, NULL, ">↓<") == 2 && contar(svg3, NULL, ">↻<") == 2);
        assert(strstr(svg3, ">servidor ativo<") != NULL);
        assert(strstr(svg3, "stroke=\"black\" stroke-width=\"2\"") != NULL);
        /* As linhas saem na ordem dos ids (a1, PS01, t1): as celulas do
         * PS01 ficam entre o rotulo dele e o do t1. Nenhum ▲ ali. */
        ini = strstr(svg3, ">PS01<");
        fim = strstr(svg3, ">t1<");
        assert(ini != NULL && fim != NULL && ini < fim);
        assert(contar(ini, fim, ">▲<") == 0);
        fclose(g);
        remove("autoteste_gantt3.svg");
        sim_liberar(&s);
    }

    printf("autoteste: gantt_svg ... ok\n");
    /* Req. 2.4: exportar no MEIO da a simulacao inteira, e a simulacao da
     * tela continua onde estava. */
    {
        Simulacao copia;
        int k, fim_copia;

        iniciar_de_texto(&s, "RM;0;2\n1;FF0000;0;2;6\n2;;1;3;8");
        for (k = 0; k < 5; k++)
            assert(sim_avancar(&s));
        assert(sim_copiar_ate_o_fim(&s, &copia));
        assert(copia.terminada && copia.n_hist > s.n_hist);
        fim_copia = copia.n_hist;
        sim_liberar_copia(&s, &copia);

        /* A original não mudou: mesmo tick, mesmo histórico, não terminada. */
        assert(s.atual.tick == 5 && s.n_hist == 6 && !s.terminada);

        /* E a cópia chegou ao MESMO fim que a simulação de verdade chega. */
        sim_executar_tudo(&s);
        assert(s.n_hist == fim_copia);
        sim_liberar(&s);
    }
}

/* JSON dos erros e avisos do carregamento (estado_json.h). */
static void teste_diagnostico_json(void)
{
    static Diagnostico d;
    char buf[512], pequeno[20];

    /* Sem mensagens: as duas listas saem vazias, sem virgula sobrando. */
    memset(&d, 0, sizeof d);
    assert(diagnostico_json(&d, buf, sizeof buf) == (int)strlen(buf));
    assert(strcmp(buf, "{\"erro\":true,\"erros\":[],\"avisos\":[]}") == 0);

    /* Virgula so ENTRE os itens, e aspas da mensagem escapadas: sem o
     * escape, o "x" fecharia a string antes da hora e quebraria a pagina. */
    diag_erro(&d, "quantum invalido \"x\"");
    diag_erro(&d, "linha 2");
    diag_aviso(&d, "aviso");
    assert(diagnostico_json(&d, buf, sizeof buf) == (int)strlen(buf));
    assert(strcmp(buf, "{\"erro\":true,\"erros\":[\"quantum invalido \\\"x\\\"\",\"linha 2\"],"
                       "\"avisos\":[\"aviso\"]}") == 0);

    /* Buffer pequeno: -1 e NADA pela metade (um JSON cortado quebra a
     * pagina sem mensagem nenhuma). */
    assert(diagnostico_json(&d, pequeno, sizeof pequeno) == -1);
    assert(pequeno[0] == '\0');

    /* Barra invertida (caminho do Windows) e quebra de linha tambem sao
     * escapadas: cada barra vira duas, e a quebra vira barra + n. */
    memset(&d, 0, sizeof d);
    diag_erro(&d, "C:\\pasta\nfim");
    assert(diagnostico_json(&d, buf, sizeof buf) > 0);
    assert(strstr(buf, "[\"C:\\\\pasta\\nfim\"]") != NULL);

    printf("autoteste: diagnostico em JSON ... ok\n");
}

/* JSON do estado do tick atual (estado_json.h). */
static void teste_estado_json(void)
{
    static char buf[4096];
    char pequeno[64];
    Simulacao s;

    /* A lista "algoritmos" abaixo e a tabela inteira: com a FILA garantida
     * aqui, ela nao depende de qual bateria rodou antes. */
    garantir_fila();

    /* Antes de carregar um arquivo: Estado valido, com as listas vazias. */
    memset(&s, 0, sizeof s);
    assert(estado_json_com_avisos(&s, NULL, buf, sizeof buf) == (int)strlen(buf));
    assert(strcmp(buf, "{\"carregado\":false,\"tick\":0,\"terminada\":false,"
                       "\"algoritmo\":\"\",\"quantum\":0,\"ncpus\":0,"
                       "\"ultimo_evento\":\"\",\"cpus\":[],\"tarefas\":[],"
                       "\"fila_aperiodicas\":[],"
                       "\"escalonabilidade\":{\"testado\":false,\"u\":0.000,"
                       "\"limite\":null,\"recusadas\":[]},"
                       "\"algoritmos\":[\"RM\",\"EDF\",\"FILA\"]}") == 0);
    /* "FILA" e um algoritmo criado pelo usuario (garantir_fila): ele aparece
     * na lista sem ninguem mexer no estado_json.c. E o req. 4.2 funcionando. */

    /* Depois de carregar: cabecalho, cor no formato do CSS, e o texto de
     * 'eventos' (que vem do arquivo) com as aspas escapadas. */
    iniciar_de_texto(&s, "edf;3;2\n7;FF000A;0;2;5;4;ev \"x\"\n8;;1;1;6");
    assert(estado_json_com_avisos(&s, NULL, buf, sizeof buf) == (int)strlen(buf));
    assert(strstr(buf, "{\"carregado\":true,\"tick\":0,\"terminada\":false,"
                       "\"algoritmo\":\"EDF\",\"quantum\":3,\"ncpus\":2,") == buf);
    assert(strstr(buf, "{\"id\":\"7\",\"cor\":\"#FF000A\",\"ingresso\":0,\"duracao\":2,"
                       "\"periodo\":5,\"prazo\":4,"));
    /* [9.4] Sem servidor: tipo_servidor e servidor null. */
    assert(strstr(buf, "\"n_instantes\":0,\"tipo_servidor\":null,\"capacidade\":0,"
                       "\"servidor\":null,\"estado\":"));
    assert(strstr(buf, "\"eventos\":\"ev \\\"x\\\"\"},{\"id\":\"8\","));
    assert(strstr(buf, "\"cpus\":[{\"id\":0,") && strstr(buf, "},{\"id\":1,"));
    assert(buf[strlen(buf) - 2] == ']' && buf[strlen(buf) - 1] == '}');
    /* [8.7] A conta do teste: 2/4 (densidade, prazo 4 < periodo 5) + 1/6 =
     * 0,667 <= 1 x 2 CPUs. */
    assert(strstr(buf, "\"escalonabilidade\":{\"testado\":true,\"u\":0.667,"
                       "\"limite\":2.000,\"recusadas\":[]}") != NULL);

    /* A CPU mostra o ID da tarefa, e nao a posicao dela no vetor: a tarefa
     * de id 7 esta na posicao 0. A atribuicao e feita a mao aqui, porque
     * distribuir CPUs e trabalho da escalonar(), que e de outro card. */
    s.atual.cpus[1].tarefa = 0;
    assert(estado_json_com_avisos(&s, NULL, buf, sizeof buf) > 0);
    assert(strstr(buf, "{\"id\":1,\"tarefa\":\"7\",") != NULL);
    s.atual.cpus[1].tarefa = -1;
    /* CPU sem tarefa: null, e nao um texto que poderia ser o id de alguem. */
    assert(estado_json_com_avisos(&s, NULL, buf, sizeof buf) > 0);
    assert(strstr(buf, "{\"id\":1,\"tarefa\":null,") != NULL);

    /* Buffer pequeno: -1 e NADA pela metade (contrato de estado_json.h). */
    assert(estado_json_com_avisos(&s, NULL, pequeno, sizeof pequeno) == -1);
    assert(pequeno[0] == '\0');

    /* [9.4] Com servidor (o parser ainda nao cria [7.1]: o teste marca a
     * mao): a tarefa 7 vira PS com capacidade 1 e atende a 8. Fica no fim
     * porque nada depois le esses campos. */
    s.atual.tarefas[0].tipo = TIPO_SERVIDOR;
    s.atual.tarefas[0].tipo_servidor = SERV_PS;
    s.atual.tarefas[0].capacidade = 1;
    s.atual.tarefas[1].servidor = 0;
    estado_json_com_avisos(&s, NULL, buf, sizeof buf);
    assert(strstr(buf, "\"tipo_servidor\":\"PS\",\"capacidade\":1,\"servidor\":null,"));
    assert(strstr(buf, "\"tipo_servidor\":null,\"capacidade\":0,\"servidor\":\"7\","));
    sim_liberar(&s);

    /* Com recusada: U e limite sao do conjunto ACEITO (so a 1, n = 1, limite
     * 1) e a recusada aparece pelo id. Sem teste (FILA): limite null. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;4;10\n2;;0;5;10");
    assert(estado_json_com_avisos(&s, NULL, buf, sizeof buf) > 0);
    assert(strstr(buf, "\"escalonabilidade\":{\"testado\":true,\"u\":0.400,"
                       "\"limite\":1.000,\"recusadas\":[\"2\"]}") != NULL);
    sim_liberar(&s);
    iniciar_de_texto(&s, "FILA;0;1\n1;;0;5;4");
    assert(estado_json_com_avisos(&s, NULL, buf, sizeof buf) > 0);
    assert(strstr(buf, "\"escalonabilidade\":{\"testado\":false,\"u\":1.250,"
                       "\"limite\":null,\"recusadas\":[]}") != NULL);
    sim_liberar(&s);

    /* Avisos do carregamento (resposta de /api/carregar). A tarefa 2 tem
     * periodo 0: e aperiodica, e sem servidor gera um aviso (req. B 1.1). O
     * carregamento e feito a mao, sem iniciar_de_texto, para o teste ficar
     * com o Diagnostico em maos. */
    {
        static Diagnostico d;
        Estado e;

        memset(&d, 0, sizeof d);
        memset(&s, 0, sizeof s);
        assert(config_carregar_texto("rm;2;1\n1;;0;1;5;5\n2;;0;1;0;0", &e, &d) == 1);
        assert(sim_iniciar(&s, &e, &d) == 1);
        estado_liberar(&e);
        assert(d.n_avisos >= 1);

        /* Com o diagnostico: o campo vem no FIM, com pelo menos um texto, e
         * o JSON continua fechando certo. */
        assert(estado_json_com_avisos(&s, &d, buf, sizeof buf) == (int)strlen(buf));
        assert(strstr(buf, "],\"avisos\":[\"") != NULL);
        assert(buf[strlen(buf) - 2] == ']' && buf[strlen(buf) - 1] == '}');
        /* Uma vez so: nao pode repetir a cada tarefa. */
        assert(strstr(strstr(buf, "\"avisos\"") + 1, "\"avisos\"") == NULL);
        /* As duas entraram, cada uma com o seu tipo. */
        assert(strstr(buf, "{\"id\":\"1\",\"cor\":\"#") != NULL);
        assert(strstr(buf, "{\"id\":\"2\",") != NULL);
        assert(strstr(buf, "\"tipo\":\"APERIODICA\"") != NULL);

        /* Sem diagnostico (as outras rotas): o campo nem aparece. */
        assert(estado_json_com_avisos(&s, NULL, buf, sizeof buf) > 0);
        assert(strstr(buf, "\"avisos\"") == NULL);
        sim_liberar(&s);
    }

    printf("autoteste: estado em JSON ... ok\n");
}

/* O parser ainda nao cria servidor [7.1]. Para testar o caso COM servidor,
 * a tarefa 0 faz o papel dele: com um servidor no arquivo, aperiodica e
 * esporadica esperam na fila delas (req. B 1.1). Ele mesmo nao executa:
 * o servidor so entra na fila de prontos no [7.7].
 * TODO [7.1]: trocar por um servidor de verdade no texto do arquivo. */
static void fingir_servidor(Simulacao *s)
{
    s->atual.tarefas[0].tipo = TIPO_SERVIDOR;
}

/* Aperiodicas e esporadicas no nucleo (secao 6): chegadas, fila separada,
 * prazo, retroceder e chegada manual. Sem servidor: teste_sem_servidor. */
static void teste_aperiodicas(void)
{
    Simulacao s;
    TCB *t;
    int fila[8], n;
    char m[256];

    /* RM, 1 CPU. 1: periodica (C 1, P 4). a1: aperiodica no tick 3, sem
     * prazo. e1: esporadica criada em 2, |P| 5, instantes 0,5,12 -> chega
     * em 2, 7 e 14, prazo 5. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;1;4\na1;;3;2;0\ne1;;2;1;-5;;0,5,12");
    fingir_servidor(&s);
    t = s.atual.tarefas;
    assert(t[2].proxima_ativacao == 2 && t[1].proxima_ativacao == 3);

    /* Tick 2: e1 chega e fica PRONTA, mas FORA da CPU (req. B 1.1): a CPU
     * esta ociosa e mesmo assim ela nao executa. Vai para a fila. */
    sim_avancar(&s); sim_avancar(&s);
    t = s.atual.tarefas;
    assert(t[2].estado == EST_PRONTA && t[2].cpu == -1 && t[2].ativacao == 2);
    assert(t[2].prox_evento == 1 && t[2].proxima_ativacao == 7);
    assert(s.atual.cpus[0].tarefa != 2);

    /* Tick 3: a1 chega; a fila fica em ordem de chegada. */
    sim_avancar(&s);
    t = s.atual.tarefas;
    n = sim_fila_aperiodicas(&s.atual, fila);
    assert(n == 2 && fila[0] == 2 && fila[1] == 1);
    assert(t[1].proxima_ativacao == SEM_CHEGADA);

    /* Tick 7: e1 perde o prazo (2 + 5) esperando, e a 2a ocorrencia chega
     * com a 1a ainda na fila: vira pendente, com a chegada propria. */
    while (s.atual.tick < 7)
        sim_avancar(&s);
    t = s.atual.tarefas;
    assert(t[2].perdeu_prazo == 1 && t[2].pendentes == 1);
    assert(tcb_chegada_pendente(&t[2], 1) == 7 && t[2].proxima_ativacao == 14);

    /* Retroceder desfaz a chegada: no tick 6 nao havia pendente. */
    assert(sim_retroceder(&s));
    assert(s.atual.tarefas[2].pendentes == 0 && s.atual.tarefas[2].prox_evento == 1);
    sim_avancar(&s);

    /* A aperiodica sem prazo nunca e marcada. */
    assert(s.atual.tarefas[1].perdeu_prazo == 0);
    sim_liberar(&s);

    /* CHEGADA MANUAL (INATIVA -> PRONTA). Aperiodica: consome a chegada
     * (nao chega de novo no ingresso). Esporadica: so se a ultima chegada
     * real foi ha >= |P| ticks; consome a proxima ocorrencia. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;1;4\na1;;3;1;0\ne1;;0;1;-5;;0,10");
    fingir_servidor(&s); /* elas ficam na fila: so a chegada importa aqui */
    assert(sim_editar_tarefa(&s, "a1", "estado", "PRONTA", m, sizeof m));
    assert(s.atual.tarefas[1].proxima_ativacao == SEM_CHEGADA);
    while (s.atual.tick < 3)
        sim_avancar(&s);
    assert(s.atual.tarefas[1].pendentes == 0 && s.atual.tarefas[1].ativacao == 0);

    assert(sim_editar_tarefa(&s, "e1", "estado", "INATIVA", m, sizeof m)); /* descarta a de 0 */
    assert(!sim_editar_tarefa(&s, "e1", "estado", "PRONTA", m, sizeof m)); /* 3 - 0 < 5 */
    assert(strstr(m, "intervalo minimo e 5"));
    while (s.atual.tick < 5)
        sim_avancar(&s);
    assert(sim_editar_tarefa(&s, "e1", "estado", "PRONTA", m, sizeof m));
    t = s.atual.tarefas;
    assert(t[2].ativacao == 5 && t[2].prox_evento == 2 && t[2].proxima_ativacao == SEM_CHEGADA);
    while (s.atual.tick < 10)
        sim_avancar(&s);
    assert(s.atual.tarefas[2].pendentes == 0); /* a de 10 ja foi consumida */

    sim_liberar(&s);

    /* EDICAO DO PERIODO (req. 1.5.2). O sinal e o tipo: nao muda. O |P| da
     * esporadica muda se as ocorrencias que FALTAM respeitarem o novo
     * minimo, contando da ultima chegada real. e1 chega em 0, 5 e 12. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;1;4\na1;;3;1;0\ne1;;0;1;-5;;0,5,12");
    assert(!sim_editar_tarefa(&s, "a1", "periodo", "4", m, sizeof m));   /* viraria periodica */
    assert(!sim_editar_tarefa(&s, "e1", "periodo", "5", m, sizeof m));   /* idem */
    assert(!sim_editar_tarefa(&s, "1", "periodo", "-4", m, sizeof m));   /* viraria esporadica */
    assert(strstr(m, "nao muda durante a simulacao"));
    assert(!sim_editar_tarefa(&s, "e1", "periodo", "-6", m, sizeof m));  /* 0 -> 5: so 5 ticks */
    assert(strstr(m, "ticks 0 e 5 ficariam a 5 ticks"));
    assert(sim_editar_tarefa(&s, "e1", "periodo", "-4", m, sizeof m));
    assert(s.atual.tarefas[2].periodo == -4 && s.atual.tarefas[2].prazo == 4); /* Di acompanha */
    /* Depois da chegada de 5, so falta a de 12: |P| 7 cabe (12 - 5). */
    while (s.atual.tick < 5)
        sim_avancar(&s);
    assert(sim_editar_tarefa(&s, "e1", "periodo", "-7", m, sizeof m));
    assert(!sim_editar_tarefa(&s, "e1", "periodo", "-8", m, sizeof m));
    sim_liberar(&s);

    printf("autoteste: aperiodicas e esporadicas ... ok\n");
}

/* Sem servidor: concorrem direto (professor 26/11), como num Background
 * Server (professor 08/12, cap. 2 §2.8.1). Prioridade (comparar_sem_sorteio,
 * escalonador.c): aperiodica e esporadica perdem de qualquer outra tarefa,
 * em qualquer algoritmo, mesmo com prazo (req. B 1.1 e B 3); entre elas,
 * com prazo antes (EDF) e sem prazo por chegada (FIFO). */
static void teste_sem_servidor(void)
{
    Simulacao s;
    TCB *t;
    int fila[8];
    char m[160];

    /* SEM SERVIDOR, RM: concorrem direto, sem fila propria, mas como no
     * BS. e1 (|P| = 3) NAO ganha da 1 (periodo 4) por ter "periodo menor":
     * fica abaixo de todas as periodicas (professor 08/12). Entre as de
     * fundo, e1 (prazo 3) antes de a1 (sem prazo).
     * Tick 0: 1; tick 1: e1; tick 2: a1. */
    iniciar_de_texto(&s, "RM;0;1\n1;;0;1;4\ne1;;0;1;-3;;0\na1;;0;1;0");
    t = s.atual.tarefas;
    assert(t[0].estado == EST_EXECUTANDO && t[1].estado == EST_PRONTA);
    assert(sim_fila_aperiodicas(&s.atual, fila) == 0);
    sim_avancar(&s);
    t = s.atual.tarefas;
    assert(t[1].estado == EST_EXECUTANDO && t[0].estado != EST_EXECUTANDO);
    assert(t[2].estado == EST_PRONTA);
    sim_avancar(&s);
    assert(s.atual.tarefas[1].estado == EST_CONCLUIDA);
    assert(s.atual.tarefas[2].estado == EST_EXECUTANDO);
    sim_avancar(&s);
    t = s.atual.tarefas;
    assert(t[2].estado == EST_CONCLUIDA && t[2].ativacoes == 1);
    /* O fim espera tambem por elas, e todas concluem. */
    sim_executar_tudo(&s);
    assert(s.terminada && s.atual.tarefas[0].estado == EST_CONCLUIDA);
    sim_liberar(&s);

    /* SEM SERVIDOR, EDF: a aperiodica perde da periodica MESMO com prazo
     * menor (a2: deadline 3 < 4), senao interferiria nela (req. B 1.1).
     * Entre aperiodicas, o prazo decide: a2 antes de a1 (sem prazo).
     * Ticks 0-1: 1; tick 2: a2 (termina no 3, dentro do prazo); tick 3: a1. */
    iniciar_de_texto(&s, "EDF;0;1\n1;;0;2;4\na1;;0;1;0\na2;;0;1;0;3");
    assert(s.atual.tarefas[0].estado == EST_EXECUTANDO);
    sim_avancar(&s); sim_avancar(&s);
    t = s.atual.tarefas;
    assert(t[0].estado != EST_EXECUTANDO && t[2].estado == EST_EXECUTANDO);
    sim_avancar(&s);
    t = s.atual.tarefas;
    assert(t[2].estado == EST_CONCLUIDA && t[2].perdeu_prazo == 0);
    assert(t[1].estado == EST_EXECUTANDO);
    sim_liberar(&s);

    /* SEM SERVIDOR, EDF com U = 1: o teste aceita as periodicas e a
     * aperiodica (prazo 1) nao rouba tick delas. Nenhuma periodica perde
     * prazo; quem perde e a propria a1 (X no tick 1). */
    iniciar_de_texto(&s, "EDF;0;1\n1;;0;2;4\n2;;0;2;4\na1;;0;1;0;1");
    sim_avancar(&s);
    assert(s.atual.tarefas[2].perdeu_prazo == 1);
    {
        int perdas = 0;
        while (!s.terminada)
        {
            sim_avancar(&s);
            perdas += s.atual.tarefas[0].perdeu_prazo + s.atual.tarefas[1].perdeu_prazo;
        }
        assert(perdas == 0 && s.atual.tarefas[2].estado == EST_CONCLUIDA);
    }
    sim_liberar(&s);

    /* TERMINO, sem servidor, 2 CPUs. Aperiodica: CONCLUIDA depois de 1
     * execucao. Esporadica: so depois da ULTIMA ocorrencia da lista.
     * Tick 0: 1 e e1 (|P| 3) nas CPUs, a1 por ultimo; tick 1: a1;
     * tick 3: a 2a ocorrencia de e1. */
    iniciar_de_texto(&s, "RM;0;2\n1;;0;1;4\na1;;0;1;0\ne1;;0;1;-3;;0,3");
    sim_avancar(&s);
    t = s.atual.tarefas;
    assert(t[2].estado == EST_INATIVA && t[2].ativacoes == 1); /* falta a de 3 */
    assert(t[1].estado == EST_EXECUTANDO);
    sim_avancar(&s);
    t = s.atual.tarefas;
    assert(t[1].estado == EST_CONCLUIDA && t[1].ativacoes == 1);
    assert(t[2].estado == EST_INATIVA);
    sim_avancar(&s); /* tick 3: a ultima ocorrencia chega e executa */
    assert(s.atual.tarefas[2].estado == EST_EXECUTANDO);
    sim_avancar(&s);
    t = s.atual.tarefas;
    assert(t[2].estado == EST_CONCLUIDA && t[2].proxima_ativacao == SEM_CHEGADA);
    sim_liberar(&s);

    /* DM (algoritmo do usuario, "prazo;menor"): a aperiodica nao ganha da
     * periodica nem com prazo menor (1 < 4). Tick 0: 1; tick 1: a1. */
    int ok = escalonador_carregar_texto("DM;Deadline Monotonic;sim\nprazo;menor", m, sizeof m);
    assert(ok);
    iniciar_de_texto(&s, "DM;0;1\n1;;0;1;4\na1;;0;1;0;1");
    assert(s.atual.tarefas[0].estado == EST_EXECUTANDO);
    sim_liberar(&s);

    /* FILA (nao preemptivo): as duas chegam em 0; a aperiodica perde
     * tambem aqui. */
    garantir_fila();
    iniciar_de_texto(&s, "FILA;0;1\n1;;0;1;4\na1;;0;1;0");
    assert(s.atual.tarefas[0].estado == EST_EXECUTANDO);
    sim_liberar(&s);

    printf("autoteste: sem servidor ... ok\n");
}

/* Avanca a simulacao ate o tick 'alvo' (ou ate ela terminar). */
static void avancar_ate(Simulacao *s, int alvo)
{
    while (s->atual.tick < alvo && sim_avancar(s))
        ;
}

/* [7] Servidores (kernel.c): recarga, consumo, prioridade herdada do
 * servidor e o BS por ultimo. "Sem servidor" fica em teste_sem_servidor.
 * Os mesmos casos estao em tests/projeto_b (09 e 13) com o ESPERADO. */
static void teste_servidores(void)
{
    Simulacao s;
    TCB *t;

    /* SS com capacidade GLOBAL em 2 CPUs (arquivo 13, exemplo do professor
     * x2): A1 e A2 gastam 2 por tick, 10 -> 0 no fim do tick 14; esperam
     * presas ao SS; reposicao de 10 em 10 + 20 = 30; terminam no 31 e a
     * reposicao dos 2 gastos no 30 fica para 50. */
    iniciar_de_texto(&s, "RM;0;2\nSS01;;0;10;20\nA1;;10;6;0\nA2;;10;6;0");
    t = s.atual.tarefas;
    assert(t[0].capacidade == 10); /* cheio no ingresso [7.1] */
    avancar_ate(&s, 10);
    t = s.atual.tarefas;
    assert(t[1].estado == EST_EXECUTANDO && t[2].estado == EST_EXECUTANDO);
    assert(t[1].servidor == 0 && t[2].servidor == 0);
    avancar_ate(&s, 15);
    t = s.atual.tarefas;
    assert(t[0].capacidade == 0 && t[1].estado == EST_PRONTA && t[2].estado == EST_PRONTA);
    assert(t[1].servidor == 0 && t[1].exec_restante == 1); /* presa, esperando */
    assert(t[0].n_recargas == 1 && t[0].recarga_tick[0] == 30 && t[0].recarga_qtd[0] == 10);
    avancar_ate(&s, 29);
    assert(s.atual.tarefas[1].estado == EST_PRONTA);
    avancar_ate(&s, 30);
    t = s.atual.tarefas;
    assert(t[0].capacidade == 10 && t[1].estado == EST_EXECUTANDO);
    avancar_ate(&s, 31);
    t = s.atual.tarefas;
    assert(s.terminada); /* o servidor nao segura o fim */
    assert(t[1].estado == EST_CONCLUIDA && t[2].estado == EST_CONCLUIDA);
    assert(t[0].capacidade == 8 && t[0].recarga_tick[0] == 50 && t[0].recarga_qtd[0] == 2);
    /* O TCB do servidor nunca disputa CPU nem perde prazo. */
    assert(t[0].estado == EST_INATIVA && t[0].perdeu_prazo == 0);
    sim_liberar(&s);

    /* PS x DS (7.4 e 7.5), mesmo arquivo: T1 (P4) e o servidor (Cs 2,
     * Ps 8); A1 chega em 3. O PS fica sem aperiodica no tick 0 e perde a
     * capacidade: A1 espera a recarga do 8 (no 8 roda T1, que tem P menor)
     * e roda no 9. O DS conserva: A1 roda ja no 3. */
    iniciar_de_texto(&s, "RM;0;1\nT1;;0;1;4\nPS01;;0;2;8\nA1;;3;1;0");
    assert(s.atual.tarefas[1].capacidade == 0);
    avancar_ate(&s, 3);
    assert(s.atual.tarefas[2].estado == EST_PRONTA);
    avancar_ate(&s, 8);
    t = s.atual.tarefas;
    assert(t[1].capacidade == 2 && t[0].estado == EST_EXECUTANDO && t[2].servidor == 1);
    avancar_ate(&s, 9);
    assert(s.atual.tarefas[2].estado == EST_EXECUTANDO);
    sim_liberar(&s);

    iniciar_de_texto(&s, "RM;0;1\nT1;;0;1;4\nDS01;;0;2;8\nA1;;3;1;0");
    assert(s.atual.tarefas[1].capacidade == 2);
    avancar_ate(&s, 3);
    t = s.atual.tarefas;
    assert(t[2].estado == EST_EXECUTANDO && t[2].servidor == 1);
    avancar_ate(&s, 4);
    assert(s.atual.tarefas[1].capacidade == 1); /* o que sobrou fica */
    sim_liberar(&s);

    /* [7.7] A presa disputa com o periodo DO SERVIDOR: PS01 (P5) ganha de
     * T1 (P10), e a aperiodica que chega no tick 0 ja entra nele. */
    iniciar_de_texto(&s, "RM;0;1\nPS01;;0;2;5\nA1;;0;2;0\nT1;;0;1;10");
    t = s.atual.tarefas;
    assert(t[1].estado == EST_EXECUTANDO && t[1].servidor == 0);
    assert(t[2].estado == EST_PRONTA);
    avancar_ate(&s, 2);
    t = s.atual.tarefas;
    assert(t[1].estado == EST_CONCLUIDA && t[2].estado == EST_EXECUTANDO);
    sim_liberar(&s);

    /* [7.8] Capacidade 1 com 2 CPUs: o servidor so pega UMA aperiodica e
     * so ela ocupa CPU (a capacidade nao estoura no tick). A outra fica na
     * fila, sem servidor, com a CPU livre. */
    iniciar_de_texto(&s, "RM;0;2\nPS01;;0;1;10\nA1;;0;2;0\nA2;;0;2;0");
    t = s.atual.tarefas;
    assert(t[1].estado == EST_EXECUTANDO && t[1].servidor == 0);
    assert(t[2].estado == EST_PRONTA && t[2].servidor == -1);
    avancar_ate(&s, 1);
    t = s.atual.tarefas;
    assert(t[0].capacidade == 0 && t[1].estado == EST_PRONTA && t[1].servidor == 0);
    sim_liberar(&s);

    /* BS (figura 2.14 x2, arquivo 09): as aperiodicas so rodam com a fila
     * de prontos vazia. C (chega em 10) roda em 32-33 e D (24) em 34-35. */
    iniciar_de_texto(&s, "RM;0;1\nA;;0;8;20\nB;;0;16;40\nBS01;;0;1;0\nC;;10;2;0\nD;;24;2;0");
    avancar_ate(&s, 31);
    t = s.atual.tarefas;
    assert(t[1].estado == EST_EXECUTANDO && t[3].estado == EST_PRONTA);
    avancar_ate(&s, 32);
    t = s.atual.tarefas;
    assert(t[3].estado == EST_EXECUTANDO && t[3].servidor == 2);
    avancar_ate(&s, 34);
    t = s.atual.tarefas;
    assert(t[3].estado == EST_CONCLUIDA && t[4].estado == EST_EXECUTANDO);
    avancar_ate(&s, 36);
    assert(s.atual.cpus[0].tarefa == -1);
    sim_liberar(&s);

    /* [7.1] PS, DS e SS sem periodo > 0 nao recarregariam: so a linha e
     * ignorada, com aviso (req. 3.3.7). O BS nao usa periodo e fica. */
    {
        static Diagnostico d;
        Estado e;

        memset(&d, 0, sizeof d);
        assert(config_carregar_texto("RM;0;1\n1;;0;1;5\nDS03;;0;1;0\n"
                                     "PS01;;0;1;-4;;3\nBS01;;0;1;0\na1;;2;1;0",
                                     &e, &d) == 1);
        assert(e.ntarefas == 3 && strcmp(e.tarefas[1].id, "BS01") == 0);
        assert(d.n_avisos == 2);
        assert(strstr(d.avisos[0], "servidor \"DS03\" ignorado: periodo 0"));
        assert(strstr(d.avisos[1], "servidor \"PS01\" ignorado: periodo -4"));
        estado_liberar(&e);

        /* Arquivo so com servidor: nada a simular (erro_10). */
        memset(&d, 0, sizeof d);
        assert(config_carregar_texto("RM;0;1\nPS01;;0;2;10", &e, &d) == 0);
        assert(d.n_erros == 1 && strstr(d.erros[0], "so ha servidor"));
    }

    /* O unico servidor RECUSADO no teste nao prende a aperiodica na fila
     * (erro_09): ela concorre direto e executa nos ticks livres 4 e 9. */
    iniciar_de_texto(&s, "RM;0;1\nt1;;0;2;5\nt2;;0;2;7\nPS01;;0;2;8\na1;;3;2;0");
    assert(s.atual.tarefas[2].estado == EST_RECUSADA);
    avancar_ate(&s, 5);
    assert(s.atual.tarefas[3].exec_restante == 1);
    avancar_ate(&s, 10);
    assert(s.atual.tarefas[3].estado == EST_CONCLUIDA);
    while (sim_avancar(&s))
        ;
    assert(s.terminada && s.atual.tick < MAX_TICKS);
    sim_liberar(&s);

    printf("autoteste: servidores ... ok\n");
}

/* Quantos avisos de 'd' contem 'trecho'. O parser tambem avisa (ex.
 * esporadica sem servidor), entao contar todos nao serviria. */
static int avisos_com(const Diagnostico *d, const char *trecho)
{
    int i, n = 0;
    for (i = 0; i < d->n_avisos; i++)
        n += strstr(d->avisos[i], trecho) != NULL;
    return n;
}

/* Carrega 'texto' e inicia, com os avisos em 'd'. Se servidor >= 0, a
 * tarefa nessa posicao vira servidor do tipo 'tipo' ANTES do teste (assim
 * o caso usa ids comuns, sem depender do reconhecimento BSxx/PSxx...). */
static void iniciar_testando(Simulacao *s, Diagnostico *d, const char *texto,
                             int servidor, TipoServidor tipo)
{
    Estado e;

    memset(d, 0, sizeof *d);
    memset(s, 0, sizeof *s);
    assert(config_carregar_texto(texto, &e, d) == 1);
    if (servidor >= 0) {
        e.tarefas[servidor].tipo = TIPO_SERVIDOR;
        e.tarefas[servidor].tipo_servidor = tipo;
    }
    assert(sim_iniciar(s, &e, d) == 1);
    estado_liberar(&e);
}

/* Teste de escalonabilidade na carga [8], req. B 3: RM n(2^(1/n)-1) e EDF 1,
 * os dois vezes ncpus (prof 26/11); a reprovada vira RECUSADA com o aviso
 * "tarefa X impedida de ser escalonada: ..." (prof 19/11) e o resto carrega. */
static void teste_escalonabilidade(void)
{
    static Simulacao s;
    static Diagnostico d;
    const TCB *t;

    garantir_fila(); /* algoritmo sem teste, no fim desta bateria */

    /* RM, 1 CPU, 2 tarefas: limite 2(2^(1/2)-1) = 0,828. 0,4 + 0,4 = 0,8
     * passa; 0,4 + 0,5 = 0,9 recusa a SEGUNDA (ordem do arquivo). */
    iniciar_testando(&s, &d, "RM;0;1\n1;;0;4;10\n2;;0;4;10", -1, SERV_NENHUM);
    assert(avisos_com(&d, "impedida") == 0);
    sim_liberar(&s);

    iniciar_testando(&s, &d, "RM;0;1\n1;;0;4;10\n2;;0;5;10", -1, SERV_NENHUM);
    t = s.atual.tarefas;
    assert(t[0].estado != EST_RECUSADA && t[1].estado == EST_RECUSADA);
    assert(t[1].proxima_ativacao == SEM_CHEGADA);
    assert(avisos_com(&d, "tarefa 2 impedida de ser escalonada: U = 0.900 > limite 0.828 "
                          "(RM, 2 tarefa(s), 1 CPU(s))") == 1);
    /* A recusada nunca chega e nao segura o fim: a simulacao termina com
     * as 10 execucoes da outra. */
    sim_executar_tudo(&s);
    t = s.atual.tarefas;
    assert(s.terminada && t[0].ativacoes == MAX_ATIVACOES && t[1].ativacoes == 0);
    assert(t[1].estado == EST_RECUSADA);
    sim_liberar(&s);

    /* EDF, 2 CPUs: limite 1 x 2 = 2 (prof 26/11). 0,75 x 2 = 1,5 passa; a
     * 3a leva a 2,25 e e recusada. */
    iniciar_testando(&s, &d, "EDF;0;2\n1;;0;3;4\n2;;0;3;4\n3;;0;3;4", -1, SERV_NENHUM);
    t = s.atual.tarefas;
    assert(t[1].estado != EST_RECUSADA && t[2].estado == EST_RECUSADA);
    assert(avisos_com(&d, "limite 2.000 (EDF, 3 tarefa(s), 2 CPU(s))") == 1);
    sim_liberar(&s);

    /* U exatamente no limite passa (1/3 x 3 = 1 em double tem folga). */
    iniciar_testando(&s, &d, "EDF;0;1\n1;;0;1;3\n2;;0;1;3\n3;;0;1;3", -1, SERV_NENHUM);
    assert(avisos_com(&d, "impedida") == 0);
    sim_liberar(&s);

    /* A unica tarefa recusada (C = 5 > prazo 3): a simulacao ja acaba no
     * tick 0, e a mensagem de fim diz por que. */
    iniciar_testando(&s, &d, "RM;2;1\nt01;;0;5;10;3", -1, SERV_NENHUM);
    assert(s.terminada && s.atual.tarefas[0].estado == EST_RECUSADA);
    assert(strstr(s.ultimo_evento, "nenhuma tarefa foi aceita") != NULL);
    sim_liberar(&s);

    /* Prazo < periodo usa a densidade C/D [8.2]: 3/4 + 3/10 = 1,05 > 1.
     * Com C/P seria 0,6 e passaria. */
    iniciar_testando(&s, &d, "EDF;0;1\n1;;0;3;10;4\n2;;0;3;10", -1, SERV_NENHUM);
    assert(s.atual.tarefas[1].estado == EST_RECUSADA);
    sim_liberar(&s);

    /* Esporadica sem servidor fica fora [8.4]: roda como no BS (professor
     * 08/12), sem reservar CPU. 0,6 + 2/5 seria 1,0 > 0,828, e mesmo assim
     * passa; C = 3 > |P| = 2 tambem passa (perde o prazo, com X). */
    iniciar_testando(&s, &d, "RM;0;1\n1;;0;3;5\ne1;;0;2;-5;;0", -1, SERV_NENHUM);
    assert(avisos_com(&d, "impedida") == 0);
    sim_liberar(&s);
    iniciar_testando(&s, &d, "RM;0;1\n1;;0;1;10\ne1;;0;3;-2;;0,2", -1, SERV_NENHUM);
    assert(avisos_com(&d, "impedida") == 0 && s.atual.tarefas[1].estado != EST_RECUSADA);
    sim_liberar(&s);

    /* Com servidor, a esporadica ja esta no Cs/Ps dele e fica fora: PS 1/5
     * + 0,6 = 0,8 passa (contando a e1 de novo seriam 1,2). */
    iniciar_testando(&s, &d, "RM;0;1\n1;;0;3;5\nS;;0;1;5\ne1;;0;2;-5;;0", 1, SERV_PS);
    assert(avisos_com(&d, "impedida") == 0);
    sim_liberar(&s);
    /* PS 3/5 conta: 0,6 + 0,6 recusa o servidor. */
    iniciar_testando(&s, &d, "RM;0;1\n1;;0;3;5\nS;;0;3;5", 1, SERV_PS);
    assert(s.atual.tarefas[1].estado == EST_RECUSADA);
    sim_liberar(&s);
    /* BS nao tem capacidade nem periodo (cap. 2.8.1): nao entra na conta. */
    iniciar_testando(&s, &d, "RM;0;1\n1;;0;3;5\nS;;0;3;5", 1, SERV_BS);
    assert(avisos_com(&d, "impedida") == 0);
    sim_liberar(&s);
    /* DS no RM, equacao [19]: com U_DS = 0,2 as outras cabem em
     * ln(2,2/1,4) = 0,452; 0,6 nao cabe e o DS e recusado. No EDF o DS e
     * so mais uma periodica: 0,8 <= 1 passa. */
    iniciar_testando(&s, &d, "RM;0;1\n1;;0;3;5\nS;;0;1;5", 1, SERV_DS);
    assert(s.atual.tarefas[1].estado == EST_RECUSADA);
    assert(avisos_com(&d, "limite 0.452 (RM com DS de U = 0.200, equacao [19]") == 1);
    sim_liberar(&s);
    iniciar_testando(&s, &d, "EDF;0;1\n1;;0;3;5\nS;;0;1;5", 1, SERV_DS);
    assert(avisos_com(&d, "impedida") == 0);
    sim_liberar(&s);
    /* [8.1] Uma tarefa sozinha com C > min(D, P) nunca termina a tempo,
     * nem com varias CPUs: com 2 CPUs, t1 (C 3, P 2) da U = 1,5 <= 2 e
     * passaria pela conta do conjunto. */
    iniciar_testando(&s, &d, "RM;0;2\nt1;;0;3;2\nt2;;0;1;10", -1, SERV_NENHUM);
    t = s.atual.tarefas;
    assert(t[0].estado == EST_RECUSADA && t[1].estado != EST_RECUSADA);
    assert(avisos_com(&d, "tarefa t1 impedida de ser escalonada: C = 3 > periodo = 2 "
                          "(uma execucao usa uma CPU por vez)") == 1);
    sim_liberar(&s);
    /* Com prazo menor que o periodo, quem limita e o prazo. */
    iniciar_testando(&s, &d, "EDF;0;2\nt1;;0;3;10;2", -1, SERV_NENHUM);
    assert(avisos_com(&d, "C = 3 > prazo = 2") == 1);
    sim_liberar(&s);

    /* Algoritmo criado pelo usuario (FILA, garantir_fila): sem teste
     * conhecido, aceita tudo com UM aviso, mesmo com U = 1,25. */
    iniciar_testando(&s, &d, "FILA;0;1\n1;;0;5;4\n2;;0;1;8", -1, SERV_NENHUM);
    assert(s.atual.tarefas[0].estado != EST_RECUSADA);
    assert(avisos_com(&d, "impedida") == 0 && avisos_com(&d, "sem teste") == 1);
    sim_liberar(&s);

    /* NA EDICAO [8.6]: o conjunto inteiro e testado em nome da editada; a
     * recusa deixa a tarefa exatamente como estava (req. 3.4). RM, 1 CPU,
     * 0,4 + 0,4 = 0,8 <= 0,828. */
    {
        char m[256];
        int prox, dl;

        iniciar_testando(&s, &d, "RM;0;1\n1;;0;4;10\n2;;0;4;10", -1, SERV_NENHUM);
        t = s.atual.tarefas;

        /* Duracao 4 -> 5 na 2: 0,4 + 0,5 = 0,9 > 0,828, recusa. */
        assert(!sim_editar_tarefa(&s, "2", "duracao", "5", m, sizeof m));
        assert(strstr(m, "tarefa 2 impedida de ser escalonada: U = 0.900 > limite 0.828") != NULL);
        assert(strstr(m, "edicao de duracao nao foi aplicada") != NULL);
        assert(t[1].duracao == 4);
        /* Diminuir sempre passa: 0,4 + 0,3 = 0,7. */
        assert(sim_editar_tarefa(&s, "2", "duracao", "3", m, sizeof m));
        assert(t[1].duracao == 3);

        /* Periodo 10 -> 7 na 1: 4/7 + 0,3 = 0,871 > 0,828. A edicao do
         * periodo mexe tambem no prazo e na proxima chegada: tudo volta. */
        prox = t[0].proxima_ativacao;
        assert(!sim_editar_tarefa(&s, "1", "periodo", "7", m, sizeof m));
        assert(t[0].periodo == 10 && t[0].prazo == 10 && t[0].proxima_ativacao == prox);

        /* Prazo 10 -> 6 na 1: densidade 4/6 + 0,3 = 0,967 recusa, e o
         * deadline absoluto fica o mesmo; prazo 9 (0,744) passa. */
        dl = t[0].deadline_abs;
        assert(!sim_editar_tarefa(&s, "1", "prazo", "6", m, sizeof m));
        assert(t[0].prazo == 10 && t[0].deadline_abs == dl);
        assert(sim_editar_tarefa(&s, "1", "prazo", "9", m, sizeof m));
        sim_liberar(&s);
        /* [8.1] Na edicao tambem: EDF, 2 CPUs, duracao 2 -> 11 com periodo
         * 10 (U = 1,1 <= 2 passaria pela conta do conjunto). */
        iniciar_testando(&s, &d, "EDF;0;2\n1;;0;2;10", -1, SERV_NENHUM);
        assert(!sim_editar_tarefa(&s, "1", "duracao", "11", m, sizeof m));
        assert(strstr(m, "C = 11 > periodo = 10") != NULL);
        assert(s.atual.tarefas[0].duracao == 2);
        sim_liberar(&s);

        /* Algoritmo sem teste aceita tudo; trocar para RM nao testa de novo
         * (U = 1,4 fica acima de 0,828), mas dai em diante so passa edicao
         * que nao aumenta a carga -- diminuir tem que passar, para o usuario
         * conseguir corrigir o excesso. */
        iniciar_testando(&s, &d, "FILA;0;1\n1;;0;5;10\n2;;0;5;10", -1, SERV_NENHUM);
        t = s.atual.tarefas;
        assert(sim_editar_tarefa(&s, "2", "duracao", "9", m, sizeof m));
        assert(sim_trocar_algoritmo(&s, "RM", m, sizeof m));
        t = s.atual.tarefas;
        assert(sim_editar_tarefa(&s, "1", "duracao", "4", m, sizeof m));
        assert(!sim_editar_tarefa(&s, "1", "duracao", "6", m, sizeof m));
        assert(t[0].duracao == 4);
        sim_liberar(&s);
    }

    printf("autoteste: escalonabilidade ... ok\n");
}

static void autoteste(void)
{
    teste_escalonador();
    teste_config();
    teste_sim_iniciar();
    teste_diagnostico_json();
    teste_estado_json();

    teste_escalonar();
    teste_prazos();
    teste_editar();
    teste_gantt();
    teste_aperiodicas();
    teste_sem_servidor();
    teste_servidores();
    teste_escalonabilidade();

    /* Cada bateria imprime "... ok" quando passa; um assert que falha para
     * o programa na hora, com o arquivo e a linha.
     * Ainda nao coberto: DETERMINISMO direto (retroceder 2 ticks e avancar
     * 2 volta ao mesmo estado). Hoje e garantido pela ordem fixa do tick e
     * pelo sorteio sem rand(), e conferido em parte pela copia ate o fim de
     * teste_gantt, que chega ao mesmo fim da simulacao real. */
}

int main(void)
{
    /* Primeiro de tudo, como no main.c: config_carregar_texto/sim_iniciar
     * procuram o algoritmo do arquivo pelo nome na tabela de escalonadores. */
    escalonador_registrar_padroes();
    autoteste();
    return 0;
}
