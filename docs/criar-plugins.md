# Como criar um plug-in

[English](plugins.md)

Um plug-in é uma pasta com um `plugin.json` e um ou mais arquivos `.xex`. Ele pode ser:

- **um programa**, que aparece em Apps quando ligado, como um navegador;
- **um emulador**, com os jogos aparecendo na aba Jogos;
- **um residente**, que fica carregado durante os jogos, como um driver.

Comece pelo [open-xtreme360-emulators](https://github.com/Open-Xtreme-360/open-xtreme360-emulators), um exemplo completo.

## 1. Descreva

```json
{
	"id": "hello",
	"version": "0.1.0",
	"launcher": "0.0.3",
	"author": "Seu nome",
	"license": "MIT",
	"name": { "en": "Hello", "pt-BR": "Olá" },
	"note": { "en": "Says hello.", "pt-BR": "Diz olá." },
	"help": { "en": ["Turn it on.", "Open it in Apps."], "pt-BR": ["Ligue.", "Abra em Apps."] },
	"program": "hello.xex",
	"files": [{ "name": "hello.xex", "size": 1048576, "sha256": "…" }]
}
```

- `id`: letras minúsculas, números e `-`. É também o nome da pasta.
- `launcher`: o Xtreme360 mais antigo com que ele funciona.
- `help`: até 6 passos curtos, mostrados com Y na aba Plug-ins.
- `files`: todos os arquivos, menos o `plugin.json`, até 32 MB cada.
- Um programa pode abrir arquivos da aba Arquivos, com A: `"opens": ["txt", "log"]`. Precisa do Xtreme360 0.0.5.
- Um emulador tem `systems` no lugar de `program`:
  `"systems": [{ "name": "NES", "program": "nes.xex", "extensions": ["nes"] }]`

### Imagens

Ponha na pasta e em `files`. As duas são opcionais, e `.jpg` também serve:

| Arquivo | Formato | Tamanho | Onde aparece |
|---|---|---|---|
| `cover.png` | 3:4 | 384 x 512 | No ícone, em Plug-ins e em Apps. Aparece o meio dela, então deixe o logo ali |
| `background.png` | 16:9 | 1280 x 720 | Atrás do nome, nos detalhes (Y) |

Jogos e apps usam os mesmos nomes, ao lado do `default.xex`. Artes feitas para o Aurora funcionam como estão, numa pasta
`aurora-art` ao lado do app ou em `Xtreme360/covers`: `GC<title ID>.asset` é a capa e `BK<title ID>.asset`, o fundo.

## 2. Leia o que o launcher envia

Seu programa abre com estas linhas nos dados de abertura (`xsdk_launch_data`, no [xsdk](https://github.com/xenosworks/xsdk)):

```
xtreme360=1
back=\Device\Harddisk0\Partition1\Xtreme360\default.xex
language=pt-BR
accent=4CCB6C
rom=hdd:/Roms/NES/Jogo.nes
file=hdd:/Notes/list.txt
```

Ao terminar, abra o programa que está em `back`, para o usuário voltar ao launcher. `rom` é o jogo escolhido, só para
emuladores, e `file` o arquivo escolhido em Arquivos. Ignore os nomes que não conhecer.

Atualizar troca a pasta do plug-in, menos os arquivos que começam com `user-`: guarde neles os ajustes. Emuladores guardam
os saves numa pasta `saves` ao lado do jogo.

## 3. Se ele fica carregado

`"resident": "driver.xex"` é um [plugin do xsdk](https://github.com/xenosworks/xsdk) com isto na memória:

```c
struct {
	char magic[16];          // "xtreme360 plugin", aligned to 16 bytes
	uint32_t format;         // 1
	volatile uint32_t state; // 0 starting, 1 ready, 2 doesn't work on this console, 3 about to unload
	volatile uint32_t quit;  // the launcher's: put everything back and unload
	volatile uint32_t beats; // one more each second
	volatile uint32_t hold;  // the launcher's: a game is about to open, so start nothing now
	volatile uint32_t busy;  // in the middle of something a game has to wait for
};
```

O launcher carrega ao abrir, se o usuário o ligou, e retira ao desligar, atualizar ou remover. Se o console parar nos
primeiros 5 segundos, ele é desligado. O [open-xtreme360-controllers](https://github.com/Open-Xtreme-360/open-xtreme360-controllers) é um exemplo.

## 4. Teste

Envie a pasta por FTP para `Hdd1/Xtreme360/plugins/<id>/` e abra o launcher de novo. Todo plug-in vem
desligado: ligue na aba Plug-ins. Se ele não estiver lá, há algo errado no `plugin.json`.

## 5. Publique

Ponha cada arquivo, sem `.zip`, numa release do GitHub e [abra uma issue](https://github.com/Open-Xtreme-360/open-xtreme360/issues)
com o link. Nós olhamos o código, testamos e o incluímos no catálogo assinado, o único lugar de onde o launcher instala.

Ele precisa ter o código aberto, sem jogos, BIOS nem material do kit oficial de desenvolvimento (XDK).
