import { useEffect, useState, type RefObject } from "react";
import { setSvgTooltip } from "./svg-tooltip";
import type { ControlDependency } from "./types";

export type GraphLayer = "CFG" | "CDG" | "Both";

export function useControlDependencies(
    dependencies: readonly ControlDependency[] | undefined,
    renderId: number | undefined,
    canvasRef: RefObject<HTMLDivElement | null>,
) {
    const [layer, setLayer] = useState<GraphLayer>("CFG");
    const [selection, setSelection] = useState<string | null>(null);

    useEffect(() => {
        setLayer("CFG");
        setSelection(null);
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
                markDependencyTarget(branchGroup, "Show dependent nodes")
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
            markDependencyTarget(groups.get(dependent), "Show controllers");
        }
    }, [canvasRef, dependencies, renderId]);

    useEffect(() => {
        if (layer === "CFG") return;
        const targets = Array.from(
            canvasRef.current?.querySelectorAll<SVGGElement>(
                "g[data-dependency-selectable]:not([data-source-node])",
            ) ?? [],
        );
        for (const group of targets) {
            if (layer === "CDG" && group.classList.contains("cfg-edge"))
                continue;
            const action = group.getAttribute("data-dependency-selectable")!;
            const label = group.querySelector("text")?.textContent?.trim();
            group.setAttribute("tabindex", "0");
            group.setAttribute("role", "button");
            group.setAttribute("aria-pressed", "false");
            group.setAttribute(
                "aria-label",
                label ? `${action}: ${label}` : action,
            );
        }
        return () => {
            for (const group of targets) {
                for (const attribute of [
                    "tabindex",
                    "role",
                    "aria-pressed",
                    "aria-label",
                ])
                    group.removeAttribute(attribute);
            }
        };
    }, [canvasRef, dependencies, layer, renderId]);

    useEffect(() => {
        if (!dependencies || !selection) return;

        const groups = getGroups(canvasRef.current);
        const selected = groups.get(selection);
        const dependencyButton = selected?.matches(
            '[role="button"]:not([data-source-node])',
        )
            ? selected
            : undefined;
        dependencyButton?.setAttribute("aria-pressed", "true");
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
            if (dependencyButton?.hasAttribute("role"))
                dependencyButton.setAttribute("aria-pressed", "false");
            for (const group of highlighted)
                group.classList.remove("dependency-related");
        };
    }, [canvasRef, dependencies, layer, renderId, selection]);

    const toggleSelection = (id: string) => {
        setSelection((previous) => (previous === id ? null : id));
    };

    const toggleDependencies = () => {
        setSelection(null);
        setLayer((previous) => (previous === "Both" ? "CFG" : "Both"));
    };

    const toggleDependenciesOnly = () => {
        setLayer((previous) => (previous === "CDG" ? "Both" : "CDG"));
    };

    return {
        layer,
        selection,
        setSelection,
        toggleSelection,
        toggleDependencies,
        toggleDependenciesOnly,
    };
}

export function dependencyTarget(
    target: EventTarget | null,
    layer: GraphLayer,
) {
    if (layer === "CFG" || !(target instanceof Element)) return null;
    const group = target.closest<SVGGElement>("g[data-dependency-selectable]");
    if (layer === "CDG" && group?.classList.contains("cfg-edge")) return null;
    return group;
}

function getGroups(canvas: HTMLDivElement | null) {
    return new Map(
        Array.from(
            canvas?.querySelectorAll<SVGGElement>("svg g[id]") ?? [],
        ).map((group) => [group.id, group]),
    );
}

function markDependencyTarget(group: SVGGElement | undefined, action: string) {
    if (!group || group.hasAttribute("data-dependency-selectable"))
        return false;
    group.setAttribute("data-dependency-selectable", action);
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
