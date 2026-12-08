import {
    useCallback,
    useEffect,
    useMemo,
    useRef,
    useState,
    type KeyboardEvent,
} from "react";
import { getZoomDirection } from "../keyboard/zoom";
import { GraphControls } from "./GraphControls";
import { sanitizeSvg } from "./svg-sanitize";
import type { LayoutResult } from "./types";
import { sourceNodeTarget, useGraphSourceNodes } from "./useGraphSourceNodes";
import {
    dependencyTarget,
    useControlDependencies,
} from "./useControlDependencies";
import { maxZoom, minZoom, useGraphZoom } from "./useGraphZoom";

type GraphRegion = {
    functionIndex?: string;
    label: string;
};

type SvgBounds = {
    x: number;
    y: number;
    width: number;
    height: number;
};

type Props = {
    result: LayoutResult | null;
    emptyMessage?: string;
    highlightedNodes?: ReadonlySet<string>;
    revealHighlightedNode?: boolean;
    onSelectNode?: (id: string | null) => void;
};

export function GraphView({
    result,
    emptyMessage,
    highlightedNodes,
    revealHighlightedNode = false,
    onSelectNode,
}: Props) {
    const [regions, setRegions] = useState<GraphRegion[]>([]);
    const [focusedRegion, setFocusedRegion] = useState("all");
    const [helpOpen, setHelpOpen] = useState(false);
    const viewportRef = useRef<HTMLDivElement>(null);
    const canvasRef = useRef<HTMLDivElement>(null);
    const { zoom, changeZoom, fit, onScroll } = useGraphZoom(
        viewportRef,
        canvasRef,
        result?.renderId,
    );
    const originalViewBoxRef = useRef("");
    const cleanMarkup = useMemo(
        () => ({ __html: result ? sanitizeSvg(result.svg) : "" }),
        [result],
    );
    const dependencies = result?.dependencies;
    const canShowDependencies = Boolean(dependencies?.length);
    useGraphSourceNodes(
        canvasRef,
        result,
        highlightedNodes,
        revealHighlightedNode,
    );
    const {
        layer,
        selection,
        setSelection,
        toggleSelection,
        toggleDependencies,
        toggleDependenciesOnly,
    } = useControlDependencies(dependencies, result?.renderId, canvasRef);
    const focusedFunction = regions[Number(focusedRegion)]?.functionIndex;
    const inFocusedRegion = (id: string) =>
        focusedFunction === undefined ||
        graphFunctionIndex(id) === focusedFunction;
    const selectionInRegion = selection !== null && inFocusedRegion(selection);
    const dependencyDisplay =
        layer === "CFG"
            ? "none"
            : selectionInRegion
              ? "selected"
              : dependencies?.some(({ controller }) =>
                      inFocusedRegion(controller),
                  )
                ? "all"
                : "none";

    const clearSelection = () => {
        onSelectNode?.(null);
        setSelection(null);
    };

    const activateTarget = (target: EventTarget | null) => {
        if (target instanceof Element && target.closest("g.cdg-edge")) return;
        const node = sourceNodeTarget(target);
        const dependency = dependencyTarget(target, layer);
        onSelectNode?.(node?.id ?? null);
        if (dependency) toggleSelection(dependency.id);
        else setSelection(null);
    };

    useEffect(() => {
        setFocusedRegion("all");
        setHelpOpen(false);

        const svg = canvasRef.current?.querySelector("svg");
        if (!svg) {
            originalViewBoxRef.current = "";
            setRegions([]);
            return;
        }

        originalViewBoxRef.current = svg.getAttribute("viewBox") ?? "";
        const nextRegions = Array.from(
            svg.querySelectorAll<SVGGElement>("g.cluster"),
        ).map((cluster, index) => ({
            functionIndex: graphFunctionIndex(cluster.id),
            label:
                cluster.querySelector("text")?.textContent?.trim() ||
                `Graph ${index + 1}`,
        }));
        setRegions(nextRegions);
    }, [cleanMarkup, result?.renderId]);

    useEffect(() => {
        const svg = canvasRef.current?.querySelector("svg");
        for (const group of svg?.querySelectorAll(
            "g.cluster, g.node, g.edge",
        ) ?? []) {
            const owner = graphFunctionIndex(group.id);
            group.toggleAttribute(
                "data-function-hidden",
                focusedFunction !== undefined &&
                    owner !== undefined &&
                    owner !== focusedFunction,
            );
        }
    }, [cleanMarkup, focusedFunction]);

    const focusRegion = useCallback(
        (value: string) => {
            const svg = canvasRef.current?.querySelector("svg");
            if (!svg) return;

            if (value === "all") {
                const originalViewBox = originalViewBoxRef.current;
                if (originalViewBox) {
                    svg.setAttribute("viewBox", originalViewBox);
                } else {
                    svg.removeAttribute("viewBox");
                }
                setFocusedRegion("all");
                fit();
                return;
            }

            const index = Number(value);
            const cluster =
                svg.querySelectorAll<SVGGElement>("g.cluster")[index];
            if (!cluster) return;

            const bounds = boundsInRootCoordinates(svg, cluster);
            const padding = Math.max(
                12,
                Math.min(bounds.width, bounds.height) * 0.08,
            );
            const width = bounds.width + padding * 2;
            const height = bounds.height + padding * 2;
            svg.setAttribute(
                "viewBox",
                `${bounds.x - padding} ${bounds.y - padding} ${width} ${height}`,
            );
            setFocusedRegion(value);
            fit();
        },
        [fit],
    );

    const focusRegionAtPoint = useCallback(
        (clientX: number, clientY: number) => {
            const svg = canvasRef.current?.querySelector("svg");
            if (!svg) return;

            const matchingRegion = Array.from(
                svg.querySelectorAll<SVGGElement>("g.cluster"),
            )
                .map((cluster, index) => ({
                    index,
                    hidden: cluster.hasAttribute("data-function-hidden"),
                    bounds: cluster.getBoundingClientRect(),
                }))
                .filter(
                    ({ bounds, hidden }) =>
                        !hidden &&
                        bounds.width > 0 &&
                        bounds.height > 0 &&
                        clientX >= bounds.left &&
                        clientX <= bounds.right &&
                        clientY >= bounds.top &&
                        clientY <= bounds.bottom,
                )
                .sort(
                    (left, right) =>
                        left.bounds.width * left.bounds.height -
                        right.bounds.width * right.bounds.height,
                )[0];

            focusRegion(matchingRegion ? String(matchingRegion.index) : "all");
        },
        [focusRegion],
    );

    useEffect(() => {
        const viewport = viewportRef.current;
        if (!viewport) return;

        const onWheel = (event: WheelEvent) => {
            if ((!event.ctrlKey && !event.metaKey) || event.deltaY === 0)
                return;
            event.preventDefault();
            changeZoom(event.deltaY < 0 ? 1 : -1);
        };
        const onZoomKeyDown = (event: globalThis.KeyboardEvent) => {
            if (
                event.defaultPrevented ||
                event.altKey ||
                event.isComposing ||
                viewport.closest("[hidden]") ||
                (event.target instanceof Element &&
                    event.target.closest(
                        "input, textarea, select, [contenteditable], [data-font-target]",
                    ))
            )
                return;
            const direction = getZoomDirection(event);
            if (direction === 0) return;
            event.preventDefault();
            changeZoom(direction);
        };
        viewport.addEventListener("wheel", onWheel, { passive: false });
        window.addEventListener("keydown", onZoomKeyDown);
        return () => {
            viewport.removeEventListener("wheel", onWheel);
            window.removeEventListener("keydown", onZoomKeyDown);
        };
    }, [changeZoom, result?.renderId]);

    if (!result) {
        return emptyMessage ? (
            <div className="graph-empty">{emptyMessage}</div>
        ) : null;
    }

    const onViewportKeyDown = (event: KeyboardEvent<HTMLDivElement>) => {
        if (
            event.defaultPrevented ||
            event.altKey ||
            event.nativeEvent.isComposing
        )
            return;
        if (!event.ctrlKey && !event.metaKey) {
            switch (event.key.toLowerCase()) {
                case "enter":
                case " ":
                    if (
                        dependencyTarget(event.target, layer) ||
                        sourceNodeTarget(event.target)
                    ) {
                        event.preventDefault();
                        activateTarget(event.target);
                    }
                    return;
                case "escape":
                    if (selectionInRegion || highlightedNodes?.size) {
                        event.preventDefault();
                        clearSelection();
                    } else if (focusedRegion !== "all") {
                        event.preventDefault();
                        focusRegion("all");
                    }
                    return;
                case "d":
                    if (canShowDependencies && !event.repeat) {
                        event.preventDefault();
                        if (
                            event.target instanceof Element &&
                            event.target.closest("g.cfg-edge")
                        )
                            viewportRef.current?.focus({ preventScroll: true });
                        if (event.shiftKey) toggleDependenciesOnly();
                        else toggleDependencies();
                    }
                    return;
                case "f":
                    event.preventDefault();
                    if (event.shiftKey) focusRegion("all");
                    else fit();
                    return;
                case "?":
                    event.preventDefault();
                    if (!event.repeat) setHelpOpen((open) => !open);
                    return;
            }
        }
    };

    return (
        <div className="graph-view" data-testid="analysis-graph">
            <GraphControls
                regionLabels={regions.map(({ label }) => label)}
                focusedRegion={focusedRegion}
                onFocusRegion={focusRegion}
                layer={canShowDependencies ? layer : undefined}
                onToggleDependencies={toggleDependencies}
                onToggleDependenciesOnly={toggleDependenciesOnly}
                helpOpen={helpOpen}
                onHelpChange={setHelpOpen}
                zoomPercent={Math.round(zoom * 100)}
                canZoomIn={zoom < maxZoom}
                canZoomOut={zoom > minZoom}
                onZoomIn={() => changeZoom(1)}
                onZoomOut={() => changeZoom(-1)}
                onFit={fit}
            />
            <div
                ref={viewportRef}
                className="graph-viewport"
                data-testid="graph-viewport"
                tabIndex={0}
                aria-label="Graph viewport"
                onKeyDown={onViewportKeyDown}
                onScroll={onScroll}
                onPointerDown={(event) => {
                    if (
                        !dependencyTarget(event.target, layer) &&
                        !sourceNodeTarget(event.target)
                    ) {
                        event.currentTarget.focus({ preventScroll: true });
                    }
                }}
                onClick={(event) => activateTarget(event.target)}
                onDoubleClick={(event) =>
                    focusRegionAtPoint(event.clientX, event.clientY)
                }
            >
                <div
                    ref={canvasRef}
                    className="graph-canvas"
                    data-graph-layer={dependencies ? layer : undefined}
                    data-dependency-display={
                        dependencies ? dependencyDisplay : undefined
                    }
                    style={{
                        width: `${zoom * 100}%`,
                        height: `${zoom * 100}%`,
                    }}
                    dangerouslySetInnerHTML={cleanMarkup}
                />
            </div>
        </div>
    );
}

