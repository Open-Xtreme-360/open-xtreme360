# Xtreme360

[English](README.md) · [Site](https://open-xtreme-360.github.io/open-xtreme360/)

Launcher livre e de código aberto para Xbox 360 com RGH ou JTAG.

![Tela de início do Xtreme360](docs/screens/pt-BR/home.png)

**Em beta**, testado em um só console. **[Baixe](https://github.com/Open-Xtreme-360/open-xtreme360/releases)** e siga o
**[guia de instalação](docs/instalar.md)**: leva poucos minutos.

## O que ele faz

- Abre jogos em pasta, GOD e XBLA, e homebrews, com capas de [um endereço seu](https://open-xtreme-360.github.io/open-xtreme360/server/)
- Copia, move e apaga arquivos entre HD e pendrive, e por FTP
- Atualiza a si mesmo e instala plug-ins: [emuladores](https://open-xtreme-360.github.io/open-xtreme360/emulators/), [navegador](https://open-xtreme-360.github.io/open-xtreme360/browser/) e
  [mais controles](https://open-xtreme-360.github.io/open-xtreme360/controllers/)
- Instala jogos de [um servidor seu](https://open-xtreme-360.github.io/open-xtreme360/server/), mesmo se a rede cair
- Deixa um [assistente de IA](https://open-xtreme-360.github.io/open-xtreme360/assistants/) ver seus jogos e abrir um, se você permitir
- Fica com as suas cores, em Full HD de verdade a 60 quadros por segundo

| | |
|---|---|
| ![Jogos](docs/screens/pt-BR/games.png)<br>Jogos | ![Detalhes do jogo](docs/screens/pt-BR/details.png)<br>Detalhes |
| ![Arquivos](docs/screens/pt-BR/files.png)<br>Arquivos | ![Aparência](docs/screens/pt-BR/look.png)<br>Aparência |

## Participar

- **Avisar de um erro:** [abra uma issue](https://github.com/Open-Xtreme-360/open-xtreme360/issues).
- **Traduzir:** copie `lang/en.json` para o código do seu idioma, como `lang/es.json`, traduza os textos e abra um pull
  request.
- **Criar um plug-in:** [docs/criar-plugins.md](docs/criar-plugins.md).
- **Compilar:** no Linux, com Git e Podman. A primeira vez demora, porque compila o compilador, e usa cerca de 7 GB.

  ```bash
  git clone --recurse-submodules https://github.com/Open-Xtreme-360/open-xtreme360.git
  cd open-xtreme360
  tools/test.sh     # testes, no PC
  tools/build.sh    # os .xex do console, em build-xbox/
  ```

Os commits são em inglês, no padrão [Conventional Commits](https://www.conventionalcommits.org). Nada do kit da Microsoft
(XDK) é usado ou aceito.

## Licença

GPL-3.0, com [componentes de terceiros](THIRD_PARTY_NOTICES.md). Sem vínculo com a Microsoft; Xbox é marca dela.
