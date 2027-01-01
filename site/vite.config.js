// SPDX-License-Identifier: GPL-3.0-or-later
import vue from '@vitejs/plugin-vue'
import { defineConfig } from 'vite'

// Each has a page, made from src/plugins.
const PLUGINS = ['emulators', 'browser', 'notepad', 'controllers', 'assistants']

export default defineConfig({
  base: '/open-xtreme360/',
  plugins: [vue()],
  // The fonts and the screens are the launcher's own, in the folders above.
  server: { fs: { allow: ['..'] } },
  build: { assetsInlineLimit: 0, rollupOptions: { input: ['index.html', 'server/index.html', 'legal/index.html', ...PLUGINS.map((name) => `${name}/index.html`)] } },
})
