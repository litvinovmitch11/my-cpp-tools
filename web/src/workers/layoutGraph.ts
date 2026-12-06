import type { EdgeAttrs, Graph, Graphviz } from "@hpcc-js/wasm-graphviz";
import type { AnalysisKind } from "../api/analysis";
import type { ControlDependency, GraphSourceNode } from "../graph/types";

const dependenceAttributes = [
    "id",
    "class",
    "label",
    "style",
    "color",
    "fontcolor",
    "penwidth",
] as const;

export function layoutGraph(
    graphviz: Graphviz,
    dot: string,
    analysis: AnalysisKind,
) {
    const graph = graphviz.read(dot);
    try {
        const sourceNodes = readSourceNodes(graph);
        const layered = graph.getGraphAttr("class") === "layered-cdg";
        if (
            analysis === "ast" ||
            graph.nodeCount() === 0 ||
            (analysis === "cdg" && !layered)
        ) {
            return {
                svg: graph.layout("svg"),
                dependencies: analysis !== "ast" && layered ? [] : undefined,
                sourceNodes,
            };
        }

        const overlay = layered ? readDependencies(graph) : [];
        for (const { key, dependency } of overlay) {
            graph.removeEdge(dependency.controller, dependency.dependent, key);
        }

        // Both views render from the same saved CFG layout. The second pass
        // keeps its positions and splines and routes any additional edges.
        const fixed = graphviz.read(graph.layout("dot"));
        try {
            fixed.setGraphAttr("notranslate", true);
            fixed.setGraphAttr("outputorder", "edgesfirst");
            preserveViewport(fixed);
            for (const { key, dependency, attributes } of overlay) {
                fixed.addEdge(
                    dependency.controller,
                    dependency.dependent,
                    key,
                    attributes,
                );
            }
            return {
                svg: fixed.layout("svg", "nop2"),
                sourceNodes,
                dependencies: layered
                    ? overlay.map(({ dependency }) => dependency)
                    : undefined,
            };
        } finally {
            fixed.delete();
        }
    } finally {
        graph.delete();
    }
}

function readSourceNodes(graph: Graph): GraphSourceNode[] {
    return graph.nodeNames().flatMap((name) => {
        const id = graph.getNodeAttr(name, "id");
        if (!/^f\d+_n\d+$/.test(id) || id !== name) return [];
        const node: GraphSourceNode = { id };
        const detail = graph.getNodeAttr(name, "node_detail");
        if (detail) node.detail = detail;

        const range = graph.getNodeAttr(name, "source_range");
        if (!/^\d+:\d+$/.test(range)) return [node];
        const [start, end] = range.split(":").map(Number);
        if (
            start === undefined ||
            end === undefined ||
            !Number.isSafeInteger(start) ||
            !Number.isSafeInteger(end) ||
            start >= end
        ) {
            return [node];
        }
        return [{ ...node, range: { start, end } }];
    });
}

function readDependencies(graph: Graph) {
    return graph.edges().flatMap(({ tail, head, key }) => {
        // An unnamed lookup can resolve to any parallel edge.
        if (!key) return [];
        const read = (attribute: string) =>
            graph.getEdgeAttr(tail, head, key, attribute);
        if (!read("class").split(" ").includes("cdg-edge")) return [];

        const dependency: ControlDependency = {
            id: read("id"),
            controller: tail,
            dependent: head,
            branch: read("cfgbranch"),
            outcome: read("label"),
            sharesBranch: read("sharedcfg") === "true",
        };
        const attributes: EdgeAttrs = Object.fromEntries(
            dependenceAttributes.map((attribute) => [
                attribute,
                read(attribute),
            ]),
        );
        return [{ key, dependency, attributes }];
    });
}

function preserveViewport(graph: Graph) {
    const [left, bottom, right, top] = graph
        .getGraphAttr("bb")
        .split(",")
        .map(Number);
    if (
        left === undefined ||
        bottom === undefined ||
        right === undefined ||
        top === undefined
    ) {
        return;
    }
    const padding = Number(graph.getGraphAttr("pad")) * 72;
    graph.setGraphAttr(
        "viewport",
        [
            right - left + 2 * padding,
            top - bottom + 2 * padding,
            1,
            (right + left) / 2,
            (top + bottom) / 2,
        ].join(","),
    );
}
