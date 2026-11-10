# Projeto: UI Builder Visual para uma Biblioteca de UI em C++ com SDL3 GPU

O contrato JSON compartilhado pelo Builder e pela biblioteca de runtime está
documentado em [docs/JSON_CONTRACT.md](docs/JSON_CONTRACT.md). Use esse
documento como referência para os campos e para a leitura de projetos e
catálogos.

## 1. Objetivo

Desenvolva uma ferramenta visual de edição de interfaces (UI Builder) integrada à biblioteca de UI já existente neste projeto, desenvolvida em C++ utilizando SDL3 e SDL_GPU.

A ferramenta deve permitir que o usuário importe imagens, geralmente PNGs contendo vários elementos gráficos, selecione regiões dessas imagens para criar sprites, organize uma biblioteca de sprites e utilize esses recursos para montar visualmente janelas e componentes da interface.

Durante a edição, o usuário deve acompanhar uma prévia em tempo real da aparência final da janela, podendo alterar dimensões, selecionar sprites para cada região e ajustar os tamanhos dos cantos e das laterais.

O editor deve funcionar como uma ferramenta de autoria de interfaces, permitindo criar configurações reutilizáveis e exportá-las para arquivos JSON que possam ser carregados pelo sistema de UI existente.

**O objetivo não é criar uma nova biblioteca de UI. É construir uma ferramenta de edição visual para a biblioteca já existente.**

Antes de implementar qualquer funcionalidade, examine o projeto e identifique as interfaces públicas, os formatos de dados e os mecanismos de renderização que já podem ser reutilizados.

---

## 2. Fase inicial — Auditoria do projeto existente

Antes de escrever código, analise a estrutura atual do repositório.

Identifique:

- A API pública da biblioteca de UI.
- Como janelas, painéis, botões e outros componentes são representados.
- Como os sprites são armazenados e referenciados.
- Como as texturas são carregadas e gerenciadas.
- Como o sistema desenha sprites utilizando SDL_GPU.
- Como são configurados os cantos, as laterais e o centro das janelas.
- Se já existe suporte a 9-slice, nine-patch, nine-patch scaling ou mecanismo equivalente.
- Como o sistema define dimensões, alinhamento, padding e margens.
- Como os arquivos JSON são carregados e serializados, caso exista esse recurso.
- Como os recursos gráficos são localizados e carregados em tempo de execução.
- Como o projeto é compilado e quais dependências utiliza.

Não presuma que as funcionalidades acima existem. Confirme sua implementação no código.

### Diretrizes arquiteturais

1. Reutilize a biblioteca de UI existente sempre que possível.
2. Evite duplicar os algoritmos de renderização de sprites e janelas.
3. Caso o editor necessite de uma camada de adaptação, mantenha-a separada da biblioteca principal.
4. Não introduza dependências externas sem necessidade.
5. Preserve as APIs públicas existentes, salvo quando uma mudança for realmente necessária.
6. Não reescreva o sistema de UI.
7. Antes de modificar a arquitetura, apresente um plano breve com os componentes que serão reutilizados e os que precisarão ser criados.

---

## 3. Estrutura geral da ferramenta

Organize a interface do editor em áreas funcionais, com painéis redimensionáveis quando viável.

A disposição inicial deve seguir este modelo:

- **Painel esquerdo — Biblioteca de sprites:** lista dos sprites importados ou criados.
- **Painel central — Editor de imagens:** visualização da imagem-fonte e seleção das regiões que representam sprites.
- **Painel direito — Propriedades:** edição das configurações do sprite ou do componente selecionado.
- **Área de prévia — UI Preview:** visualização da janela que está sendo montada.

A área de prévia poderá ocupar uma região própria ou compartilhar o espaço central por meio de abas, desde que o fluxo de trabalho continue simples e a janela final permaneça visível durante a montagem.

A interface deve ser intuitiva, com controles claramente identificados e sem exigir que o usuário edite JSON manualmente para realizar tarefas comuns.

Se o projeto já possuir uma biblioteca de widgets, utilize-a. Caso contrário, escolha a solução de interface mais compatível com as dependências e a arquitetura atuais, evitando criar uma segunda infraestrutura gráfica desnecessária.

---

## 4. Funcionalidade A — Importação e edição de imagens

Permita importar arquivos de imagem do disco, priorizando PNG com canal alfa.

Requisitos:

