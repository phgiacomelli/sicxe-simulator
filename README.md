# SIC/XE Simulator

## Integrantes: Caetano Blanke, Carlos Felipe Bellomo, Gustavo Serratte Skieresz, Henrique Weege Voigt, Ian Xavier Freitas, Paulo Henrique Anesi Giacomelli, Tiago Wolowski


Simulador da arquitetura SIC/XE desenvolvido em C++20 para a disciplina de
Programação de Sistemas. O projeto reúne uma máquina virtual com interface
gráfica, um montador, um processador de macros, um ligador e um carregador relocador.

## Etapas do projeto

### 1. Máquina virtual

Concluída. A máquina virtual simula a memória, os registradores e a execução
das 38 instruções suportadas pelo projeto, incluindo os modos de
endereçamento. A interface em Qt permite carregar programas, executar uma
instrução por vez ou continuamente e acompanhar os registradores e a memória.

A entrada é código de máquina, em texto hexadecimal ou arquivo binário.

### 2. Montador

Concluído. O montador transforma código assembly em um arquivo binário
(`.bin`) e uma listagem com os endereços e bytes gerados (`.lst`). Trabalha
em duas passagens: a primeira calcula os endereços e registra os símbolos;
a segunda resolve as referências e gera o código de máquina.

São aceitas instruções dos formatos 2, 3 e 4, além das diretivas `START`,
`END`, `BASE`, `NOBASE`, `BYTE`, `WORD`, `RESB` e `RESW`. O binário usa
endereços fixos e pode ser carregado na máquina virtual.

### 3. Processador de macros

Integrado ao montador pelo executável `SICXEMacroAssembler`. Processa macros
em uma passagem antes da montagem, com parâmetros posicionais, rótulo formal,
redefinições, definições/chamadas aninhadas e rótulos locais `.SER`.
Gera `MASMAPRG.ASM` e entrega exatamente esse texto ao montador em modo
absoluto, que produz `.bin` e `.lst`. `SICXEAssembler` continua disponível
para montagem direta, sem expansão.

### 4. Ligador

O ligador reúne módulos objeto SIC/XE em duas passagens.
A primeira posiciona as seções na ordem recebida, calcula o ponto de entrada
e constrói a tabela de símbolos globais. A segunda combina o código e os
dados, preserva as áreas reservadas e resolve as referências externas.

A biblioteca `sicxe_linker` expõe `linker::link(modules, mode)`, que recebe
módulos objeto na ordem de ligação e devolve o resultado em memória.

- `AbsoluteLinkMode{loadAddress}` aplica a relocação final, preenche as áreas
  reservadas com zeros e entrega os bytes, o endereço de carga e o PC inicial.
  A carga precisa caber no espaço de 20 bits e a imagem precisa ter pelo menos
  um byte para ser carregada na VM.
- `RelocatableLinkMode{}` entrega um módulo objeto combinado e seus registros
  `H/T/M/E` serializados. O objeto preserva os espaços reservados e os
  ajustes que dependem do endereço de carga. Ele pode ser ligado novamente
  em modo absoluto.

A saída relocável exige que o valor de formato 4 caiba em 20 bits antes da
carga. A saída absoluta verifica a faixa depois de aplicar a carga. Valores
`WORD` usam aritmética de 24 bits. Os dois modos devolvem diagnósticos em caso
de falha.

### 5. Carregador

O carregador lê um `.obj` combinado, preenche as reservas com zeros e aplica
os ajustes de relocação no endereço de carga escolhido. O PC inicial é a soma
da carga com o deslocamento de entrada do registro `E`. Quando `E` não informa
deslocamento, o PC inicial é o próprio endereço de carga. A VM recebe os bytes
prontos, o endereço de carga e o PC inicial pelo mesmo fluxo usado para `.bin`.

## Compilar e executar

**Requisitos para compilar a interface**

- CMake 3.21 ou superior e um compilador C++20, como o MSVC no Windows.
- Qt 6 compatível com o compilador, com os módulos Core, Widgets e Concurrent.
- Para os testes, Qt Test e GoogleTest. O CMake tenta baixar o GoogleTest se necessário.

**Linux**

```bash
cmake -S . -B build
cmake --build build --parallel
./build/SICXESimulator
```

**Windows (PowerShell)**

Com o projeto já compilado em Debug pelo Visual Studio, abra o PowerShell na
raiz do projeto. Ajuste o caminho da primeira linha para a pasta `bin` do Qt
usado na compilação e execute:

```powershell
$env:Path = "C:\Qt\6.11.2\msvc2022_64\bin;$env:Path"
.\build\Debug\SICXESimulator.exe
```

Na aba **Máquina Virtual**, use **Carregar Programa** para abrir um binário,
inserir bytes em hexadecimal ou abrir um objeto combinado. Para binário ou texto
hexadecimal, informe o endereço de carga e o PC inicial em hexadecimal. Use **Executar Passo**
para avançar uma instrução ou **Executar** para execução contínua.
**Pausar** interrompe a execução e
permite carregar outro programa ou reiniciar a máquina.

