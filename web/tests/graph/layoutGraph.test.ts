import { readFileSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { Graphviz } from "@hpcc-js/wasm-graphviz";
import { beforeAll, describe, expect, it } from "vitest";
import { layoutGraph } from "../../src/workers/layoutGraph";

function fixture(layer: "cfg" | "cdg", name: string) {
    return readFileSync(
        resolve(
            dirname(fileURLToPath(import.meta.url)),
            "../../../cpp/tests/golden",
            layer,
            `${name}.dot`,
        ),
        "utf8",
    );
}

const cfgBranches = fixture("cfg", "branches");
const cfgLoops = fixture("cfg", "loops");
const cfgUnreachable = fixture("cfg", "unreachable");
const cdgBranches = fixture("cdg", "branches");
const cdgEmpty = fixture("cdg", "empty");
const cdgExceptions = fixture("cdg", "exceptions_and_labels");
const cdgLoops = fixture("cdg", "loops");
const cdgUnreachable = fixture("cdg", "unreachable");

let graphviz: Graphviz;

beforeAll(async () => {
    graphviz = await Graphviz.load();
});

function parseSvg(svg: string) {
    return new DOMParser().parseFromString(svg, "image/svg+xml");
}

function nodePositions(svg: Document) {
    return Array.from(svg.querySelectorAll("g.node"), (node) => {
        const label = node.querySelector("text");
        return [
            node.querySelector("title")?.textContent,
            label?.getAttribute("x"),
            label?.getAttribute("y"),
        ];
    }).sort();
}

describe("Graphviz graph layout", () => {
    it.each([
        { example: "multiple functions", cfg: cfgBranches, cdg: cdgBranches },
        { example: "loops", cfg: cfgLoops, cdg: cdgLoops },
        {
            example: "unreachable nodes",
            cfg: cfgUnreachable,
            cdg: cdgUnreachable,
        },
    ])("keeps the CFG layout for $example", ({ cfg, cdg }) => {
        const original = parseSvg(layoutGraph(graphviz, cfg, "cfg").svg);
        const layered = layoutGraph(graphviz, cdg, "cdg");
        const svg = parseSvg(layered.svg);

        expect(nodePositions(svg)).toEqual(nodePositions(original));
        expect(svg.documentElement.getAttribute("viewBox")).toBe(
            original.documentElement.getAttribute("viewBox"),
        );
        expect(svg.querySelector("g.graph")?.getAttribute("transform")).toBe(
            original.querySelector("g.graph")?.getAttribute("transform"),
        );
        expect(svg.querySelectorAll("g.cluster")).toHaveLength(
            original.querySelectorAll("g.cluster").length,
        );
        expect(svg.querySelectorAll("g.cfg-edge")).toHaveLength(
            original.querySelectorAll("g.edge").length,
        );
        expect(svg.querySelectorAll("g.cdg-edge > path")).toHaveLength(
            layered.dependencies!.length,
        );
    });

    it("keeps the same rounded positions in tall CFG and CDG layouts", () => {
        const execution = Array.from(
            { length: 150 },
            (_, index) => `n${index} -> n${index + 1};`,
        ).join("\n");
        const base = `graph [pad=0.2, ranksep=1];
            subgraph cluster_0 { ${execution} }`;
        const cfg = parseSvg(
            layoutGraph(graphviz, `digraph CFG { ${base} }`, "cfg").svg,
        );
        const cdg = parseSvg(
            layoutGraph(
                graphviz,
                `digraph CDG {
                    class="layered-cdg";
                    ${base}
                    n0 -> n0 [key=loop, id=loop, class="cdg-edge"];
                }`,
                "cdg",
            ).svg,
        );

        expect(nodePositions(cdg)).toEqual(nodePositions(cfg));
        expect(cdg.documentElement.getAttribute("viewBox")).toBe(
            cfg.documentElement.getAttribute("viewBox"),
        );
        expect(cdg.querySelector("g.graph")?.getAttribute("transform")).toBe(
            cfg.querySelector("g.graph")?.getAttribute("transform"),
        );
    });

    it("preserves parallel dependencies, self loops and exceptional control", () => {
        const loops = layoutGraph(graphviz, cdgLoops, "cdg");
        const loopSvg = parseSvg(loops.svg);
        const selfLoop = loops.dependencies?.find(
            ({ controller, dependent }) => controller === dependent,
        );
        expect(selfLoop).toBeDefined();
        expect(
            loopSvg.getElementById(selfLoop!.id)?.querySelector("path"),
        ).toBeTruthy();
        expect(
            loopSvg
                .getElementById(selfLoop!.branch)
                ?.classList.contains("cfg-edge"),
        ).toBe(true);
        expect(new Set(loops.dependencies?.map(({ id }) => id)).size).toBe(
            loops.dependencies?.length,
        );

        const exceptions = parseSvg(
            layoutGraph(graphviz, cdgExceptions, "cdg").svg,
        );
        const exceptionalEdge = exceptions.querySelector(
            "g.cdg-edge.exceptional-control > path",
        );
        const exceptionalFlow = exceptions.querySelector(
            "g.cfg-edge.exceptional-flow > path",
        );
        expect(exceptionalFlow?.getAttribute("stroke")).toBe("#fbbf83");
        expect(exceptionalEdge?.getAttribute("stroke")).toBe("#c4b5fd");
        expect(exceptionalFlow?.getAttribute("stroke-dasharray")).toBe("5,2");
        expect(exceptionalEdge?.getAttribute("stroke-dasharray")).toBe("1,5");
    });

    it("keeps layer controls available for an empty CDG", () => {
        const empty = layoutGraph(graphviz, cdgEmpty, "cdg");
        expect(empty.dependencies).toEqual([]);
        expect(parseSvg(empty.svg).querySelectorAll("g.node")).toHaveLength(0);
    });
});