- Abrir um seletor de arquivos.
- Carregar a imagem selecionada.
- Exibir a imagem em uma área de trabalho dedicada.
- Preservar a proporção original da imagem.
- Permitir zoom de aproximação e afastamento.
- Permitir deslocar a imagem quando ampliada.
- Exibir as dimensões originais da imagem.
- Permitir trabalhar com imagens grandes sem exigir que sejam exibidas em tamanho real.
- Exibir corretamente áreas transparentes, utilizando um fundo quadriculado ou outro indicador visual de transparência.
- Exibir o nome e o caminho do arquivo-fonte.
- Permitir substituir ou recarregar a imagem, avisando antes de descartar alterações não salvas.

O zoom deve afetar apenas a visualização do editor. As coordenadas registradas para os sprites precisam continuar expressas em pixels da imagem original.

Implemente a conversão correta entre coordenadas da tela e coordenadas da imagem, considerando zoom, deslocamento e escala de exibição.

---

## 5. Funcionalidade B — Seleção de sprites na imagem

O usuário deve conseguir selecionar uma região retangular da imagem com o mouse para criar um sprite.

### Interação

1. O usuário importa uma imagem.
2. Pressiona o botão do mouse sobre a região desejada.
3. Arrasta para definir a área do sprite.
4. Visualiza o retângulo de seleção durante o arraste.
5. Confirma a seleção.
6. Informa o nome do sprite.
7. O sprite é registrado na biblioteca.

Cada sprite deve possuir, no mínimo:

- Identificador estável.
- Nome.
- Referência à imagem-fonte.
- Coordenadas X e Y.
- Largura e altura.
- Metadados opcionais que possam ser úteis à biblioteca de UI existente.

### Edição das regiões

Permita:

- Selecionar sprites já existentes na imagem.
- Visualizar as regiões de todos os sprites por meio de retângulos sobrepostos à imagem.
- Exibir os nomes dos sprites junto às respectivas regiões, quando houver espaço.
- Destacar a seleção atual.
- Alterar as coordenadas e dimensões numericamente.
- Redimensionar a seleção usando alças, caso seja viável.
- Mover uma região sem alterar suas dimensões.
- Renomear sprites.
- Duplicar sprites.
- Excluir sprites, com confirmação quando necessário.

Valide todas as regiões para garantir que tenham dimensões positivas e estejam dentro dos limites da imagem.

Evite duplicações acidentais de nomes ou identificadores. Se dois sprites precisarem compartilhar o mesmo nome, defina uma regra explícita de validação e mantenha identificadores únicos.

A seleção deve permanecer precisa independentemente do zoom e do deslocamento da imagem.

---

## 6. Funcionalidade C — Biblioteca de sprites

Implemente uma biblioteca visual que exiba todos os sprites carregados ou criados.

A biblioteca deve oferecer:

- Lista ou grade de sprites.
- Miniatura de cada sprite.
- Nome.
- Dimensões.
- Identificação da imagem-fonte.
- Seleção de um sprite.
- Pesquisa por nome.
- Ordenação por nome, quando viável.
- Exclusão e renomeação.
- Indicação visual do sprite atualmente selecionado.
- Navegação até a região correspondente na imagem original.

A biblioteca deve suportar sprites provenientes de várias imagens.

Evite duplicar dados de imagem desnecessariamente. Quando vários sprites utilizarem o mesmo arquivo-fonte, prefira compartilhar o recurso de textura, seguindo o gerenciamento de recursos já existente no projeto.

### Importação de uma biblioteca existente

Permita carregar arquivos JSON contendo definições de sprites.

Após a importação:

1. Valide a estrutura do JSON.
2. Resolva os caminhos das imagens.
3. Carregue ou registre os recursos necessários.
4. Valide as regiões dos sprites.
5. Apresente erros compreensíveis se algum recurso estiver ausente ou inválido.
6. Preserve os dados válidos sempre que for seguro fazê-lo.

Não descarte silenciosamente sprites ou metadados desconhecidos. Informe ao usuário quando houver campos incompatíveis ou dados que não possam ser interpretados.

---

## 7. Funcionalidade D — Montagem visual de janelas

Essa é uma das funcionalidades centrais do editor.

Permita que o usuário monte uma janela utilizando sprites da biblioteca, acompanhando imediatamente o resultado na área de prévia.

A janela deve ser configurável por meio de uma representação de nove regiões:

- Canto superior esquerdo.
- Lateral superior.
- Canto superior direito.
- Lateral esquerda.
- Centro.
- Lateral direita.
- Canto inferior esquerdo.
- Lateral inferior.
- Canto inferior direito.

Esse modelo deve ser compatível com o mecanismo utilizado pela biblioteca existente. Caso ela já utilize outra representação equivalente, adapte o editor a essa estrutura.