A VM não possui instrução `HALT` nem para automaticamente ao chegar ao fim
dos bytes carregados. Em programas com um laço final, use **Pausar**.

## Demonstrar o fluxo completo na interface

Na aba **Fluxo do Programa**, use **Abrir exemplo da demonstração** para selecionar
os dois fontes incluídos, [`main.asm`](examples/program-flow/main.asm) e
[`twice.asm`](examples/program-flow/twice.asm). Para usar outros fontes, adicione
um ou mais arquivos `.asm` e confira a ordem da lista antes de iniciar.

1. Selecione o modo **Relocável**, clique em **Iniciar** e use **Próxima etapa**
   para acompanhar a expansão de macros e as duas passagens do montador para cada
   fonte. Abra **Registros objeto** na segunda passagem para ver o `.obj` de cada
   segmento.
2. Na primeira passagem do ligador, confira a posição de cada seção e a tabela
   de símbolos globais. Na segunda, use **Campos corrigidos** e **Objeto combinado**
   para inspecionar a resolução das referências e o `.obj` resultante.
3. Informe a carga `100` em hexadecimal e avance para preparar a carga. Abra
   **Ajustes da carga** para comparar os campos antes e depois da relocação.
   O PC inicial do exemplo é `000101`.
4. Clique em **Carregar na VM** e use **Executar Passo** cinco vezes. O registrador
   `A` e a palavra no endereço `00010E` contêm `00000E` em hexadecimal (14 em decimal).

Selecione uma etapa concluída para rever seus resultados e use **Próximo detalhe**
para percorrer os detalhes disponíveis. Em modo **Absoluto**, informe a carga antes
da segunda passagem do ligador. O ligador já entrega a imagem final e o PC para a VM.

## Montar um programa

A compilação também gera o executável `SICXEAssembler`. Para montar o
exemplo incluído no projeto:

```bash
./build/SICXEAssembler tests/assembler/fixtures/sum-and-table.asm \
  -o build/sum-and-table.bin -l build/sum-and-table.lst
```

Os arquivos de saída não podem existir antes da execução. Os diretórios de
saída precisam existir e permitir a criação de hard links.

Para executar esse exemplo, carregue o binário na interface com endereço
de carga e PC inicial `100`, em hexadecimal. Após 28 passos, o registrador
A e a palavra no endereço `12C` contêm o resultado 37. O programa termina
em um laço, portanto pause a execução nesse ponto.

Para compilar sem a interface gráfica e sem depender de Qt:

```bash
cmake -S . -B build-core -DSICXE_BUILD_QT=OFF
cmake --build build-core --parallel
```

## Montar um programa com macros

```bash
./build/SICXEMacroAssembler tests/macros/fixtures/nested-sum.asm \
  -o build/nested-sum.bin -l build/nested-sum.lst
```

Esse exemplo define uma macro dentro de outra, faz uma chamada aninhada e
usa `.SER` no laço. Soma 1 a 5, dobra e acrescenta 7. O binário tem 4160
bytes; carregue em `100`, com PC inicial `100` (hexadecimal). Após 28 passos,
A e a palavra em `12C` valem `000025` hexadecimal, ou 37 decimal. Pause no
laço final. A expansão esperada está em
[`nested-sum-expanded.asm`](tests/macros/fixtures/nested-sum-expanded.asm).

Uso: `SICXEMacroAssembler SOURCE [-o OUTPUT.bin] [-l OUTPUT.lst]`. Aceita
também `--output`, `--listing`, `--` e `--help`/`-h`. Sem opções de saída,
substitui a extensão da **fonte original** por `.bin` e `.lst` no diretório
dela. Retorna `0` em sucesso/ajuda, `1` em erro de processamento/I/O e `2`
em argumentos inválidos.

**Atenção à fonte expandida:** `MASMAPRG.ASM` é publicado no diretório de
trabalho atual, não necessariamente junto da entrada. O nome é fixo e o
conteúdo anterior é substituído após gravação completa em arquivo temporário
e troca atômica. Não use esse caminho como fonte ou saída binária/listagem,
inclusive por aliases. Links simbólicos e destinos não regulares nesse
caminho são recusados. Outros arquivos `.asm` não são ignorados pelo Git.

Falhas de leitura, expansão ou publicação preservam a versão anterior de
`MASMAPRG.ASM`. Após publicação bem-sucedida, a nova versão permanece mesmo
se a montagem ou geração de `.bin`/`.lst` falhar. Binário/listagem nunca são
sobrescritos e seguem a política de diretórios/hard links da montagem direta.
Não há transação única dos três arquivos nem garantia contra desligamento
abrupto ou interferência externa durante as operações de publicação.

