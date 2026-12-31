# Xtreme360

Launcher livre para Xbox 360 com RGH ou JTAG: simples, rápido e personalizável.

**Em desenvolvimento.** Ainda não há versão para usar no dia a dia.

## O que a v1 vai ter

- Jogos em pasta, GOD e XBLA, com capas
- Homebrews e emuladores
- Gerenciador de arquivos entre HD e USB
- Servidor FTP, desligado por padrão
- Temperaturas e espaço em disco
- Controles Xbox One/Series, GameSir e genéricos por USB, com detecção automática e mapeador
- Cores, cantos, sombra e fundo ajustáveis, em um arquivo de tema que dá para compartilhar
- Português e inglês, com novos idiomas por um arquivo simples
- Atualização pelo próprio launcher, com assinatura conferida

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
| `tools` | Scripts de compilação e teste |

## Licença

GPL-3.0. Os componentes de terceiros estão em [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Projeto independente, sem vínculo com a Microsoft. Xbox é marca registrada da Microsoft.

---

**English:** a free, open source launcher for RGH/JTAG Xbox 360 consoles, built with the open xsdk toolchain. Work in
progress; nothing here is ready for daily use yet.

**Translating:** copy `lang/en.json` to your language's code, such as `lang/es.json`, translate the text on the right,
keep `{0}` and `{1}`, and open a pull request. A test checks the file; missing texts show in English.
