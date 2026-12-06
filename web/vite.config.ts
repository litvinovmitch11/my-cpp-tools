import { fileURLToPath } from "node:url";
import { defineConfig, searchForWorkspaceRoot } from "vite";
import react from "@vitejs/plugin-react";

const analysisApiTarget =
    process.env.ANALYSIS_API_TARGET ??
    process.env.AST_API_TARGET ??
    "http://127.0.0.1:8080";

export default defineConfig({
    plugins: [react()],
    worker: { format: "es" },
    server: {
        host: "127.0.0.1",
        port: 5173,
        strictPort: true,
        fs: {
            allow: [
                searchForWorkspaceRoot(
                    fileURLToPath(new URL(".", import.meta.url)),
                ),
                fileURLToPath(new URL("../cpp/examples", import.meta.url)),
            ],
        },
        proxy: {
            "/api": analysisApiTarget,
        },
    },
    build: { outDir: "dist", sourcemap: false },
});
