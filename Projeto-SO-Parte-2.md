# Projeto de Sistemas Operativos 2026–27
## Enunciado da 2.ª parte

**LEIC-A / LEIC-T / LETI**

A segunda parte do projeto consiste em 2 exercícios que visam:

1. Desenvolver um servidor para o CloudIST que permita receber, através de *named pipes*, pedidos de reservas de máquinas virtuais iniciados por múltiplos processos clientes;
2. Desenvolver um *signal handler* que permita garantir a duração máxima de utilização das máquinas virtuais, terminando-as forçadamente caso não terminem espontaneamente antes do tempo especificado na fase de definição da reserva.

---

## Código base

O código base fornecido para esta 2.ª parte contém uma implementação do CloudIST que corresponde a uma possível solução da primeira parte do projeto. Também contém uma implementação vazia da interface de programação (API) de cliente.

Os comandos utilizados nesta parte do projeto são os mesmos da primeira parte, com a particularidade do comando **E (ESPERAR)** ser executado apenas no lado do cliente.

---

# Exercício 1. Interação com processos clientes por named pipes

O CloudIST deve passar a ser um processo servidor autónomo, lançado da seguinte forma:

```text
CloudIST <SERVERS> <RAM> <DISK> <CPU> <cores-da-máquina-local>
        <max_clients> <nome_do_FIFO_de_registo>
```

Quando se inicia, o servidor deve criar um *named pipe* cujo nome (*pathname*) é o indicado como 7.º argumento no comando acima. É através deste *named pipe* que os processos clientes se poderão ligar ao servidor e enviar pedidos de início de sessão. O 6.º argumento é o número máximo de clientes atendidos simultaneamente pelo servidor. Os primeiros 5 argumentos são idênticos aos da primeira parte do projeto.

Por outro lado, o cliente deverá ser lançado, com:

```text
client <id_do_cliente> <nome_FIFO_request> <nome_FIFO_response>
       <nome_do_FIFO_de_registo> [ficheiro_input]
```

onde os parâmetros especificam, respetivamente, o identificador do cliente (codificado através de um inteiro), os nomes (*paths*) dos FIFOs usados pelo cliente para enviar os seus pedidos (`nome_FIFO_request`) e para receber as respostas do servidor (`nome_FIFO_response`), o nome (*path*) do FIFO de registo do servidor e, opcionalmente, o nome de um ficheiro que contém uma sequência de comandos para configurar e lançar máquinas virtuais (caso o último parâmetro não seja especificado, o cliente lê os comandos a partir do `stdin`).

É assumido que os clientes são sempre lançados com ids diferentes uns dos outros. Assume-se também que o tamanho máximo para o nome de um FIFO é de **40 bytes/chars** (incluindo o `'\0'`).

Qualquer processo cliente pode ligar-se ao pipe do servidor e enviar-lhe uma mensagem a solicitar o início de uma sessão. Esse pedido contém os nomes de dois *named pipes*, que o cliente previamente criou para a nova sessão. É através destes *named pipes* que o cliente enviará futuros pedidos para o servidor e receberá as correspondentes respostas do servidor no âmbito da nova sessão (ver Figura 1).

![Figura 1: Arquitetura do CloudIST](cloudist-arquitetura.png)

*Figura 1: Arquitetura do CloudIST.*

O servidor deve permitir que existam até `<max_clients>` sessões em simultâneo, sendo cada uma gerida por uma tarefa trabalhadora diferente, para maximizar o paralelismo entre clientes. Quando o servidor recebe um novo pedido de início de sessão mas já tem `<max_clients>` sessões ativas, deve bloquear, esperando que uma sessão termine para que possa criar a nova.

Durante uma sessão, um cliente pode enviar comandos usando os FIFOs de pedidos, recebendo as respostas através do FIFO de respostas.

Note-se que uma sessão do cliente é identificada pelo `id_do_cliente`, que é passado como argumento quando o cliente é arrancado.

Uma sessão dura até ao momento em que o servidor deteta que o cliente está indisponível ou então até o cliente enviar uma mensagem de `disconnect`. Nas subsecções seguintes descrevemos a API cliente do CloudIST em maior detalhe, assim como o conteúdo das mensagens de pedido e resposta trocadas entre os clientes e o servidor.

## API cliente do CloudIST

Para permitir que os processos cliente possam interagir com o processo servidor do CloudIST, existe uma interface de programação (API), em C, a qual designamos por API cliente do CloudIST.

As seguintes operações permitem que o cliente estabeleça e termine uma sessão com o servidor:

### `int cloudIst_connect(char const *req_pipe_path, char const *resp_pipe_path, char const *server_pipe_path, unsigned int client_id)`

Os *named pipes* usados pela troca de pedidos e respostas (isto é, após o estabelecimento da conexão) devem ser criados (chamando `mkfifo`) usando os nomes passados no 1.º e 2.º argumento. O *named pipe* do servidor deve já ter sido previamente criado pelo servidor, e o correspondente nome é passado no 3.º argumento. O `client_id` permite identificar a sessão do cliente no servidor.

Retorna `1` apenas em caso de erro. Em caso de sucesso, retorna `0` e as especificações do CloudIST (Número de servidores, RAM, Disk, CPUs) chegam na mensagem de resposta.

Se o cliente tiver sido bem sucedido na sua conexão com o servidor, deve imprimir no `stdout` uma mensagem a mostrar ao utilizador as especificações recebidas pelo `connect`, tal como exemplificado no código base disponibilizado.

### `int cloudIst_disconnect()`

Termina uma sessão ativa, envia o pedido de desconexão para o FIFO de pedido, fechando os *named pipes* que o cliente tinha aberto quando a sessão foi estabelecida e apagando os *named pipes* do cliente. Deve ter o efeito no servidor de eliminar todos os recursos usados pelo servidor para gerir a sessão deste cliente, juntamente com outra informação relativa a esse mesmo cliente (e.g. reservas que não estão em execução).

Se a sessão terminar enquanto existem máquinas virtuais em execução (correspondentes à reserva do cliente), estas não devem ser interrompidas.

Retorna `0` em caso de sucesso, `1` em caso de erro.

O cliente deverá desconectar-se do servidor após concluir a execução do ficheiro `.conf` fornecido como argumento ou, caso não tenha sido fornecido nenhum ficheiro, após receber o comando `Q`.

Uma vez estabelecida uma sessão, um cliente envia comandos ao servidor usando o FIFO de pedidos e recebe os resultados através do FIFO de respostas.

As seguintes operações só podem ser invocadas após o cliente ter uma sessão estabelecida com o servidor:

- `int cloudIst_define(VMType vm_type)`
- `int cloudIst_reserve(Reservation reservation)`
- `int cloudIst_run(char* reservation_id)`
- `int cloudIst_list_vms()`

Estas funções permitem que o cliente possa invocar os respetivos comandos (`define`, `reserve`, `run` e `list`) já definidos na primeira parte do projeto. Os comandos têm exatamente o mesmo comportamento da primeira parte, com exceção do comando `list`, que deve passar a listar todas as VMs que estão alocadas nos servidores, quer estejam em execução ou não.

Diferentes processos cliente podem existir, todos eles invocando a API acima indicada concorrentemente. Por simplificação, devem ser assumidos estes pressupostos:

- Os processos cliente são *single-threaded*, ou seja, a interação de um cliente com o servidor é sequencial (um cliente só envia um pedido depois de ter recebido a resposta ao pedido anterior).
- Os processos cliente são corretos, ou seja, cumprem a especificação que é descrita no resto deste documento. Em particular, assume-se que nenhum cliente envia mensagens com formato fora do especificado, mas podem terminar (potencialmente de forma abrupta) em qualquer momento.
- Quando um cliente fecha os pipes que o ligam ao servidor e o servidor deteta esse evento, o servidor deve eliminar toda a informação relativa a esse cliente, mantendo porém ativa qualquer reserva atualmente em execução. As reservas que não estejam em execução devem ser eliminadas imediatamente. Contudo não devem ser apagados tipos de VM previamente definidos pelo cliente.
- Assume-se que um cliente só tenta executar reservas que o próprio reservou. Contudo os tipos de VMs criados por um cliente são partilhados por todos os clientes.
- É apenas possível fazer uma reserva por sessão.

## Protocolo de pedidos-respostas

O conteúdo de cada mensagem (de pedido e resposta) da API cliente deve seguir o seguinte formato.

### `cloudIst_connect(...)`

**Mensagem de pedido**

| Campo | Tipo / conteúdo |
|---|---|
| `OP_CODE` | `(char)`, valor `1` |
| Nome do pipe do cliente (pedidos) | `(char[40])` |
| Nome do pipe do cliente (respostas) | `(char[40])` |
| `client_id` | `unsigned int` |

**Mensagem de resposta**

`(char) result \| (size_t) num_servers \| (size_t) ram \| (size_t) disk \| (double) cpus`

**Retorno:** `(int) return`

### `cloudIst_disconnect()`

**Mensagem de pedido:** `(char) OP_CODE=2`

