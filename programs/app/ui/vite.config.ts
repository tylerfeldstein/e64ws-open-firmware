// The web app's build and its development server. In development, Vite serves the app with hot reload and sends
// /api, the WebSocket too, on to coffee-app: the virtual grinder's (../../../virtual-grinder/run.sh) unless
// COFFEE_API names another, such as the grinder's own, http://10.250.250.105:8080.
// @art is the stock's recipe icons, kept once beside the panel's (../../screen/art/icons/Recipes); the image's build
// mounts them where COFFEE_ART says (../../../os/build.sh).
import { fileURLToPath } from "node:url";
import { defineConfig } from "vite";
import preact from "@preact/preset-vite";
import tailwindcss from "@tailwindcss/vite";

const api = process.env.COFFEE_API ?? "http://127.0.0.1:8088";
const art = process.env.COFFEE_ART ?? fileURLToPath(new URL("../../screen/art/icons/Recipes", import.meta.url));

export default defineConfig({
  plugins: [preact(), tailwindcss()],
  resolve: { alias: { "@art": art } },
  server: {
    host: "127.0.0.1",
    port: 5173,
    strictPort: true,
    fs: { allow: [".", art] },
    proxy: { "/api": { target: api, ws: true, changeOrigin: true } },
  },
  build: { target: "es2022", outDir: "dist", emptyOutDir: true },
});
