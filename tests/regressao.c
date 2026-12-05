/* ============================================================================
 * tests/regressao.c — teste de SISTEMA dos arquivos de tests/ (make regressao)
 * ----------------------------------------------------------------------------
 * Topo da pirâmide de testes (Engenharia de Software Moderna, cap. 8): em vez
 * de uma função, exercita o simulador inteiro como o usuário usa. Para cada
 * arquivo da linha de comando: carrega (config_carregar_texto + sim_iniciar),
 * roda até o fim e imprime UMA linha com o tick final, quantos avisos houve,
 * quantos prazos foram perdidos e o último evento.
 *
 * Não confere sozinho o que é certo: serve para comparar ANTES e DEPOIS de
 * uma mudança. Só os arquivos que a mudança devia afetar podem mudar; os
 * valores esperados de cada arquivo estão nos LEIAME de tests/.
 *     make -s regressao > docs\regressao_antes.txt
 *     (muda o código)
 *     make -s regressao > docs\regressao_depois.txt
 *     Compare-Object (Get-Content docs\regressao_antes.txt) (Get-Content docs\regressao_depois.txt)
 * O -s impede que o make escreva os comandos de compilação no arquivo.
 * ==========================================================================*/
#include "kernel.h"

#include <stdio.h>
#include <string.h>

/* Maior arquivo de teste que cabe (o de 200 tarefas tem poucos KB). */
#define MAX_ARQUIVO (1 << 20)

/* Lê o arquivo inteiro em 'buf', terminado em '\0'. 0 se não abriu. */
static int ler_arquivo(const char *caminho, char *buf, size_t tam)
{
    FILE *f = fopen(caminho, "rb");
    size_t n;

    if (!f)
        return 0;
    n = fread(buf, 1, tam - 1, f);
    buf[n] = '\0';
    fclose(f);
    return 1;
}

/* Prazos perdidos na simulação inteira: cada perda conta uma vez, no tick
 * em que o relógio alcança o prazo absoluto (verificar_prazos, kernel.c). */
static int rodar_contando_perdas(Simulacao *s)
{
    int perdas = 0;

    while (sim_avancar(s))
        for (int i = 0; i < s->atual.ntarefas; i++)
        {
            const TCB *t = &s->atual.tarefas[i];
            if (t->perdeu_prazo && s->atual.tick == t->deadline_abs)
                perdas++;
        }
    return perdas;
}

int main(int argc, char **argv)
{
    static char buf[MAX_ARQUIVO];

    escalonador_registrar_padroes(); /* como no main.c: antes de carregar */
    for (int a = 1; a < argc; a++)
    {
        Estado e;
        Diagnostico d;
        Simulacao s;
        const char *nome = strrchr(argv[a], '/');
        int perdas;

        nome = nome ? nome + 1 : argv[a];
        if (!ler_arquivo(argv[a], buf, sizeof buf))
        {
            printf("%-40s NAO ABRIU\n", nome);
            continue;
        }
        memset(&e, 0, sizeof e);
        memset(&d, 0, sizeof d);
        memset(&s, 0, sizeof s);
        if (!config_carregar_texto(buf, &e, &d) || !sim_iniciar(&s, &e, &d))
        {
            printf("%-40s RECUSADO erros=%d avisos=%d\n", nome, d.n_erros, d.n_avisos);
            estado_liberar(&e);
            continue;
        }
        perdas = rodar_contando_perdas(&s);
        printf("%-40s tick=%d avisos=%d perdas=%d %s\n",
               nome, s.atual.tick, d.n_avisos, perdas, s.ultimo_evento);
        sim_liberar(&s);
        estado_liberar(&e);
    }
    return 0;
}