Erros de assembly identificam linha/coluna em `MASMAPRG.ASM`, seguidos pela
origem na fonte original e cadeia de chamadas, quando disponíveis. A origem
é por linha: a coluna pode mudar após substituições. Erros de macro apontam
diretamente à fonte original. Nenhum erro de montagem publica binário/listagem
parciais de sucesso.

## Montar e ligar módulos objeto

`SICXEObjectAssembler` monta um fonte por vez em formato objeto, com suporte a
`EXTDEF` e `EXTREF`. Sem `-o`, usa o nome do fonte com extensão `.obj` no mesmo
diretório. `SICXELinker` recebe um ou mais módulos em ordem de ligação.

```bash
./build/SICXEObjectAssembler tests/linker/fixtures/main.asm -o build/main.obj
./build/SICXEObjectAssembler tests/linker/fixtures/twice.asm -o build/twice.obj
./build/SICXELinker --absolute 0x100 build/main.obj build/twice.obj -o build/linked.bin
```

`--absolute` aceita o endereço de carga em decimal ou com prefixo `0x` para
hexadecimal. O comando grava o `.bin` e imprime o endereço de carga e o PC
inicial. Para testar o exemplo na VM, informe `100` em ambos os campos
hexadecimais. Após cinco passos, `A` e a palavra no endereço `113` contêm
`00000E` em hexadecimal, ou 14 em decimal. O programa chega ao laço final.

`--relocatable` grava um `.obj` combinado que pode ser carregado diretamente
na interface ou convertido em `.bin`. Os comandos abaixo produzem os mesmos
bytes e PC inicial da ligação direta do exemplo.

```bash
./build/SICXELinker --relocatable build/main.obj build/twice.obj -o build/linked.obj
./build/SICXELinker --absolute 0x100 build/linked.obj -o build/from-object.bin
```

Sem `-o`, o ligador usa `linked.bin` ou `linked.obj` no diretório de trabalho,
conforme o modo. As duas ferramentas aceitam `--output` e `--help` (`-h`).
Retornam `0` em caso de sucesso ou ajuda, `1` em caso de falha de processamento
ou de arquivo e `2` para argumentos inválidos. Escolha destinos novos em
diretórios existentes que permitam criar hard links.

## Carregar um objeto relocável

Monte e ligue os módulos abaixo para gerar um objeto com a entrada deslocada
em um byte em relação ao endereço de carga.

```bash
./build/SICXEObjectAssembler tests/loader/fixtures/main.asm -o build/loader-main.obj
./build/SICXEObjectAssembler tests/loader/fixtures/twice.asm -o build/loader-twice.obj
./build/SICXELinker --relocatable build/loader-main.obj build/loader-twice.obj -o build/loader-demo.obj
```

Em **Carregar Programa**, selecione **Arquivo objeto relocável** e abra
`build/loader-demo.obj`. Informe a carga em hexadecimal. Com carga `100`,
o diálogo calcula o PC inicial `000101`. Após cinco passos de execução,
`A` e a palavra no endereço `10E` contêm `00000E` em hexadecimal (14 em decimal).
Com carga `A00`, o PC inicial é `000A01` e o resultado fica no endereço `A0E`.
Se o arquivo ainda tiver referências externas, passe os módulos pelo ligador
antes de carregar.

## Testes

Depois de compilar, execute:

```bash
ctest --test-dir build --output-on-failure
```

Se usou a configuração sem Qt, substitua `build` por `build-core`. Os testes
cobrem a máquina virtual, o montador, o motor de macros, o ligador e a integração
entre os executáveis. Na configuração com Qt, há testes do controlador e da
interface, que rodam sem abrir uma janela.

O alvo `LinkerTests` verifica leitura e escrita de objetos, as duas passagens,
os diagnósticos e a equivalência entre a ligação direta e a relocação do
objeto combinado. `ObjectPassOneTest` (em `AssemblerTests`) verifica a primeira
passagem em modo objeto e as declarações externas. As suítes `ObjectAssemblerTest` e
`ObjectAssemblerDecoderTest` cobrem a emissão e a compatibilidade das instruções
com a VM. Os testes `LinkerCliAcceptance` e `LinkerCliFailures` exercitam os
comandos com arquivos reais, inclusive a carga e a execução da imagem na VM.
O filtro abaixo seleciona esses casos.

```bash
ctest --test-dir build -R 'ObjectRecordsTest|MalformedObjectTest|LinkPass(One|Two)Test|LinkerTest|ObjectPassOneTest|ObjectAssembler|LinkerCli' --output-on-failure
```

Os testes do carregador verificam os diagnósticos e comparam a carga absoluta
com a carga relocável em dois endereços, incluindo o resultado da execução na VM.

```bash
ctest --test-dir build -R 'Loader|InterfaceTests' --output-on-failure
```

## Contribuir

As orientações para trabalhar no código e verificar as mudanças estão em
[CONTRIBUTING.md](CONTRIBUTING.md).
