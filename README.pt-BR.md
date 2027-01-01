# Xtreme360

[English](README.md) · [Site](https://open-xtreme-360.github.io/open-xtreme360/) · [Baixar](https://github.com/Open-Xtreme-360/open-xtreme360/releases/latest) · [Guia de instalação](docs/instalar.md)

O launcher de código aberto para Xbox 360 com RGH ou JTAG. Jogos, emuladores e arquivos, em Full HD a 60 quadros por segundo.

![Tela de início do Xtreme360](docs/screens/pt-BR/home.png)

> **Em beta**, e testado em [um só console](#testado-em). Guarde o launcher que você usa hoje até ter certeza.

## O que ele faz

- **Jogos:** em pasta, GOD e XBLA, encontrados sozinhos, com tempo de jogo, favoritos e capas de [um endereço seu](https://open-xtreme-360.github.io/open-xtreme360/server/#covers)
- **Seu próprio servidor:** os jogos do computador aparecem entre os outros, para [baixar ou jogar pela rede](https://open-xtreme-360.github.io/open-xtreme360/server/) (experimental, e desligado até você ligar no servidor)
- **Arquivos:** copia, move e apaga entre HD e pendrives, e por FTP
- **Plugins**, todos desligados até você querer: [emuladores](https://open-xtreme-360.github.io/open-xtreme360/emulators/), [navegador](https://open-xtreme-360.github.io/open-xtreme360/browser/) e [mais controles](https://open-xtreme-360.github.io/open-xtreme360/controllers/)
- **Assistentes de IA:** [um arquivo no computador](https://open-xtreme-360.github.io/open-xtreme360/assistants/) deixa que eles vejam seus jogos e abram um, se você permitir
- **Atualizações:** instala as próprias versões novas, só se forem assinadas pelo projeto, e nunca perde seus ajustes

## Instalar

1. **[Baixe a versão mais nova](https://github.com/Open-Xtreme-360/open-xtreme360/releases/latest)**, o arquivo `Xtreme360-….zip`, e extraia.
2. Copie a pasta `Xtreme360` inteira para a **raiz do HD**, com um pendrive em FAT32 ou por FTP:

   ```text
   Hdd1:\
   ├── Xtreme360\
   │   └── default.xex      o launcher, com os ajustes ao lado
   ├── Games\<nome>\        jogos em pasta, cada um com o default.xex
   ├── Content\0000000000000000\   GOD e XBLA
   ├── Apps\<nome>\         homebrews
   └── Roms\<sistema>\      jogos para os emuladores
   ```

3. Abra `Hdd1:\Xtreme360\default.xex` pelo gerenciador de arquivos que você já usa.

### Abrir junto com o console

O DashLaunch lê o `launch.ini`, na raiz do HD. Guarde uma cópia do original e mude estas duas linhas, como no console dos testes:

```ini
[Paths]
BUT_Y = Hdd:\Aurora\Aurora.xex
Default = Hdd:\Xtreme360\default.xex
```

Aqui é `Hdd:`, sem o 1. Segure **Y** ao ligar para abrir o launcher antigo, ou **RB** para o menu original do Xbox. Depois da primeira
atualização, o `BUT_Y` pode ser `Hdd:\Xtreme360\previous.xex`, a versão anterior. Mais no [guia completo](docs/instalar.md).

## Telas

### Jogos

| | | |
|---|---|---|
| ![Capas](docs/screens/pt-BR/games.png)<br>**Capas**: em três tamanhos | ![Lista](docs/screens/pt-BR/list.png)<br>**Lista** | ![Mosaico](docs/screens/pt-BR/mosaic.png)<br>**Mosaico** |
| ![Vitrine](docs/screens/pt-BR/showcase.png)<br>**Vitrine** | ![Por plataforma](docs/screens/pt-BR/games-platforms.png)<br>**Por plataforma** | ![Detalhes](docs/screens/pt-BR/details.png)<br>**Detalhes**: Y em qualquer jogo |
| ![Seu servidor](docs/screens/pt-BR/games-servers.png)<br>**Seu servidor**: escurecidos até chegarem | ![Jogar ou baixar](docs/screens/pt-BR/games-offer-there.png)<br>**Jogar ou baixar** | ![Downloads](docs/screens/pt-BR/transfers.png)<br>**Downloads**: RS, e continuam se a rede cair |
| ![Busca](docs/screens/pt-BR/games-search.png)<br>**Busca**: LS | ![Tudo](docs/screens/pt-BR/search-typed.png)<br>**Tudo**: jogos, apps, ajustes | ![Opções](docs/screens/pt-BR/panel.png)<br>**Opções**: START, em toda aba |

### Arquivos e plugins

| | | |
|---|---|---|
| ![Unidades](docs/screens/pt-BR/files.png)<br>**Unidades**: e o que ocupa espaço | ![Pastas](docs/screens/pt-BR/folders.png)<br>**Pastas**: lado a lado | ![Apps](docs/screens/pt-BR/apps.png)<br>**Apps** |
| ![Plugins](docs/screens/pt-BR/plugins.png)<br>**Plugins** | ![Como usar cada um](docs/screens/pt-BR/plugin-details.png)<br>**Como usar cada um** | ![Menu](docs/screens/pt-BR/menu.png)<br>**Menu**: BACK |

### Ajustes

| | | |
|---|---|---|
| ![Aparência](docs/screens/pt-BR/look.png)<br>**Aparência** | ![Sua cor](docs/screens/pt-BR/picker.png)<br>**Sua cor** | ![Teste do controle](docs/screens/pt-BR/pad-test.png)<br>**Teste do controle** |
| ![Mapeador de botões](docs/screens/pt-BR/pad-map.png)<br>**Mapeador de botões** | ![Geral](docs/screens/pt-BR/general.png)<br>**Geral** | ![Endereços das capas](docs/screens/pt-BR/covers-list.png)<br>**Endereços das capas**: em verde quando funcionam |
| ![Rede e FTP](docs/screens/pt-BR/network.png)<br>**Rede e FTP** | ![Sistema](docs/screens/pt-BR/system.png)<br>**Sistema** | ![Idioma](docs/screens/pt-BR/languages.png)<br>**Idioma** |

### No console

Fotos do console abaixo, com as cores escolhidas pelo dono.

| | | |
|---|---|---|
| ![Início](docs/screens/console/home.png)<br>**Início** | ![Plugins](docs/screens/console/plugins.png)<br>**Plugins** | ![Controles](docs/screens/console/controllers.png)<br>**Controles** |
| ![Aparência](docs/screens/console/look.png)<br>**Aparência** | ![Sistema](docs/screens/console/system.png)<br>**Sistema** | ![Idioma](docs/screens/console/language.png)<br>**Idioma** |

## Todos os ajustes

| Onde | O que dá para mudar |
|---|---|
| **Início**, START | Jogos ao lado: recentes, favoritos ou mais jogados |
| **Jogos**, START | Quais mostrar, formato, tamanho, ordem e sentido, favoritos primeiro, agrupar por plataforma, nomes |
| **Apps**, START | Blocos ou lista, e a ordem |
| **Arquivos**, START | Por unidade ou por pasta, ordem, partições do sistema |
| **Controles** | Testar cada botão; trocar os botões dos que o plugin comanda |
| **Aparência** | Destaque, cantos, sombra, transição e velocidade, fundo, ou qualquer cor sua |
| **Idioma** | English, Português (Brasil) |
| **Geral** | Procurar atualizações, atualizar sozinho, data e hora pela internet, fuso horário, endereços das capas, servidores de jogos |
| **Rede e FTP** | FTP e a senha dele, assistentes de IA. Os dois vêm desligados |
| **Sistema** | Temperaturas, memória e espaço; atualizações; verificação da memória interna |

## Testado em

| | |
|---|---|
| Console | Xbox 360 Corona, com 4 GB de memória interna |
| Modificação | RGH |
| Kernel | 2.0.17559.0 |
| Inicia com | DashLaunch 3, com o `launch.ini` acima |
| HD | 320 GB, interno, com o launcher em `Hdd1:\Xtreme360` |
| Imagem e rede | 1080p por HDMI, Wi-Fi |
| Controle | GameSir, no cabo, com o plugin de controles |

Funciona no seu? [Conte para nós](https://github.com/Open-Xtreme-360/open-xtreme360/issues) o modelo e o kernel, e o que deu errado, se não funcionou.

## Participar

- **Traduzir:** copie `lang/en.json` para o código do seu idioma, como `lang/es.json`, traduza os textos e abra um pull
  request.
- **Criar um plugin:** [docs/criar-plugins.md](docs/criar-plugins.md).
- **Compilar:** no Linux, com Git e Podman. A primeira vez demora, porque compila o compilador, e usa cerca de 7 GB.

  ```bash
  git clone --recurse-submodules https://github.com/Open-Xtreme-360/open-xtreme360.git
  cd open-xtreme360
  tools/test.sh     # testes, no PC
  tools/build.sh    # os .xex do console, em build-xbox/
  ```

Os commits são em inglês, no padrão [Conventional Commits](https://www.conventionalcommits.org). Nada do kit da Microsoft
(XDK) é usado ou aceito.

## Apoiar

O Xtreme360 é gratuito, e continua assim. Se ele te ajuda, você pode apoiar. No launcher, **Ajustes > Créditos e apoio** tem os
códigos para o celular.

- **Bitcoin:** `BC1QP8ZTY39CFJZ2S42H2WKZ5LS2JX3ARF4KT4VUFN`
- **Pix**, chave aleatória: `dfc107e6-b3ef-4144-b8f7-2bee7e774e0e`

## Licença

GPL-3.0, com [componentes de terceiros](THIRD_PARTY_NOTICES.md). Sem vínculo com a Microsoft; Xbox é marca dela.
