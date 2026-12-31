# Xtreme360

[English](README.md) · **[Site](https://msntsroot.github.io/xtreme360/)**

Launcher livre para Xbox 360 com RGH ou JTAG: simples, rápido e personalizável.

![Tela de início do Xtreme360](docs/screens/pt-BR/home.png)

**Em beta.** Testado em um só console, então pode ter erros.

- **[Baixar](https://github.com/msntsroot/xtreme360/releases)**
- **[Guia de instalação](docs/instalar.md)**, com pendrive ou com o Aurora

## O que já funciona

- Jogos em pasta, GOD e XBLA, homebrews e emuladores, em capas, mosaico, vitrine ou lista
- Capa e fundo de cada jogo, baixados pelo launcher ou escolhidos por você
- Copiar, mover, renomear e excluir entre HD, memória interna e USB, com as pastas do sistema protegidas
- Servidor FTP, desligado por padrão
- Atualização pelo próprio launcher, com assinatura conferida (a partir da 0.0.2)
- Tempo de jogo de cada jogo (a partir da 0.0.3)
- Pesquisa em jogos, apps e opções
- Cores, cantos, sombra e fundo ajustáveis, em um arquivo de tema que dá para compartilhar
- Temperaturas, memória e espaço, com aviso se a memória interna estiver com defeito
- Avatar do perfil, que entra sozinho ao ligar
- Português e inglês
- Full HD, de verdade, a 60 quadros por segundo

## O que falta para a v1

- Controles Xbox One/Series, GameSir e genéricos por USB, com detecção automática e mapeador

## Telas

Desenhadas pelo próprio launcher, com jogos de demonstração.

| | |
|---|---|
| ![Início](docs/screens/pt-BR/home.png)<br>Início | ![Jogos, em capas](docs/screens/pt-BR/games.png)<br>Jogos, em capas |
| ![Jogos, em mosaico](docs/screens/pt-BR/mosaic.png)<br>Jogos, em mosaico | ![Jogos, em vitrine](docs/screens/pt-BR/showcase.png)<br>Jogos, em vitrine |
| ![Jogos, em lista](docs/screens/pt-BR/list.png)<br>Jogos, em lista | ![Opções de cada tela, no START](docs/screens/pt-BR/panel.png)<br>Opções de cada tela, no START |
| ![Detalhes do jogo](docs/screens/pt-BR/details.png)<br>Detalhes do jogo | ![Excluir sempre pergunta antes](docs/screens/pt-BR/delete.png)<br>Excluir sempre pergunta antes |
| ![Apps e emuladores](docs/screens/pt-BR/apps.png)<br>Apps e emuladores | ![Arquivos: copiar do pendrive](docs/screens/pt-BR/files.png)<br>Arquivos: copiar do pendrive |
| ![Arquivos: o que ocupa o HD](docs/screens/pt-BR/files-hdd.png)<br>Arquivos: o que ocupa o HD | ![Arquivos: dois painéis](docs/screens/pt-BR/folders.png)<br>Arquivos: dois painéis |
| ![Arquivos: copiar, mover, renomear](docs/screens/pt-BR/file-actions.png)<br>Arquivos: copiar, mover, renomear | ![Teclado na tela](docs/screens/pt-BR/rename.png)<br>Teclado na tela |
| ![Teste do controle](docs/screens/pt-BR/pad-test.png)<br>Teste do controle | ![Aparência](docs/screens/pt-BR/look.png)<br>Aparência |
| ![Cor própria](docs/screens/pt-BR/picker.png)<br>Cor própria | ![Um tema feito nela](docs/screens/pt-BR/theme.png)<br>Um tema feito nela |
| ![Idioma, muda na hora](docs/screens/pt-BR/language.png)<br>Idioma, muda na hora | ![Rede e FTP](docs/screens/pt-BR/network.png)<br>Rede e FTP |
| ![Atualização](docs/screens/pt-BR/update.png)<br>Atualização | ![Formato não aceito](docs/screens/pt-BR/files-unreadable.png)<br>Pendrive que o Xbox não lê |
| ![Sistema](docs/screens/pt-BR/system.png)<br>Sistema | ![Aviso de memória com defeito](docs/screens/pt-BR/system-bad.png)<br>Aviso de memória com defeito |
| ![Pesquisa em tudo](docs/screens/pt-BR/search-typed.png)<br>Pesquisa em tudo | ![Menu, no BACK](docs/screens/pt-BR/menu.png)<br>Menu, no BACK |

## Compilar

Precisa de Linux, Git e Podman (ou Docker).

```bash
git clone --recurse-submodules https://github.com/msntsroot/xtreme360.git
cd xtreme360
tools/test.sh            # testes no PC, só precisa de cmake e g++
tools/build.sh           # gera os .xex em build-xbox/
```

Na primeira vez, `tools/build.sh` compila o compilador do [xsdk](https://github.com/xenosworks/xsdk). Demora, usa
cerca de 7 GB durante o processo e guarda o resultado em `~/.cache/xtreme360`.

O projeto não usa nem aceita material do kit de desenvolvimento da Microsoft (XDK).

## Traduzir

Cada idioma é um arquivo em [`lang/`](lang). Para adicionar um:

1. Copie `lang/en.json` para o código do idioma, como `lang/es.json`.
2. Traduza só o texto à direita dos dois-pontos. Em `language_name`, escreva o nome do idioma nele mesmo.
3. Mantenha `{0}` e `{1}`: o launcher troca cada um por um número ou nome, e eles podem mudar de lugar na frase.
4. Abra um pull request. Um teste confere o arquivo sozinho.

Não precisa programar nem compilar. Texto que faltar aparece em inglês.

## Contribuir

Commits e pull requests em inglês, no padrão [Conventional Commits](https://www.conventionalcommits.org), como
`feat(core): sort games by play time`.

## Pastas

| Pasta | O que tem |
|---|---|
| `src/core` | Leitura de jogos, biblioteca e temas; compila e é testado no PC |
| `src/ui` | As telas; desenham no console e no PC |
| `src/services` | Servidor FTP |
| `src/app` | O launcher no console |
| `src/probe` | App que confere no console o que o launcher precisa |
| `lang` | Um arquivo por idioma |
| `plugin` | Plugin que continua ativo durante os jogos |
| `tests` | Testes do `core` |
| `tools` | Scripts de compilação, teste e pacote |
| `keys` | Chave pública que confere as atualizações |
| `docs` | Guias de instalação e imagens das telas |
| `site` | O site, em Vue, publicado no GitHub Pages |

## Licença

GPL-3.0. Os componentes de terceiros estão em [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Projeto independente, sem vínculo com a Microsoft. Xbox é marca registrada da Microsoft.