### Atribuição de sprites

Para cada região, permita:

- Selecionar um sprite da biblioteca.
- Substituir o sprite atualmente atribuído.
- Remover a atribuição.
- Visualizar qual sprite está sendo utilizado.
- Inspecionar suas dimensões originais.

O usuário deve poder montar a janela incrementalmente. Se algumas regiões ainda não estiverem configuradas, o editor deverá exibir as regiões restantes como vazias ou com uma indicação visual de configuração pendente, sem gerar erros.

### Prévia em tempo real

A prévia deve refletir imediatamente as alterações feitas nas propriedades.

Por exemplo:

- Alterar o sprite do canto superior esquerdo deve atualizar somente a região correspondente.
- Alterar a lateral superior deve atualizar sua aparência na janela.
- Alterar o centro deve atualizar o fundo interno.
- Alterar as dimensões da janela deve recalcular o posicionamento das regiões.
- Alterar o tamanho dos cantos deve modificar as regiões correspondentes.

A prévia precisa utilizar o sistema real de renderização de UI, sempre que possível. Não desenhe uma representação simplificada que produza resultados diferentes daqueles observados no jogo.

---

## 8. Funcionalidade E — Configuração dos cantos e laterais

Implemente controles para definir os tamanhos das regiões da janela.

O usuário deve conseguir configurar:

- Largura do canto esquerdo.
- Largura do canto direito.
- Altura do canto superior.
- Altura do canto inferior.
- Dimensões finais da janela.
- Comportamento de preenchimento do centro e das laterais, conforme suportado pela biblioteca.

Os tamanhos dos cantos devem ser independentes das dimensões originais dos sprites quando o sistema permitir esse comportamento.

### Atualização dinâmica

A alteração de qualquer valor deve atualizar a prévia imediatamente.

Exemplo:

Uma janela utiliza cantos de 24×24 pixels. O usuário altera a largura dos cantos para 32 pixels.

A prévia deve recalcular a largura ocupada pelos cantos e o espaço disponível para as laterais e o centro, preservando a geometria correta do conjunto.

A alteração da altura superior deve modificar a região superior da janela sem deslocar indevidamente os cantos inferiores.

Não assuma que todas as laterais são simétricas. O lado esquerdo pode ter uma largura diferente do lado direito, assim como a parte superior pode ter uma altura diferente da inferior.

### Regras geométricas

Garanta que:

- Nenhuma região tenha dimensões negativas.
- Os cantos não ultrapassem os limites da janela.
- As laterais preencham corretamente o espaço entre os cantos.
- O centro ocupe a área restante.
- A prévia continue correta em janelas pequenas e grandes.
- A soma das dimensões das regiões não gere sobreposição involuntária.
- Quando a janela for menor que a soma das dimensões dos cantos, seja aplicado um comportamento explícito e consistente, como limitar os cantos ou impor uma dimensão mínima.

Se a biblioteca suportar diferentes políticas de escala, repetição ou estiramento, permita selecionar o comportamento por região quando isso fizer sentido.

---

## 9. Funcionalidade F — Configuração de preenchimento e escala

Para cada região da janela, considere os modos de preenchimento compatíveis com o renderer:

- **Stretch:** estica o sprite para preencher a região.
- **Tile:** repete o sprite para preencher a região.
- **Fixed:** mantém o tamanho original, quando compatível com o layout.
- **None:** não desenha a região.

Não implemente modos que não possam ser suportados pela biblioteca sem uma alteração explícita e justificada.

A escolha do modo deve ser visualmente perceptível na prévia.

Para o modo Tile, trate corretamente os fragmentos parciais nas extremidades, evitando que a textura seja deformada para preencher o espaço restante.

Caso a biblioteca ainda não suporte esses modos, registre essa limitação e proponha uma extensão mínima da API. Não esconda a diferença entre uma funcionalidade real e uma funcionalidade ainda não implementada.

---

## 10. Funcionalidade G — Prévia interativa da janela

A prévia deve ser uma área de edição, não apenas uma imagem estática.

Permita:

- Visualizar a janela em suas dimensões configuradas.
- Redimensionar a janela por campos numéricos.
- Selecionar diferentes dimensões predefinidas, se útil.
- Ampliar e reduzir a visualização.
- Centralizar a janela na área de prévia.
- Exibir os limites das nove regiões quando o modo de edição estiver ativo.
- Destacar uma região ao selecioná-la.
- Mostrar as dimensões de cada região.
- Exibir um fundo quadriculado ou neutro quando houver transparência.
- Alternar entre visualização de edição e visualização final.

