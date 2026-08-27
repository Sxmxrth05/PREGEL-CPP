import react from '@vitejs/plugin-react'
import tailwindcss from '@tailwindcss/vite'
import { defineConfig } from 'vite'

// https://vite.dev/config/
export default defineConfig({
  plugins: [react(), tailwindcss()],
  server: {
    port: 5173,
    // /mnt/c (drvfs) under WSL2 doesn't reliably deliver inotify events, so
    // Vite's default file watcher misses edits made from the Windows side
    // or via tools writing through the same mount -- poll instead.
    watch: { usePolling: true, interval: 300 },
  },
})
