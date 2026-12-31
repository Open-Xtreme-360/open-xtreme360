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

## Pastas

| Pasta | O que tem |
|---|---|
| `src/core` | Leitura de jogos, biblioteca e temas; compila e é testado no PC |
| `src/probe` | App que confere no console o que o launcher precisa |
| `plugin` | Plugin que continua ativo durante os jogos |
| `tests` | Testes do `core` |
| `tools` | Scripts de compilação e teste |

## Licença

GPL-3.0. Os componentes de terceiros estão em [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Projeto independente, sem vínculo com a Microsoft. Xbox é marca registrada da Microsoft.

---

**English:** a free, open source launcher for RGH/JTAG Xbox 360 consoles, built with the open xsdk toolchain. Work in
progress; nothing here is ready for daily use yet.
