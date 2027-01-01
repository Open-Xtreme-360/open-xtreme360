import vue from '@vitejs/plugin-vue'
import { defineConfig } from 'vite'

export default defineConfig({
  base: '/open-xtreme360/',
  plugins: [vue()],
  // The fonts and the screens are the launcher's own, in the folders above.
  server: { fs: { allow: ['..'] } },
  build: { assetsInlineLimit: 0, rollupOptions: { input: ['index.html', 'server/index.html'] } },
})
