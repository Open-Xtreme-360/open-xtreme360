# Instalar o Xtreme360

[English](install.md)

**Esta é uma versão beta.** Ela foi testada em um só console: Xbox 360 Corona 4 GB com RGH, kernel 17559. Pode
ter erros. Guarde o launcher que você usa hoje até ter certeza de que gostou deste.

## O que você precisa

- Um Xbox 360 **já desbloqueado** com RGH ou JTAG e com o DashLaunch. Em um console original o Xtreme360 não abre.
- Um HD, ou espaço na memória interna. Se a interna apresentar defeito, use o HD.
- Um controle de Xbox 360. Esta versão ainda não tem suporte próprio a outros controles.
- Um pendrive formatado em **FAT32**, ou o console e o computador na mesma rede.

## 1. Baixe

1. Abra a [página de versões](https://github.com/msntsroot/xtreme360/releases) e baixe o `.zip` da versão mais nova.
2. Extraia o arquivo. Aparece uma pasta chamada `Xtreme360`, com o `default.xex` dentro.

No fim, o console deve ficar assim:

```
Hdd1:\
├── Xtreme360\default.xex   o launcher
├── Games\                  jogos em pasta, uma pasta para cada
├── Apps\                   programas
└── Emulators\              emuladores
```

## 2. Copie para o console

Escolha um dos dois jeitos.

### Com um pendrive

1. No computador, copie a pasta `Xtreme360` para a raiz do pendrive.
2. Ligue o pendrive no Xbox.
3. Abra o gerenciador de arquivos que você já usa no console. **No Aurora**, aperte BACK e escolha **File Manager**.
4. Em um dos lados abra o pendrive, `Usb0:`. No outro, abra o HD, `Hdd1:`. No Aurora, LB e RB trocam de lado.
5. Copie a pasta `Xtreme360` inteira do pendrive para a raiz do HD.

Se o gerenciador não aceitar copiar para a raiz do HD, use o jeito abaixo.

### Pela rede, com o Aurora

1. Com o Aurora aberto, veja o endereço IP do console nas configurações dele.
2. No computador, abra um programa de FTP, como o [FileZilla](https://filezilla-project.org), e conecte nesse endereço,
   porta 21. No Aurora, o usuário e a senha de fábrica são `xboxftp`.
3. Entre em `Hdd1` e envie a pasta `Xtreme360` para lá.

## 3. Abra

No gerenciador de arquivos, entre em `Hdd1:\Xtreme360` e abra o `default.xex`.

Para ele aparecer na lista do Aurora, acrescente `Hdd1:\Xtreme360` às pastas de busca nas configurações do Aurora.

Pronto: dá para usar assim, sem mudar mais nada. O próximo passo é opcional.

## 4. Abrir sozinho ao ligar (opcional)

Quem decide o que abre ao ligar é o DashLaunch, por um arquivo chamado `launch.ini`, normalmente na raiz do HD.

1. Copie o `launch.ini` do console para o computador e **guarde uma cópia dele sem mudar nada**.
2. Abra o arquivo no Bloco de Notas e, na parte `[Paths]`, anote o que está em `Default`. É o seu launcher de hoje.
3. Mude as duas linhas abaixo. Em `BUT_Y`, coloque o caminho que você anotou:

   ```ini
   BUT_Y = Hdd:\Aurora\Aurora.xex
   Default = Hdd:\Xtreme360\default.xex
   ```

   Aqui o HD se chama `Hdd:`, sem o número 1. Se instalou na memória interna, o nome depende do console:
   `FlashMu:`, `IntMu:` ou `MmcMu:`.
4. Devolva o arquivo ao mesmo lugar e reinicie o console.

A partir daí o console liga no Xtreme360. **Segurar Y ao ligar** abre o launcher antigo, e **segurar RB** abre o menu
original do Xbox. Se algo der errado, use um dos dois e devolva o `launch.ini` que você guardou.

## Jogos

O launcher procura sozinho, no HD e no pendrive:

- Jogos em pasta: `Games\Nome do jogo\default.xex`
- Jogos GOD e XBLA: `Content\0000000000000000`
- Programas: `Apps`, `Emulators`, `Homebrew` e `Tools`

Para copiar jogos, use a tela **Arquivos** com um pendrive. Pela rede, ligue o FTP em **Ajustes > Rede e FTP**: ele vem
desligado, e a tela mostra o endereço, o usuário e a senha, criada só para o seu console.

## Capas

O launcher baixa a capa de cada jogo uma vez e guarda em `Xtreme360\covers`. Ela vem do
[XboxUnity](https://xboxunity.net), e o que sai do console é só o código do jogo.

O fundo largo do último jogo vem de `download.xbox.com`, que o DashLaunch costuma bloquear. Se ele não aparecer, a opção
responsável é `livestrong = true`, no `launch.ini`. Com `livestrong = false`, os endereços da Microsoft que não são da
Xbox Live ficam liberados. Deixe `liveblock = true`, que é o que bloqueia a Xbox Live.

Também dá para escolher a imagem: coloque um `.jpg` ou `.png` na raiz do pendrive e use **Detalhes > Trocar capa**.

## Atualizar

A partir da 0.0.2, o launcher procura uma versão nova no GitHub cada vez que abre, e avisa. Para instalar, entre em
**Ajustes > Sistema** e aperte A. Ele só aceita arquivos assinados pelo projeto, e guarda a versão anterior em
`Xtreme360\previous.xex`. Para não procurar sozinho, aperte START em Ajustes.

**Da 0.0.1 para a próxima, a troca é manual:** substitua o `Xtreme360\default.xex` pelo da versão nova. Suas configurações,
seu tema e suas capas continuam na pasta.

## Remover

1. Se mudou o `launch.ini`, devolva o original **primeiro**.
2. Apague a pasta `Xtreme360`. Seus jogos ficam fora dela e não são afetados.

## Se algo der errado

| O que acontece | O que fazer |
|---|---|
| Não abre | Confira se a pasta foi copiada inteira e se o console é RGH ou JTAG |
| O console liga e volta para outro lugar | Confira o caminho em `Default`, com `Hdd:` e sem o número 1 |
| "Formato não aceito" em um pendrive | Formate em FAT32 no computador. Isso apaga o que está nele |
| A atualização pede para acertar a data | Acerte a data e a hora nas configurações do Xbox |
| Nenhum jogo aparece | Confira se cada jogo está em uma pasta dentro de `Games` |
| Imagem pequena ou borrada | Nas configurações do Xbox, escolha 1080p ou 720p; em 1080i a imagem perde qualidade |
| Aviso de memória com defeito em Ajustes > Sistema | Salve os jogos no HD, e não na memória interna |

Para avisar de um erro, abra uma [issue](https://github.com/msntsroot/xtreme360/issues) dizendo o modelo do console e o que
aconteceu. O arquivo `Xtreme360\default.log` ajuda, mas leia antes de enviar: ele tem o nome do seu perfil e o endereço
do console na rede.
