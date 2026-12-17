import type { Graph, Graphviz } from "@hpcc-js/wasm-graphviz";
import type { GraphSourceNode } from "../graph/types";

export function layoutGraph(graphviz: Graphviz, dot: string) {
    const graph = graphviz.read(dot);
    try {
        return {
            svg: graph.layout("svg"),
            sourceNodes: readSourceNodes(graph),
        };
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