**Mensagem de resposta:** Sem resposta.

**Retorno:** `(int) return`

### `cloudIst_define(VMType vm_type)`

**Mensagem de pedido**

`(char) OP_CODE=3 \| (char*) id \| (char*) input_folder \| (char*) exec_path \| (size_t) ram \| (size_t) disk \| (double) cpu`

**Mensagem de resposta:** `(char) result`

**Retorno:** `(int) return`

### `cloudIst_reserve(Reservation reservation)`

**Mensagem de pedido**

`(char) OP_CODE=4 \| (char*) reservation_id \| (size_t) items_count \| { (char*) vm_type_id, (size_t) amount, (size_t) server_id } [items_count]`

**Mensagem de resposta:** `(char) result`

**Retorno:** `(int) return`

### `cloudIst_run(char* reservation_id)`

**Mensagem de pedido:** `(char) OP_CODE=5 \| (char[40]) reservation_id`

**Mensagem de resposta:** `(char) result`

**Retorno:** `(int) return`

### `cloudIst_list_vms()`

**Mensagem de pedido:** `(char) OP_CODE=6`

**Mensagem de resposta**

`(char) result \| (size_t) num_vms \| { (char[44]) vm_id, (char[40]) vm_type_id, (int) client_id, (size_t) server_id, (char) vm_state } [num_vms]`

**Retorno:** `(int) return`

### Notas sobre o protocolo

- O símbolo `|` denota a concatenação de elementos numa mensagem. Por exemplo, a mensagem de resposta associada à função `cloudIst_disconnect` consiste num byte (`char`) seguido de um outro byte (`char`).
- Todas as mensagens de pedido são iniciadas por um código que identifica a operação solicitada (`OP_CODE`).
- As strings são de tamanho fixo (p.ex., 40 caracteres para o id de um `vm_type` e 1024 para caminhos de ficheiros como `exec_path`). No caso de nomes de tamanho inferior, os caracteres adicionais devem ser preenchidos com `'\0'`.
- O parâmetro `client_id` na mensagem de resposta da operação `list` corresponde ao id do cliente que executou a reserva da VM correspondente.
- O caso no qual o byte (`char`) `result` tem valor igual a `0` indica sucesso; qualquer outro valor indica que a operação não foi bem sucedida.
- As operações da API do cliente devem utilizar o byte `result` recebido para determinar o seu valor de retorno. Assim, se o `result` recebido for `0`, a função deve retornar `0`; caso contrário, deve retornar `1`, indicando que a operação falhou.

## Implementação em duas etapas

Dada a complexidade deste requisito, recomenda-se que a solução seja desenvolvida de forma gradual, em duas etapas que descrevemos de seguida.

### Etapa 1.1: Servidor CloudIST com sessão única

Nesta fase, devem ser assumidas as seguintes simplificações (que serão eliminadas no próximo requisito): o servidor usa uma única tarefa para atender apenas um cliente remoto de cada vez através da tarefa anfitriã, que é responsável por gerir sequencialmente os pedidos de sessão originados pelos clientes, sem delegar ainda a responsabilidade de processar as sessões dos clientes a tarefas trabalhadoras.

**Experimente:** teste a sua implementação cliente-servidor com alguns dos `.confs` que foram disponibilizados para a primeira parte do projeto. Construa e experimente testes mais elaborados que exploram diferentes funcionalidades oferecidas pelo servidor CloudIST.

### Etapa 1.2: Suporte a múltiplas sessões concorrentes

Nesta etapa, a solução composta até ao momento deve ser estendida para suportar os seguintes aspetos mais avançados.

O servidor deve passar a suportar múltiplas sessões ativas em simultâneo usando múltiplas tarefas (*threads*), entre as quais:

- Uma das tarefas do servidor deve ficar responsável por receber os pedidos de conexão que chegam ao servidor através do seu pipe de registo, sendo por isso chamada a **tarefa anfitriã**.
- Existem também `MAX_CLIENTS` tarefas trabalhadoras, cada uma associada a um cliente e dedicada a servir os pedidos do cliente correspondente a esta sessão. As tarefas trabalhadoras devem ser criadas aquando da inicialização do servidor. Note-se que estas tarefas são independentes das necessárias para ler os ficheiros com comandos e executá-los.

A tarefa anfitriã coordena-se com as tarefas que gerem as sessões dos clientes da seguinte forma:

- Quando a tarefa anfitriã recebe um pedido de estabelecimento de sessão por um cliente, a tarefa anfitriã insere o pedido num buffer produtor-consumidor. As tarefas trabalhadoras extraem pedidos deste buffer e comunicam com o respetivo cliente através dos named pipes que o cliente terá previamente criado e comunicado junto ao pedido de estabelecimento da sessão. A sincronização do buffer produtor-consumidor deve basear-se em variáveis de condição (além de mutexes).

**Experimente:** experimente correr os testes cliente-servidor que compôs anteriormente, mas agora lançando-os concorrentemente por 2 ou mais processos cliente.

---

# Exercício 2. Terminação das máquinas virtuais cujo tempo de execução excede o máximo previsto

Estender o CloudIST de forma que as reservas de máquinas virtuais passem a ter uma duração máxima. Isto é:

- O comando de definição das reservas (comando “R”) recebe um parâmetro adicional `<TIMEOUT>`, do tipo `unsigned int`, que especifica a duração máxima em segundos durante o qual as máquinas virtuais associadas com esta reserva podem executar.
- Caso o `TIMEOUT` seja ultrapassado, as VMs devem ser terminadas enviando o signal `SIGTERM` e, caso as VMs não terminem dentro de 2 segundos, enviar o signal `SIGKILL`.
- De seguida, o servidor deve enviar o `SIGUSR1` ao processo cliente responsável pela reserva, para o notificar do sucedido. Para isto ser possível, o cliente deve passar a enviar o seu PID quando se conecta ao servidor. Após receber o signal, o cliente deve imprimir uma mensagem de erro no `stderr` e desconectar-se do servidor.

---

## Ponto de partida

Para resolver a 2.ª parte do projeto, os grupos podem optar por usar como base a sua solução da 1.ª parte do projeto ou aceder ao novo código base. Caso se opte por usar a solução da 1.ª parte do projeto como ponto de partida, poder-se-á aproveitar a lógica de sincronização entre tarefas.

---

## Submissão e avaliação

A submissão é feita através do Fénix até ao dia **11 de dezembro às 23h59**.

Os alunos devem submeter um ficheiro no formato ZIP com o código fonte e o ficheiro `Makefile`. O arquivo submetido não deve incluir outros ficheiros (tais como binários). Além disso, o comando `make clean` deve limpar todos os ficheiros resultantes da compilação do projeto.

Recomendamos que os alunos se assegurem que o projeto compila/corre corretamente nos PCs dos laboratórios. Ao avaliar os projetos submetidos, em caso de dúvida sobre o funcionamento do código submetido, os docentes usarão os PCs dos laboratórios para fazer a validação final.

O uso de outros ambientes para o desenvolvimento/teste do projeto (e.g., macOS, Windows/WSL) é permitido, mas o corpo docente não dará apoio técnico a dúvidas relacionadas especificamente com esses ambientes.

A avaliação será feita de acordo com o método de avaliação descrito no site da cadeira.

Os alunos não podem partilhar código e/ou soluções com outros grupos. O código submetido tem de ser o resultado do trabalho original de cada grupo. A submissão de código com grande grau de semelhança com outros grupos ou realizado recorrendo a entidades externas ao grupo levará à reprovação dos grupos envolvidos e ao reporte da situação à coordenação da LEIC e ao Conselho Pedagógico do IST.

Tal como para a 1.ª entrega, as submissões devem incluir um PDF com a seguinte declaração:

> Nós, abaixo assinados,
>
> [Nome do Estudante 1], n.º [xxxx], [curso]  
> [Nome do Estudante 2], n.º [xxxx], [curso]
>
> declaramos, sob compromisso de honra, que o trabalho intitulado "[Título do Trabalho]", realizado no âmbito da unidade curricular [Nome da UC], resultou da participação ativa de todos os elementos do grupo. Todas as decisões e o conteúdo técnico deste trabalho são da nossa autoria. Foram utilizadas [listar ferramentas de IA] para [funções]. Ao entregar o nosso projeto assumimos a responsabilidade e autoria de qualquer linha de código do projeto e aceitamos que iremos reprovar à unidade curricular caso não sejamos capazes de compreender e/ou explicar qualquer trecho de código da entrega seja no teste prático e/ou na discussão final.
>
> ...
>
> Declaramos que o trabalho é original e respeita as normas académicas em vigor.
>
> [Local], [Data]
>
> Assinaturas:

Na minuta acima, as porções entre parênteses retos devem ser substituídas pela informação pertinente. Salienta-se que os alunos são responsáveis por todo o código submetido, independentemente das ferramentas utilizadas no seu desenvolvimento, devendo ser capazes de o compreender, explicar e justificar. O incumprimento deste requisito poderá resultar em penalizações, incluindo a reprovação do grupo.
