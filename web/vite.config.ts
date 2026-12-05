import { defineConfig } from 'vite'
import vue from '@vitejs/plugin-vue'
import tailwindcss from '@tailwindcss/vite'

export default defineConfig({
  plugins: [vue(), tailwindcss()],
  server: {
    proxy: { '/ws': { target: 'ws://localhost:6968', ws: true } },
    fs: { allow: ['..'] }, // fonts are loaded from ../fonts
  },
})
