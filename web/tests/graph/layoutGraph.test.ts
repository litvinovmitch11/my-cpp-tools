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

const cdgEmpty = fixture("cdg", "empty");
const cdgExceptions = fixture("cdg", "exceptions_and_labels");
const cdgHierarchy = fixture("cdg", "cdg_hierarchy");
const cdgLoops = fixture("cdg", "loops");
const cfgExceptions = fixture("cfg", "exceptions_and_labels");

let graphviz: Graphviz;

beforeAll(async () => {
    graphviz = await Graphviz.load();
});

function parseSvg(svg: string) {
    return new DOMParser().parseFromString(svg, "image/svg+xml");
}

describe("Graphviz graph layout", () => {
    it("packs function clusters in source order on one top-aligned row", () => {
        const result = layoutGraph(graphviz, cdgHierarchy);
        const svg = parseSvg(result.svg);
        const titles = Array.from(svg.querySelectorAll("g.cluster > text"));
        expect(titles.length).toBeGreaterThan(2);
        expect(
            Array.from(
                svg.querySelectorAll("g.cluster"),
                (cluster) => cluster.id,
            ),
        ).toEqual(titles.map((_, index) => `cluster_${index}`));
        expect(
            new Set(titles.map((title) => title.getAttribute("y"))).size,
        ).toBe(1);
        for (let index = 1; index < titles.length; ++index)
            expect(Number(titles[index]?.getAttribute("x"))).toBeGreaterThan(
                Number(titles[index - 1]?.getAttribute("x")),
            );
    });

    it("lays out CDG repetition and CFG exception edges in their own graphs", () => {
        const hierarchy = parseSvg(layoutGraph(graphviz, cdgLoops).svg);
        const repeat = Array.from(
            hierarchy.querySelectorAll("g.cdg-edge"),
        ).find((edge) => edge.querySelector("text")?.textContent === "repeat");
        expect(
            repeat?.querySelector("path")?.getAttribute("stroke-dasharray"),
        ).toBeTruthy();
        expect(hierarchy.querySelector('[id^="cfg_"]')).toBeNull();

        const cfg = parseSvg(layoutGraph(graphviz, cfgExceptions).svg);
        const cdg = parseSvg(layoutGraph(graphviz, cdgExceptions).svg);
        const flow = Array.from(cfg.querySelectorAll("g.edge")).find(
            (edge) => edge.querySelector("text")?.textContent === "throws",
        );
        expect(flow?.querySelector("path")?.getAttribute("stroke")).toBe(
            "#fbbf83",
        );
        expect(cfg.querySelector("g.cdg-edge")).toBeNull();
        expect(cdg.querySelector('[id^="cfg_"]')).toBeNull();
    });

    it("lays out the lecture CDG by hierarchy level", () => {
        const result = layoutGraph(graphviz, cdgHierarchy);
        const svg = parseSvg(result.svg);
        const graphNode = (id: string) => svg.getElementById(id);
        const rank = (id: string) =>
            Number(graphNode(id)?.querySelector("text")?.getAttribute("y"));

        expect(graphNode("f0_n0")?.querySelector("text")?.textContent).toBe(
            "fib",
        );
        expect(graphNode("f0_n1")).toBeNull();
        expect(svg.querySelectorAll('[id^="cfg_"]')).toHaveLength(0);

        const outer = rank("f0_n6");
        const body = rank("f0_n11");
        expect(rank("f0_n0")).toBeLessThan(outer);
        expect(rank("f0_n8")).toBe(outer);
        expect(rank("f0_n9")).toBe(outer);
        expect(rank("f0_n14")).toBe(outer);
        expect(body).toBeGreaterThan(outer);
        expect(rank("f0_n7")).toBe(body);
        expect(rank("f0_n10")).toBe(body);
        expect(rank("f3_n3")).toBe(rank("f3_n5"));
        expect(rank("f3_n4")).toBeGreaterThan(rank("f3_n5"));

        const source = result.sourceNodes.find(({ id }) => id === "f0_n14");
        expect(source?.range).toBeDefined();
        const repeat = Array.from(svg.querySelectorAll("g.cdg-edge")).find(
            (edge) =>
                edge.querySelector("title")?.textContent === "f0_n9->f0_n9",
        );
        expect(
            repeat?.querySelector("path")?.getAttribute("stroke-dasharray"),
        ).toBeTruthy();
    });

    it("renders a function with only a hierarchy root", () => {
        const svg = parseSvg(
            layoutGraph(
                graphviz,
                "digraph CDG { subgraph cluster_0 { f0_n0 [id=f0_n0, label=empty]; } }",
            ).svg,
        );
        expect(svg.querySelectorAll("g.node")).toHaveLength(1);
        expect(
            svg.getElementById("f0_n0")?.querySelector("text")?.textContent,
        ).toBe("empty");
    });

    it("renders an empty CDG without nodes", () => {
        const empty = layoutGraph(graphviz, cdgEmpty);
        expect(parseSvg(empty.svg).querySelectorAll("g.node")).toHaveLength(0);
    });
});
