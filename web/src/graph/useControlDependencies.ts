import { useEffect, useState, type RefObject } from "react";
import { setSvgTooltip } from "./svg-tooltip";
import type { ControlDependency } from "./types";

export const graphLayers = ["CFG", "CDG", "Both"] as const;
type GraphLayer = (typeof graphLayers)[number];

export function useControlDependencies(
    dependencies: readonly ControlDependency[] | undefined,
    canvasRef: RefObject<HTMLDivElement | null>,
) {
    const [layer, setLayer] = useState<GraphLayer>("Both");
    const [selection, setSelection] = useState<string | null>(null);
    const [showAll, setShowAll] = useState(false);

    useEffect(() => {
        setLayer("Both");
        setSelection(null);
        setShowAll(false);
        if (!dependencies) return;

        const groups = getGroups(canvasRef.current);
        for (const {
            id,
            branch,
            controller,
            dependent,
            outcome,
            sharesBranch,
        } of dependencies) {
            const branchGroup = groups.get(branch);
            const dependencyGroup = groups.get(id);
            const controllerLabel = groups
                .get(controller)
                ?.querySelector("text")?.textContent;
            const outcomeLabel =
                controllerLabel && outcome
                    ? `${controllerLabel.trim()} → ${outcome}`
                    : undefined;
            if (
                branchGroup &&
                makeSelectable(branchGroup, "Show dependent nodes")
            ) {
                addBranchHitArea(branchGroup);
            }
            if (branchGroup && dependencyGroup && sharesBranch) {
                branchGroup.setAttribute(
                    "data-shared-branch",
                    dependencyGroup.classList.contains("exceptional-control")
                        ? "exceptional"
                        : "ordinary",
                );
                dependencyGroup.setAttribute("data-shared-dependence", "");
                if (outcomeLabel)
                    setSvgTooltip(branchGroup, `CFG + CDG · ${outcomeLabel}`);
            } else if (
                branchGroup &&
                outcomeLabel &&
                !branchGroup.hasAttribute("data-shared-branch")
            ) {
                setSvgTooltip(branchGroup, `CFG · ${outcomeLabel}`);
            }
            if (dependencyGroup && outcomeLabel)
                setSvgTooltip(dependencyGroup, `CDG · ${outcomeLabel}`);
            makeSelectable(groups.get(dependent), "Show controllers");
        }
    }, [canvasRef, dependencies]);

    useEffect(() => {
        if (!dependencies || !selection) return;

        const groups = getGroups(canvasRef.current);
        const selected = groups.get(selection);
        selected?.setAttribute("aria-pressed", "true");
        const highlighted = new Set<SVGGElement>();
        for (const {
            id,
            branch,
            controller,
            dependent,
            sharesBranch,
        } of dependencies) {
            if (selection !== branch && selection !== dependent) continue;
            for (const groupId of [id, controller, dependent]) {
                const group = groups.get(groupId);
                if (group) highlighted.add(group);
            }
            const branchGroup = groups.get(branch);
            if (sharesBranch && branchGroup) highlighted.add(branchGroup);
        }
        for (const group of highlighted)
            group.classList.add("dependency-related");
        return () => {
            selected?.setAttribute("aria-pressed", "false");
            for (const group of highlighted)
                group.classList.remove("dependency-related");
        };
    }, [canvasRef, dependencies, selection]);

    const toggleSelection = (id: string) => {
        setShowAll(false);
        setSelection((previous) => (previous === id ? null : id));
    };

    const toggleShowAll = () => {
        setSelection(null);
        setShowAll((previous) => !previous);
    };

    return {
        layer,
        setLayer,
        selection,
        setSelection,
        toggleSelection,
        showAll,
        toggleShowAll,
    };
}

export function dependencyTarget(target: EventTarget | null) {
    return target instanceof Element
        ? target.closest<SVGGElement>("g[data-dependency-selectable]")
        : null;
}

function getGroups(canvas: HTMLDivElement | null) {
    return new Map(
        Array.from(
            canvas?.querySelectorAll<SVGGElement>("svg g[id]") ?? [],
        ).map((group) => [group.id, group]),
    );
}

function makeSelectable(group: SVGGElement | undefined, action: string) {
    if (!group || group.hasAttribute("data-dependency-selectable"))
        return false;
    const label = group.querySelector("text")?.textContent?.trim();
    group.setAttribute("data-dependency-selectable", "");
    group.setAttribute("tabindex", "0");
    group.setAttribute("role", "button");
    group.setAttribute("aria-pressed", "false");
    group.setAttribute("aria-label", label ? `${action}: ${label}` : action);
    return true;
}

function addBranchHitArea(group: SVGGElement) {
    const pathData = group.querySelector("path")?.getAttribute("d");
    if (!pathData) return;
    const hitArea = group.ownerDocument.createElementNS(
        "http://www.w3.org/2000/svg",
        "path",
    );
    hitArea.setAttribute("d", pathData);
    hitArea.setAttribute("class", "dependency-hit-area");
    hitArea.setAttribute("aria-hidden", "true");
    group.prepend(hitArea);
}