function graphFunctionIndex(id: string | undefined) {
    return id?.match(
        /^(?:cluster_|(?:ast_|cfg_|cdg_)?f)(\d+)(?:_[ne]\d+)?$/,
    )?.[1];
}

function boundsInRootCoordinates(
    svg: SVGSVGElement,
    element: SVGGraphicsElement,
): SvgBounds {
    const bounds = element.getBBox();
    const rootMatrix = svg.getCTM?.();
    const elementMatrix = element.getCTM?.();
    if (!rootMatrix || !elementMatrix) return bounds;

    const determinant =
        rootMatrix.a * rootMatrix.d - rootMatrix.b * rootMatrix.c;
    if (determinant === 0) return bounds;

    const transform = (x: number, y: number) => {
        const viewportX =
            elementMatrix.a * x + elementMatrix.c * y + elementMatrix.e;
        const viewportY =
            elementMatrix.b * x + elementMatrix.d * y + elementMatrix.f;
        const translatedX = viewportX - rootMatrix.e;
        const translatedY = viewportY - rootMatrix.f;
        return {
            x:
                (rootMatrix.d * translatedX - rootMatrix.c * translatedY) /
                determinant,
            y:
                (-rootMatrix.b * translatedX + rootMatrix.a * translatedY) /
                determinant,
        };
    };

    const corners = [
        transform(bounds.x, bounds.y),
        transform(bounds.x + bounds.width, bounds.y),
        transform(bounds.x, bounds.y + bounds.height),
        transform(bounds.x + bounds.width, bounds.y + bounds.height),
    ];
    const xCoordinates = corners.map((point) => point.x);
    const yCoordinates = corners.map((point) => point.y);
    const minimumX = Math.min(...xCoordinates);
    const maximumX = Math.max(...xCoordinates);
    const minimumY = Math.min(...yCoordinates);
    const maximumY = Math.max(...yCoordinates);
    return {
        x: minimumX,
        y: minimumY,
        width: maximumX - minimumX,
        height: maximumY - minimumY,
    };
}