Na visualização final, o usuário deve enxergar a janela sem as guias de edição, bordas auxiliares ou elementos de seleção.

A visualização deve preservar a proporção e permitir avaliar o resultado mesmo quando a janela for maior que a área disponível no editor.

Se o sistema de UI suportar elementos adicionais, como título, ícone, botão de fechar ou conteúdo interno, permita incluí-los na prévia como componentes independentes.

Não exija que o usuário configure esses componentes para conseguir testar a moldura básica da janela.

---

## 11. Funcionalidade H — Persistência e formato JSON

O editor deve permitir salvar e carregar as bibliotecas de sprites e as definições das janelas.

Antes de criar um formato novo, verifique se o projeto já possui um formato de serialização. Se existir, reutilize-o ou estenda-o de maneira compatível.

Caso seja necessário criar um formato, separe claramente:

1. A definição dos arquivos de imagem.
2. A definição dos sprites.
3. A definição dos componentes de UI.
4. A configuração das janelas e de suas nove regiões.

### Exemplo conceitual de estrutura

O JSON abaixo é apenas uma referência estrutural. Adapte nomes, campos e organização à API real do projeto.

```json
{
  "version": 1,
  "images": [
    {
      "id": "ui_atlas",
      "path": "assets/ui_atlas.png"
    }
  ],
  "sprites": [
    {
      "id": "window_corner_tl",
      "name": "Window Corner Top Left",
      "image": "ui_atlas",
      "rect": {
        "x": 0,
        "y": 0,
        "width": 24,
        "height": 24
      }
    }
  ],
  "windows": [
    {
      "id": "main_window",
      "name": "Main Window",
      "size": {
        "width": 480,
        "height": 320
      },
      "borders": {
        "left": 24,
        "right": 24,
        "top": 24,
        "bottom": 24
      },
      "regions": {
        "top_left": "window_corner_tl",
        "top": null,
        "top_right": null,
        "left": null,
        "center": null,
        "right": null,
        "bottom_left": null,
        "bottom": null,
        "bottom_right": null
      }
    }
  ]
}
```

### Requisitos de serialização

- Utilize identificadores estáveis.
- Mantenha referências entre sprites e imagens.
- Permita que vários componentes utilizem o mesmo sprite.
- Armazene os caminhos dos recursos de maneira consistente.
- Defina como os caminhos relativos são resolvidos.
- Valide referências inexistentes.
- Inclua uma versão do formato.
- Evite armazenar informações deriváveis que possam ficar inconsistentes.
- Preserve campos adicionais quando for seguro fazê-lo.
- Informe falhas de carregamento e gravação.
- Não sobrescreva arquivos silenciosamente quando houver risco de perda de dados.

Implemente a exportação de forma que as definições produzidas possam ser consumidas diretamente pela biblioteca de UI do projeto.

Se a biblioteca existente exigir outra estrutura, faça a conversão no editor ou crie uma camada de serialização compatível.

---

## 12. Funcionalidade I — Gerenciamento do projeto e arquivos

Implemente operações básicas de projeto:

- Criar um projeto de UI.
- Abrir um projeto existente.
- Salvar.
- Salvar como.
- Importar imagens.
- Importar bibliotecas de sprites em JSON.
- Exportar a biblioteca atual.
- Salvar e carregar definições de janelas.
- Alertar sobre alterações não salvas.
- Apresentar mensagens de erro claras.

Não misture o estado temporário da interface do editor com os dados persistentes do projeto.

Zoom, posição da câmera, seleção atual e visibilidade das guias devem ser tratados como estado de edição, salvo quando houver uma razão clara para persistir essas informações.

---

## 13. Arquitetura sugerida

Adapte esta proposta à estrutura existente. Ela não deve ser implementada literalmente se o projeto já possuir componentes equivalentes.

Considere separar as seguintes responsabilidades:

- **EditorApplication:** ciclo de vida e inicialização.
- **ProjectDocument:** estado persistente do projeto.
- **ImageAssetManager:** imagens importadas e respectivos recursos.
- **SpriteLibrary:** definições e consultas de sprites.
- **SpriteAtlasEditor:** seleção e edição de regiões na imagem.
- **SpriteBrowser:** lista, miniaturas e pesquisa.
- **WindowBuilder:** configuração das nove regiões e propriedades da janela.
- **WindowPreview:** renderização da prévia usando a biblioteca real.
- **PropertyInspector:** edição das propriedades do elemento selecionado.
- **ProjectSerializer:** importação, validação e exportação JSON.

