import { describe, expect, it } from "vitest";
import { mapSourceNodes, nodesAtOffset } from "../../src/graph/sourceMapping";

describe("graph source mapping", () => {
    it("converts UTF-8 bounds across CRLF and astral characters", () => {
        const nodes = mapSourceNodes("π😀\r\n字z", [
            { id: "outer", range: { start: 0, end: 12 } },
            { id: "emoji", range: { start: 2, end: 6 } },
            { id: "line", range: { start: 8, end: 11 } },
            { id: "split", range: { start: 3, end: 6 } },
            { id: "outside", range: { start: 8, end: 15 } },
            { id: "entry" },
        ]);

        expect(nodes.get("outer")).toEqual({ start: 0, end: 7 });
        expect(nodes.get("emoji")).toEqual({ start: 1, end: 3 });
        expect(nodes.get("line")).toEqual({ start: 5, end: 6 });
        expect(nodes.get("split")).toBeUndefined();
        expect(nodes.get("outside")).toBeUndefined();
        expect(nodes.get("entry")).toBeUndefined();
        expect([...nodesAtOffset(nodes, 1)]).toEqual(["emoji", "outer"]);
        expect([...nodesAtOffset(nodes, 3)]).toEqual(["outer"]);
        expect(nodesAtOffset(nodes, 7).size).toBe(0);
    });
});
