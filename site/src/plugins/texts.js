// Every text on the pages of the plug-ins, and of what goes with the launcher.
export const COMMON = {
  en: {
    use: 'How to use it',
    launcher: 'Get Xtreme360',
    license: 'Free software.',
    disclaimer: 'An independent project, not affiliated with Microsoft. Xbox is a registered trademark of Microsoft.',
  },
  'pt-BR': {
    use: 'Como usar',
    launcher: 'Baixar o Xtreme360',
    license: 'Software livre.',
    disclaimer: 'Projeto independente, sem vínculo com a Microsoft. Xbox é marca registrada da Microsoft.',
  },
}

export const PLUGINS = {
  emulators: {
    repo: 'emulators',
    en: {
      name: 'Emulators',
      title: 'Emulators for Xtreme360',
      headline: 'Your older games, in the same place',
      intro: 'Six systems in one plug-in. Your games show in the Games tab with all the others, and open in Full HD.',
      screenAlt: 'A Mega Drive game with the menu of the emulator open at the side',
      credit: 'Miniplanets, by Sik, on a real console.',
      steps: [
        { name: 'Turn it on', text: 'In the Plug-ins tab, install Emulators and turn it on.' },
        { name: 'Copy your games', text: 'Put copies of your own games in Roms, in a folder for each system, such as Roms/SNES.' },
        { name: 'Play', text: 'Press both sticks in for the menu: save, load and leave. Hold RT to speed up.' },
      ],
      facts: [['NES', '.nes .unf'], ['SNES', '.sfc .smc'], ['Mega Drive', '.md .gen'], ['PS1', '.cue .chd .pbp .m3u'], ['Game Boy, Color', '.gb .gbc'], ['GBA', '.gba']],
      limits: "It comes with no games, and we don't help to find them. The cores are all open source.",
    },
    'pt-BR': {
      name: 'Emuladores',
      title: 'Emuladores para o Xtreme360',
      headline: 'Seus jogos antigos, no mesmo lugar',
      intro: 'Seis sistemas em um plug-in. Seus jogos aparecem na aba Jogos com todos os outros, e abrem em Full HD.',
      screenAlt: 'Um jogo de Mega Drive com o menu do emulador aberto ao lado',
      credit: 'Miniplanets, de Sik, em um console de verdade.',
      steps: [
        { name: 'Ligue', text: 'Na aba Plug-ins, instale Emuladores e ligue.' },
        { name: 'Copie seus jogos', text: 'Ponha cópias dos seus próprios jogos em Roms, uma pasta por sistema, como Roms/SNES.' },
        { name: 'Jogue', text: 'Aperte os dois analógicos para o menu: salvar, carregar e sair. Segure RT para acelerar.' },
      ],
      facts: [['NES', '.nes .unf'], ['SNES', '.sfc .smc'], ['Mega Drive', '.md .gen'], ['PS1', '.cue .chd .pbp .m3u'], ['Game Boy, Color', '.gb .gbc'], ['GBA', '.gba']],
      limits: 'Não vem com jogos, e não ajudamos a encontrar. Os núcleos são todos de código aberto.',
    },
  },
  browser: {
    repo: 'browser',
    en: {
      name: 'Browser',
      title: 'A browser for Xtreme360',
      headline: 'The simple web, on your TV',
      intro: 'For reading, news and searches, with the cursor on the left stick.',
      screenAlt: "The browser's home page: an address or search, and favorites",
      steps: [
        { name: 'Turn it on', text: 'In the Plug-ins tab, install Browser and turn it on. Then open it in Apps.' },
        { name: 'Go somewhere', text: 'X writes an address or a search. Y keeps the page among your favorites.' },
        { name: 'Come back', text: 'BACK returns to Xtreme360.' },
      ],
      facts: [['LS', 'Cursor'], ['RS', 'Scroll'], ['A', 'Click'], ['B, RB', 'Back, forward'], ['LT, RT', 'Zoom']],
      limits: "It has no JavaScript and no video, so many sites won't work. Don't use it for your bank. Cookies are forgotten when it closes.",
    },
    'pt-BR': {
      name: 'Navegador',
      title: 'Um navegador para o Xtreme360',
      headline: 'A web simples, na sua TV',
      intro: 'Para leitura, notícias e pesquisas, com o cursor no analógico esquerdo.',
      screenAlt: 'A página inicial do navegador: endereço ou pesquisa, e favoritos',
      steps: [
        { name: 'Ligue', text: 'Na aba Plug-ins, instale Navegador e ligue. Depois, abra em Apps.' },
        { name: 'Vá a algum lugar', text: 'X escreve um endereço ou uma pesquisa. Y guarda a página nos favoritos.' },
        { name: 'Volte', text: 'BACK volta ao Xtreme360.' },
      ],
      facts: [['LS', 'Cursor'], ['RS', 'Rolar'], ['A', 'Clicar'], ['B, RB', 'Voltar, avançar'], ['LT, RT', 'Zoom']],
      limits: 'Não tem JavaScript nem vídeo, então muitos sites não funcionam. Não use para o seu banco. Os cookies são esquecidos ao fechar.',
    },
  },
  controllers: {
    repo: 'controllers',
    en: {
      name: 'Controllers',
      title: 'More controllers for Xtreme360',
      headline: 'Play with the controller you have',
      intro: 'PlayStation, Switch Pro, Xbox One, GameSir and generic USB controllers, on a cable, in the launcher and in games.',
      screenAlt: 'The launcher asks for button A, lit on a drawing of the controller',
      steps: [
        { name: 'Turn it on', text: 'With a controller that already works, install Controllers in the Plug-ins tab and turn it on.' },
        { name: 'Plug in the other one', text: 'On a cable. Known models should work at once.' },
        { name: 'Change the buttons', text: 'In Settings, Controllers, Y asks for each button, or changes one alone.' },
      ],
      facts: [['Xbox One, Series', 'with rumble'], ['PlayStation 4, 5', 'with rumble'], ['PlayStation 3, Switch Pro', 'buttons only'], ['Generic USB', '700 known models'], ['GameSir and others', 'in Xbox 360 mode']],
      limits: 'In development: so far, only a GameSir was tested on a console. Bluetooth can\'t work, as the console has none.',
    },
    'pt-BR': {
      name: 'Controles',
      title: 'Mais controles para o Xtreme360',
      headline: 'Jogue com o controle que você tem',
      intro: 'Controles de PlayStation, Switch Pro, Xbox One, GameSir e USB genéricos, no cabo, no launcher e nos jogos.',
      screenAlt: 'O launcher pede o botão A, aceso em um desenho do controle',
      steps: [
        { name: 'Ligue', text: 'Com um controle que já funcione, instale Controles na aba Plug-ins e ligue.' },
        { name: 'Conecte o outro', text: 'No cabo. Os modelos conhecidos devem funcionar na hora.' },
        { name: 'Mude os botões', text: 'Em Ajustes, Controles, Y pede cada botão, ou troca um só.' },
      ],
      facts: [['Xbox One, Series', 'com vibração'], ['PlayStation 4, 5', 'com vibração'], ['PlayStation 3, Switch Pro', 'só botões'], ['USB genéricos', '700 modelos conhecidos'], ['GameSir e outros', 'no modo Xbox 360']],
      limits: 'Em desenvolvimento: até agora, só um GameSir foi testado em um console. Bluetooth não tem como funcionar, porque o console não tem.',
    },
  },
  assistants: {
    repo: 'mcp',
    en: {
      name: 'AI assistants',
      title: 'AI assistants for Xtreme360',
      headline: 'Ask for a game, and it opens',
      intro: 'A small MCP server for your computer. With it, an assistant such as Claude sees your games, the temperatures and the screen.',
      screenAlt: 'Settings, Network and FTP, with AI assistants allowed',
      steps: [
        { name: 'Allow it', text: 'On the console, in Settings, Network and FTP, turn on FTP and then AI assistants.' },
        { name: 'Add it to your assistant', text: 'Save one Python file on your computer, and give it the address and password the console shows.' },
        { name: 'Ask', text: '"What did I play the most?" "Open uCity."' },
      ],
      facts: [['list_games', 'what you have'], ['console_status', 'temperatures, memory'], ['screenshot', 'what the TV shows'], ['open_game', 'opens one']],
      limits: 'Off until you turn it on. It works while the launcher is open, not during a game, and only on your own network.',
    },
    'pt-BR': {
      name: 'Assistentes de IA',
      title: 'Assistentes de IA para o Xtreme360',
      headline: 'Peça um jogo, e ele abre',
      intro: 'Um servidor MCP pequeno para o seu computador. Com ele, um assistente como o Claude vê seus jogos, as temperaturas e a tela.',
      screenAlt: 'Ajustes, Rede e FTP, com os assistentes de IA permitidos',
      steps: [
        { name: 'Permita', text: 'No console, em Ajustes, Rede e FTP, ligue o FTP e depois Assistentes de IA.' },
        { name: 'Adicione ao seu assistente', text: 'Salve um arquivo Python no computador, e dê a ele o endereço e a senha que o console mostra.' },
        { name: 'Peça', text: '"O que eu mais joguei?" "Abre o uCity."' },
      ],
      facts: [['list_games', 'o que você tem'], ['console_status', 'temperaturas, memória'], ['screenshot', 'o que está na TV'], ['open_game', 'abre um jogo']],
      limits: 'Vem desligado. Funciona com o launcher aberto, não durante um jogo, e só na sua própria rede.',
    },
  },
}