Evite compartilhar estado global mutável entre esses componentes.

Defina uma fonte de verdade para cada dado. A lista de sprites, as propriedades do sprite selecionado e a prévia devem refletir o mesmo modelo de projeto.

Sempre que possível, separe a lógica de edição e serialização da interface visual, facilitando testes e futuras extensões.

---

## 14. Desempenho e gerenciamento de recursos

Como o projeto utiliza SDL3 e SDL_GPU, respeite as regras de ciclo de vida e sincronização dos recursos gráficos.

- Reutilize texturas carregadas.
- Evite recarregar a imagem-fonte a cada alteração de seleção.
- Evite recriar pipelines e recursos GPU a cada frame.
- Atualize apenas os elementos necessários.
- Use as operações de upload e renderização previstas pela API existente.
- Evite bloqueios desnecessários no loop principal.
- Garanta a destruição correta dos recursos.
- Não mantenha referências inválidas após remover imagens ou sprites.
- Não permita que a exclusão de um sprite deixe referências pendentes nas janelas.
- Mantenha o editor responsivo durante a edição de imagens grandes.

O desempenho deve ser adequado para uso interativo, sem otimizações prematuras que tornem a arquitetura mais complexa.

---

## 15. Testes e critérios de validação

Implemente testes para as partes que não dependem diretamente da interface gráfica, especialmente:

- Conversão de coordenadas entre tela e imagem.
- Seleção de retângulos com zoom e deslocamento.
- Validação dos limites dos sprites.
- Cálculo geométrico das nove regiões.
- Comportamento com janelas menores que as bordas.
- Serialização e desserialização JSON.
- Resolução de caminhos relativos.
- Validação de referências entre sprites, imagens e janelas.
- Comportamento ao excluir sprites utilizados por componentes.
- Carregamento de projetos inválidos ou incompletos.

Valide visualmente os seguintes fluxos:

1. Importar um PNG.
2. Selecionar vários sprites.
3. Salvar a biblioteca em JSON.
4. Fechar e reabrir o projeto.
5. Verificar se os sprites e as regiões foram preservados.
6. Montar uma janela utilizando os sprites.
7. Alterar os tamanhos dos cantos e laterais.
8. Redimensionar a janela.
9. Alternar entre visualização de edição e visualização final.
10. Exportar a configuração e carregá-la na biblioteca original.

Não declare um teste visual como concluído sem executar e inspecionar o resultado.

---

## 16. Plano de implementação

Implemente o projeto em etapas pequenas e verificáveis.

### Etapa 1 — Auditoria
Identificar a API existente, as dependências, o sistema de renderização e os formatos de dados.

### Etapa 2 — Modelo de dados
Definir imagens, sprites, janelas, regiões, propriedades e serialização.

### Etapa 3 — Editor de sprites
Implementar importação de imagens, zoom, deslocamento, seleção retangular e biblioteca de sprites.

### Etapa 4 — Janela e nove regiões
Implementar atribuição dos sprites, dimensões, bordas e cálculo geométrico.

### Etapa 5 — Prévia real
Integrar a janela montada ao renderer existente e atualizar a prévia em tempo real.

### Etapa 6 — Persistência
Implementar abertura, gravação, importação e exportação de projetos.

### Etapa 7 — Validação
Executar os testes, corrigir problemas e verificar o fluxo completo de edição.

Ao final de cada etapa, compile o projeto e verifique as alterações antes de prosseguir.

---

## 17. Entregáveis

Ao finalizar, apresente:

1. Resumo da arquitetura original.
2. Decisões arquiteturais tomadas.
3. Estrutura final dos diretórios.
4. Lista dos arquivos criados e modificados.
5. Descrição dos recursos implementados.
6. Formato JSON definitivo e suas regras.
7. Instruções para compilar e executar o editor.
8. Instruções para criar, salvar e carregar um projeto.
9. Exemplo de uma janela montada com nove regiões.
10. Resultado dos testes realizados.
11. Limitações conhecidas e próximos passos.

## Critério de conclusão

O projeto estará concluído quando for possível abrir o editor, importar uma imagem PNG, selecionar regiões e registrá-las como sprites, visualizar e gerenciar esses sprites em uma biblioteca, montar uma janela com as nove regiões, alterar seus cantos e laterais, acompanhar as alterações em tempo real e salvar ou carregar o resultado em JSON compatível com a biblioteca de UI existente.

**Comece pela auditoria do projeto. Não implemente o editor antes de entender a API de UI e a forma como as janelas são renderizadas atualmente.**
