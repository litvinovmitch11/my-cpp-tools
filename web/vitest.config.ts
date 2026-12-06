import { mergeConfig } from "vite";
import { defineConfig } from "vitest/config";
import viteConfig from "./vite.config.ts";

const testConfig = defineConfig({
    test: {
        environment: "jsdom",
        include: ["tests/**/*.test.{ts,tsx}"],
        setupFiles: ["./tests/setup.ts"],
        restoreMocks: true,
        coverage: {
            provider: "v8",
            reporter: ["text", "json-summary", "lcov"],
            reportsDirectory: "coverage",
            include: [
                "src/App.tsx",
                "src/api/**/*.ts",
                "src/graph/GraphView.tsx",
                "src/graph/svg-sanitize.ts",
                "src/graph/useAnalysisGraph.ts",
            ],
            thresholds: {
                lines: 70,
                functions: 70,
                branches: 60,
                statements: 70,
            },
        },
    },
});

export default mergeConfig(viteConfig, testConfig);
