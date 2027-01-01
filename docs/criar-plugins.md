# Como criar um plug-in

[English](plugins.md)

Um plug-in é uma pasta com um `plugin.json` e um ou mais arquivos `.xex`. Ele pode ser:

- **um programa**, aberto pela aba Plug-ins, como um navegador;
- **um emulador**, com os jogos aparecendo na aba Jogos.

Comece pelo [xtreme360-emulators](https://github.com/msntsroot/xtreme360-emulators), um exemplo completo.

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
	"program": "hello.xex",
	"files": [{ "name": "hello.xex", "size": 1048576, "sha256": "…" }]
}
```

- `id`: letras minúsculas, números e `-`. É também o nome da pasta.
- `launcher`: o Xtreme360 mais antigo com que ele funciona.
- `files`: todos os arquivos, menos o `plugin.json`, até 32 MB cada.
- Um emulador tem `systems` no lugar de `program`:
  `"systems": [{ "name": "NES", "program": "nes.xex", "extensions": ["nes"] }]`

## 2. Leia o que o launcher envia

Seu programa abre com estas linhas nos dados de abertura (`xsdk_launch_data`, no [xsdk](https://github.com/xenosworks/xsdk)):

```
xtreme360=1
back=\Device\Harddisk0\Partition1\Xtreme360\default.xex
language=pt-BR
accent=4CCB6C
rom=hdd:/Roms/NES/Jogo.nes
```

Ao terminar, abra o programa que está em `back`, para o usuário voltar ao launcher. `rom` é o jogo escolhido, só para
emuladores. Ignore os nomes que não conhecer.

Atualizar troca a pasta do plug-in, menos os arquivos que começam com `user-`: guarde neles os ajustes. Emuladores guardam
os saves numa pasta `saves` ao lado do jogo.

## 3. Teste

Envie a pasta por FTP para `Hdd1/Xtreme360/plugins/<id>/` e abra o launcher de novo. Se ele não estiver na aba Plug-ins,
há algo errado no `plugin.json`.

## 4. Publique

Ponha cada arquivo, sem `.zip`, numa release do GitHub e [abra uma issue](https://github.com/msntsroot/xtreme360/issues)
com o link. Nós olhamos o código, testamos e o incluímos no catálogo assinado, o único lugar de onde o launcher instala.

Ele precisa ter o código aberto, sem jogos, BIOS nem material do kit da Microsoft (XDK).
