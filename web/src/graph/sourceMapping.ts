import type { GraphSourceNode, SourceRange } from "./types";

export function mapSourceNodes(
    source: string,
    nodes: readonly GraphSourceNode[],
): ReadonlyMap<string, SourceRange | undefined> {
    // The native tools count UTF-8 bytes. Monaco counts UTF-16 code units.
    const offsets = new Map<number, number>([[0, 0]]);
    let bytes = 0;
    let units = 0;
    for (const character of source) {
        const point = character.codePointAt(0)!;
        bytes += point < 0x80 ? 1 : point < 0x800 ? 2 : point < 0x10000 ? 3 : 4;
        units += character.length;
        offsets.set(bytes, units);
    }

    return new Map(
        nodes.map(({ id, range }) => {
            const start = range && offsets.get(range.start);
            const end = range && offsets.get(range.end);
            return [
                id,
                start !== undefined && end !== undefined && start < end
                    ? { start, end }
                    : undefined,
            ];
        }),
    );
}

export function nodesAtOffset(
    nodes: ReadonlyMap<string, SourceRange | undefined>,
    offset: number,
) {
    const matches = Array.from(nodes)
        .filter(
            ([, range]) => range && range.start <= offset && offset < range.end,
        )
        .sort(([, a], [, b]) => a!.end - a!.start - (b!.end - b!.start));
    return new Set(matches.map(([id]) => id));
}
