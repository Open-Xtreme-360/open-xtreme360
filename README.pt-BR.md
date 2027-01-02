# Xtreme360

[English](README.md) · [Site](https://open-xtreme-360.github.io/open-xtreme360/) · [Baixar](https://github.com/Open-Xtreme-360/open-xtreme360/releases/latest) · [Guia de instalação](docs/instalar.md)

O launcher de código aberto para Xbox 360 com RGH ou JTAG. Jogos, emuladores e arquivos, em Full HD a 60 quadros por segundo.

![Tela de início do Xtreme360](docs/screens/pt-BR/home.png)

> **Em beta**, e testado em [um só console](#testado-em). Guarde o launcher que você usa hoje até ter certeza.

## O que ele faz

- **Jogos:** em pasta, GOD e XBLA, encontrados sozinhos, com tempo de jogo, favoritos e capas de [um endereço seu](https://open-xtreme-360.github.io/open-xtreme360/server/#covers)
- **Seu próprio servidor:** os jogos do computador aparecem entre os outros, para [baixar ou jogar pela rede](https://open-xtreme-360.github.io/open-xtreme360/server/) (experimental, e desligado até você ligar no servidor). Só para preservar mídias suas: não é serviço online nem loja
- **Saves protegidos:** uma cópia dos saves de cada jogo vai para o seu servidor, de todos os discos, e um botão traz de volta qualquer um dos três últimos
- **Jogos livres:** feitos por fãs e compartilhados com licença aberta, cada um com autor, licença e página. Eles vêm do endereço do próprio autor
- **Arquivos:** copia, move e apaga entre HD e pendrives, e por FTP. **Mover para…** leva um jogo para outro disco, sem perder nada se parar no meio
- **Para todo mundo:** modo criança com PIN e só os jogos que você escolher, texto maior, alto contraste, menos movimento e cores para daltônicos
- **Cuida do console:** controle da ventoinha, temperaturas e um aviso antes de o HD falhar
- **Plugins**, todos desligados até você querer: [emuladores](https://open-xtreme-360.github.io/open-xtreme360/emulators/), [navegador](https://open-xtreme-360.github.io/open-xtreme360/browser/), [bloco de notas](https://open-xtreme-360.github.io/open-xtreme360/notepad/) para ler textos e logs e [mais controles](https://open-xtreme-360.github.io/open-xtreme360/controllers/)
- **Assistentes de IA:** [um arquivo no computador](https://open-xtreme-360.github.io/open-xtreme360/assistants/) deixa que eles vejam seus jogos, abram um e mudem os ajustes e o tema, se você permitir
- **Atualizações:** instala as próprias versões novas, só se forem assinadas pelo projeto, e nunca perde seus ajustes

### Guardar seus saves

1. Ponha o [servidor](https://github.com/Open-Xtreme-360/open-xtreme360-server) mais novo no computador, com `saves = on`.
2. No console, ligue **Ajustes > Rede e FTP > Backup de saves**.

Eles são copiados cada vez que o launcher abre, antes de qualquer download. Para trazer um de volta: **Y** no jogo e **Restaurar
save**. Eles só voltam para o mesmo console e perfil, então guarde também uma cópia do seu perfil.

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

Fotos de um console de verdade, com jogos livres. O que é de terceiros, ou privado, está borrado.

### Jogos

| | | |
|---|---|---|
| ![Capas](docs/screens/pt-BR/games.png)<br>**Capas**: em três tamanhos | ![Lista](docs/screens/pt-BR/list.png)<br>**Lista** | ![Mosaico](docs/screens/pt-BR/mosaic.png)<br>**Mosaico** |
| ![Vitrine](docs/screens/pt-BR/showcase.png)<br>**Vitrine** | ![Por plataforma](docs/screens/pt-BR/games-platforms.png)<br>**Por plataforma** | ![Detalhes](docs/screens/pt-BR/details.png)<br>**Detalhes**: Y em qualquer jogo |
| ![Jogar ou baixar](docs/screens/pt-BR/games-offer-there.png)<br>**Jogar ou baixar** | ![Busca](docs/screens/pt-BR/games-search.png)<br>**Busca**: LS | ![Tudo](docs/screens/pt-BR/search-typed.png)<br>**Tudo**: jogos, apps, ajustes |
| ![Restaurar um save](docs/screens/pt-BR/saves.png)<br>**Restaurar um save** | ![Jogos livres](docs/screens/pt-BR/free-games.png)<br>**Jogos livres**: em Plug-ins | ![Mover para outro disco](docs/screens/pt-BR/move.png)<br>**Mover para…** |

### Arquivos e plugins

| | | |
|---|---|---|
| ![Unidades](docs/screens/pt-BR/files.png)<br>**Unidades**: e o que ocupa espaço | ![Pastas](docs/screens/pt-BR/folders.png)<br>**Pastas**: lado a lado | ![Apps](docs/screens/pt-BR/apps.png)<br>**Apps** |
| ![Plugins](docs/screens/pt-BR/plugins.png)<br>**Plugins** | ![Como usar cada um](docs/screens/pt-BR/plugin-details.png)<br>**Como usar cada um** | ![Menu](docs/screens/pt-BR/menu.png)<br>**Menu**: BACK |

### Ajustes

| | | |
|---|---|---|
| ![Aparência](docs/screens/pt-BR/look.png)<br>**Aparência** | ![Sua cor](docs/screens/pt-BR/picker.png)<br>**Sua cor** | ![Teste do controle](docs/screens/pt-BR/pad-test.png)<br>**Teste do controle** |
| ![Geral](docs/screens/pt-BR/general.png)<br>**Geral** | ![Endereços das capas](docs/screens/pt-BR/covers-list.png)<br>**Endereços das capas**: em verde quando funcionam | ![Rede e FTP](docs/screens/pt-BR/network.png)<br>**Rede e FTP** |
| ![Sistema](docs/screens/pt-BR/system.png)<br>**Sistema** | ![Idioma](docs/screens/pt-BR/languages.png)<br>**Idioma** | ![Opções](docs/screens/pt-BR/panel.png)<br>**Opções**: START, em toda aba |
| ![Modo criança](docs/screens/pt-BR/kids.png)<br>**Modo criança** | ![Acessibilidade](docs/screens/pt-BR/access.png)<br>**Acessibilidade** | |

## Todos os ajustes

| Onde | O que dá para mudar |
|---|---|
| **Início**, START | Jogos ao lado: recentes, favoritos ou mais jogados |
| **Jogos**, START | Quais mostrar, formato, tamanho, ordem e sentido, favoritos primeiro, agrupar por plataforma, nomes |
| **Apps**, START | Blocos ou lista, e a ordem |
| **Arquivos**, START | Por unidade ou por pasta, ordem, partições do sistema |
| **Controles** | Testar cada botão; trocar os botões dos que o plugin comanda |
| **Aparência** | Destaque, cantos, sombra, transição e velocidade, fundo, ou qualquer cor sua |
| **Acessibilidade** | Texto maior, alto contraste, menos movimento, cores para daltônicos |
| **Idioma** | English, Português (Brasil), Español |
| **Geral** | Procurar atualizações, atualizar sozinho, data e hora pela internet, ocultar dados pessoais para gravar a tela, fuso horário, sons de navegação, ventoinha, endereços das capas, servidores de jogos |
| **Modo criança** | Ligar, o PIN e quais jogos ele mostra |
| **Rede e FTP** | FTP e a senha dele, assistentes de IA, backup de saves. Tudo vem desligado |
| **Sistema** | Temperaturas, memória e espaço; saúde do HD; atualizações; verificação da memória interna |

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

## Algo deu errado?

[Abra uma issue](https://github.com/Open-Xtreme-360/open-xtreme360/issues/new/choose), em português ou inglês, com:

1. **O que você estava fazendo** quando aconteceu, e se acontece de novo. Uma foto da TV ajuda.
2. **Seu console e a versão do launcher**, como aparecem em Ajustes, Sistema.
3. **O registro de eventos.** Conecte um pendrive, abra Ajustes, Sistema, e aperte **Y**. Anexe o arquivo
   `xtreme360-events.txt`. Por FTP, ele é `Hdd1/Xtreme360/events.txt`.

Se o console travar, desligue e ligue, e só depois salve o registro: o que veio antes continua nele. Ele conta o que o
launcher fez nos últimos dois dias, com os nomes dos jogos, mas sem endereços, senhas nem nomes de perfil.

## Participar

- **Traduzir:** copie `lang/en.json` para o código do seu idioma, como `lang/fr.json`, traduza os textos e abra um pull
  request.
- **Sugerir um jogo livre:** um que o autor deixe todos compartilharem. Ponha em `plugins/games.json`, com a licença e a página do
  autor.
- **Criar um plugin:** [docs/criar-plugins.md](docs/criar-plugins.md).
- **Criar um tema:** [docs/temas.md](docs/temas.md).
- **Compilar:** no Linux, com Git e Podman. A primeira vez demora, porque compila o compilador, e usa cerca de 7 GB.

  ```bash
  git clone --recurse-submodules https://github.com/Open-Xtreme-360/open-xtreme360.git
  cd open-xtreme360
  tools/test.sh     # testes, no PC
  tools/build.sh    # os .xex do console, em build-xbox/
  ```

Os commits são em inglês, no padrão [Conventional Commits](https://www.conventionalcommits.org). Nada do kit oficial de
desenvolvimento (XDK) é usado ou aceito.

## Apoiar

O Xtreme360 é gratuito, e continua assim. Se ele te ajuda, você pode apoiar. No launcher, **Ajustes > Sobre** tem os
códigos para o celular.

- **Bitcoin:** `BC1QP8ZTY39CFJZ2S42H2WKZ5LS2JX3ARF4KT4VUFN`
- **Pix**, chave aleatória: `dfc107e6-b3ef-4144-b8f7-2bee7e774e0e`
- **PayPal**, em um celular com o app dele: [enviar](https://www.paypal.com/qrcodes/p2pqrc/KK7WMZJYRRJLG)

## Com admiração

O Xtreme360 nasceu da admiração pelo Xbox 360, pela marca e pelo legado que ele deixou nos jogos. É um prazer trabalhar,
mesmo que indiretamente, com uma plataforma que marcou uma geração, e ajudar os consoles que ainda existem a continuar vivos.

## Licença

GPL-3.0, com [componentes de terceiros](THIRD_PARTY_NOTICES.md). Projeto independente, sem vínculo com a fabricante do console. As marcas são dos seus donos.
[Termos e privacidade](docs/termos.md): sem garantia, sem jogos, e nada é coletado sobre você.
