# Instalar o Xtreme360

[English](install.md)

| Você precisa de | |
|---|---|
| Console | Xbox 360 **com RGH ou JTAG**, e DashLaunch |
| Pendrive | Em **FAT32** |
| Gerenciador de arquivos | O do launcher que você usa hoje. Guarde-o até ter certeza: esta é uma versão beta |

## 1. Copie

1. **[Baixe a versão mais nova](https://github.com/Open-Xtreme-360/open-xtreme360/releases/latest)**, o arquivo `Xtreme360-….zip`, e extraia.
2. Copie a pasta `Xtreme360` para o pendrive e ligue-o no console.
3. No gerenciador de arquivos (no Aurora: BACK > **File Manager**), copie essa pasta de `Usb0:` para a raiz de `Hdd1:`.

```text
Hdd1:\
├── Xtreme360\                   o launcher
├── Games\<nome>\                jogos em pasta, cada um com o default.xex
├── Content\0000000000000000\    GOD e XBLA
├── Apps\<nome>\                 homebrews
└── Roms\<sistema>\              jogos para os emuladores
```

## 2. Abra

Abra `Hdd1:\Xtreme360\default.xex`. Pronto, já dá para usar.

Ele encontra o que está nessas pastas, no HD e em pendrives. Para copiar pela rede, ligue o FTP em **Ajustes > Rede e FTP**. Para
usar os jogos do computador, veja [seu próprio servidor](https://github.com/Open-Xtreme-360/open-xtreme360-server/blob/main/docs/instalar.md).

## 3. Abrir sozinho ao ligar (opcional)

1. Copie o `launch.ini` da raiz do HD para o computador e **guarde uma cópia sem mudar nada**.
2. Em `[Paths]`, passe o que está em `Default` para `BUT_Y` e ponha o Xtreme360 no lugar:

   ```ini
   BUT_Y = Hdd:\Aurora\Aurora.xex
   Default = Hdd:\Xtreme360\default.xex
   ```

3. Devolva o arquivo e reinicie.

| Segurando ao ligar | Abre |
|---|---|
| Nada | Xtreme360 |
| **Y** | O launcher antigo |
| **RB** | O menu original do Xbox |

Sem outro launcher, e depois da primeira atualização, o `BUT_Y` pode ser `Hdd:\Xtreme360\previous.xex`: a versão anterior.

## Seus saves, no computador

Com [seu próprio servidor](https://github.com/Open-Xtreme-360/open-xtreme360-server/blob/main/docs/instalar.md) e `saves = on` nele, ligue **Ajustes > Rede e FTP > Backup de
saves**. Ele guarda os três últimos de cada jogo, e **Restaurar save**, nos detalhes do jogo, traz um de volta para o mesmo console e perfil.

## Atualizar e remover

- **Atualizar:** o launcher avisa quando há versão nova. Aperte A em **Ajustes > Sistema**.
- **Seus ajustes ficam** de uma versão para outra. Se um arquivo seu estragar, o launcher o recupera sozinho de uma cópia ou dos
  últimos três backups em `Xtreme360\backup`. Para começar do zero, apague essa pasta e os arquivos `.json` e `.copy`.
- **Remover:** devolva primeiro o seu `launch.ini` e depois apague a pasta `Xtreme360`. Seus jogos ficam fora dela.

## Se algo der errado

| O que acontece | O que fazer |
|---|---|
| O console liga em outro lugar | Confira o caminho em `Default`: é `Hdd:`, sem o 1 |
| "Formato não aceito" em um pendrive | Formate em FAT32 no computador. Isso apaga o que está nele |
| Atualizações não baixam | Em Ajustes, Geral, ligue a data e hora pela internet |
| Os jogos estão sem capa | Ponha um endereço em Ajustes, Geral, ou aperte Y no jogo para escolher uma imagem |
| Um jogo não aparece | Ele precisa estar em uma pasta própria dentro de `Games` |
| O HD ficou sem espaço | Aperte Y no jogo e escolha **Mover para…**, com um pendrive conectado |
| Imagem pequena ou borrada | Escolha 1080p ou 720p nas configurações do Xbox, e não 1080i |

Outro problema: [abra uma issue](https://github.com/Open-Xtreme-360/open-xtreme360/issues) com o modelo do console.
