import { useEffect, useRef, type RefObject } from "react";
import { setSvgTooltip } from "./svg-tooltip";
import type { GraphSourceNode } from "./types";

export function useGraphSourceNodes(
    canvasRef: RefObject<HTMLDivElement | null>,
    sourceNodes: readonly GraphSourceNode[] | undefined,
    svg: string | undefined,
    highlighted: ReadonlySet<string> | undefined,
    reveal: boolean,
) {
    const groupsRef = useRef(new Map<string, SVGGElement>());

    useEffect(() => {
        const nodes = new Map(sourceNodes?.map((node) => [node.id, node]));
        const groups = new Map<string, SVGGElement>();
        for (const group of canvasRef.current?.querySelectorAll<SVGGElement>(
            "svg g.node[id]",
        ) ?? []) {
            const node = nodes.get(group.id);
            if (!node) continue;
            groups.set(group.id, group);
            group.setAttribute("data-source-node", "");
            if (node.range) group.setAttribute("data-source-range", "");
            const label = group.querySelector("text")?.textContent?.trim();
            if (node.detail && label)
                setSvgTooltip(group, `${label} (${node.detail})`);
            group.setAttribute("tabindex", "0");
            group.setAttribute("role", "button");
            group.setAttribute("aria-pressed", "false");
            if (label) group.setAttribute("aria-label", label);
        }
        groupsRef.current = groups;
    }, [canvasRef, sourceNodes, svg]);

    useEffect(() => {
        const groups = Array.from(highlighted ?? [], (id) =>
            groupsRef.current.get(id),
        );
        for (const group of groups) setHighlighted(group, true);
        if (reveal)
            groups[0]?.scrollIntoView?.({
                block: "nearest",
                inline: "nearest",
            });
        return () => {
            for (const group of groups) setHighlighted(group, false);
        };
    }, [highlighted, sourceNodes, svg, reveal]);
}

export function sourceNodeTarget(target: EventTarget | null) {
    return target instanceof Element
        ? target.closest<SVGGElement>("g[data-source-node]")
        : null;
}

function setHighlighted(group: SVGGElement | undefined, active: boolean) {
    if (!group) return;
    group.classList.toggle("source-related", active);
    group.setAttribute("aria-pressed", String(active));
}
