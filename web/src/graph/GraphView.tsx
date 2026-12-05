import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { getZoomDirection } from "../keyboard/zoom";
import { sanitizeSvg } from "./svg-sanitize";
import type { LayoutResult } from "./types";
import {
    dependencyTarget,
    graphLayers,
    useControlDependencies,
} from "./useControlDependencies";

const minZoom = 1;
const maxZoom = 8;
const zoomStep = 0.25;

type GraphRegion = {
    index: number;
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
    emptyMessage: string;
};

export function GraphView({ result, emptyMessage }: Props) {
    const [zoom, setZoom] = useState(minZoom);
    const [fitToPane, setFitToPane] = useState(false);
    const [viewBoxSize, setViewBoxSize] = useState({ width: 0, height: 0 });
    const [regions, setRegions] = useState<GraphRegion[]>([]);
    const [focusedRegion, setFocusedRegion] = useState("all");
    const viewportRef = useRef<HTMLDivElement>(null);
    const canvasRef = useRef<HTMLDivElement>(null);
    const originalViewBoxRef = useRef("");
    const cleanMarkup = useMemo(
        () => ({ __html: result ? sanitizeSvg(result.svg) : "" }),
        [result],
    );
    const dependencies = result?.dependencies;
    const {
        layer,
        setLayer,
        selection,
        setSelection,
        toggleSelection,
        showAll,
        toggleShowAll,
    } = useControlDependencies(dependencies, canvasRef);
    const dependencyDisplay = showAll ? "all" : selection ? "selected" : "none";

    useEffect(() => {
        setZoom(minZoom);
        setFocusedRegion("all");
        setFitToPane(false);

        const svg = canvasRef.current?.querySelector("svg");
        if (!svg) {
            originalViewBoxRef.current = "";
            setViewBoxSize(getViewBoxSize(""));
            setRegions([]);
            return;
        }

        originalViewBoxRef.current = svg.getAttribute("viewBox") ?? "";
        setViewBoxSize(getViewBoxSize(originalViewBoxRef.current));
        const nextRegions = Array.from(
            svg.querySelectorAll<SVGGElement>("g.cluster"),
        ).map((cluster, index) => ({
            index,
            label:
                cluster.querySelector("text")?.textContent?.trim() ||
                `Graph ${index + 1}`,
        }));
        setRegions(nextRegions);
    }, [cleanMarkup, result?.renderId]);

    const changeZoom = useCallback((delta: number) => {
        setZoom((current) =>
            Math.min(maxZoom, Math.max(minZoom, current + delta)),
        );
    }, []);

    const focusRegion = useCallback((value: string, fit = false) => {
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
            setZoom(minZoom);
            setFitToPane(fit);
            setViewBoxSize(getViewBoxSize(originalViewBox));
            viewportRef.current?.scrollTo?.({ left: 0, top: 0 });
            return;
        }

        const index = Number(value);
        const cluster = svg.querySelectorAll<SVGGElement>("g.cluster")[index];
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
        setZoom(minZoom);
        setFitToPane(false);
        setViewBoxSize({ width, height });
        viewportRef.current?.scrollTo?.({ left: 0, top: 0 });
    }, []);

    const focusRegionAtPoint = useCallback(
        (clientX: number, clientY: number) => {
            const svg = canvasRef.current?.querySelector("svg");
            if (!svg) return;

            const matchingRegion = Array.from(
                svg.querySelectorAll<SVGGElement>("g.cluster"),
            )
                .map((cluster, index) => ({
                    index,
                    bounds: cluster.getBoundingClientRect(),
                }))
                .filter(
                    ({ bounds }) =>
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
            if (!event.ctrlKey && !event.metaKey) return;
            event.preventDefault();
            changeZoom(event.deltaY < 0 ? zoomStep : -zoomStep);
        };
        viewport.addEventListener("wheel", onWheel, { passive: false });
        return () => viewport.removeEventListener("wheel", onWheel);
    }, [changeZoom, result?.renderId]);

    if (!result) {
        return <div className="graph-empty">{emptyMessage}</div>;
    }

    return (
        <div
            className="graph-view"
            data-testid="analysis-graph"
            onKeyDown={(event) => {
                const target = dependencyTarget(event.target);
                if (
                    target &&
                    !event.ctrlKey &&
                    !event.metaKey &&
                    (event.key === "Enter" || event.key === " ")
                ) {
                    event.preventDefault();
                    toggleSelection(target.id);
                    return;
                }
                if (
                    event.key === "Escape" &&
                    (focusedRegion !== "all" || selection) &&
                    event.target instanceof Element &&
                    event.target.closest(".graph-viewport")
                ) {
                    event.preventDefault();
                    setSelection(null);
                    if (focusedRegion !== "all") focusRegion("all");
                    return;
                }
                if (!event.ctrlKey && !event.metaKey) return;
                const direction = getZoomDirection(event);
                if (direction === 0) return;
                event.preventDefault();
                changeZoom(direction * zoomStep);
            }}
        >
            <div
                className="graph-controls"
                aria-label="Graph zoom"
                title="Ctrl/⌘ + mouse wheel or +/-"
            >
                {dependencies && (
                    <div
                        className="graph-layer-controls"
                        role="group"
                        aria-label="Graph layers"
                    >
                        {graphLayers.map((nextLayer) => (
                            <button
                                key={nextLayer}
                                type="button"
                                aria-pressed={layer === nextLayer}
                                onClick={() => setLayer(nextLayer)}
                            >
                                {nextLayer}
                            </button>
                        ))}
                        <button
                            type="button"
                            aria-pressed={showAll}
                            disabled={!dependencies.length || layer === "CFG"}
                            onClick={toggleShowAll}
                        >
                            Show all dependencies
                        </button>
                        <button
                            type="button"
                            disabled={!selection}
                            onClick={() => setSelection(null)}
                        >
                            Clear selection
                        </button>
                    </div>
                )}
                {regions.length > 1 && (
                    <select
                        className="graph-focus-select"
                        aria-label="Focused function graph"
                        value={focusedRegion}
                        onChange={(event) => focusRegion(event.target.value)}
                    >
                        <option value="all">All graphs</option>
                        {regions.map((region) => (
                            <option key={region.index} value={region.index}>
                                {region.label}
                            </option>
                        ))}
                    </select>
                )}
                <button
                    type="button"
                    aria-label="Zoom out"
                    disabled={zoom <= minZoom}
                    onClick={() => changeZoom(-zoomStep)}
                >
                    −
                </button>
                <output aria-label="Graph zoom">
                    {Math.round(zoom * 100)}%
                </output>
                <button
                    type="button"
                    aria-label="Zoom in"
                    disabled={zoom >= maxZoom}
                    onClick={() => changeZoom(zoomStep)}
                >
                    +
                </button>
                <button
                    type="button"
                    className="graph-fit-button"
                    disabled={fitToPane && zoom === minZoom}
                    onClick={() => focusRegion("all", true)}
                >
                    Fit
                </button>
            </div>
            <div
                ref={viewportRef}
                className="graph-viewport"
                data-testid="graph-viewport"
                tabIndex={0}
                aria-label="Graph viewport. Double-click a function graph to focus it. Press Escape to show all graphs."
                onPointerDown={(event) => {
                    if (!dependencyTarget(event.target)) {
                        event.currentTarget.focus({ preventScroll: true });
                    }
                }}
                onClick={(event) => {
                    const target = dependencyTarget(event.target);
                    if (target) toggleSelection(target.id);
                    else setSelection(null);
                }}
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
                        minWidth: fitToPane
                            ? undefined
                            : viewBoxSize.width * zoom,
                        minHeight: fitToPane
                            ? undefined
                            : viewBoxSize.height * zoom,
                    }}
                    dangerouslySetInnerHTML={cleanMarkup}
                />
            </div>
        </div>
    );
}

function getViewBoxSize(viewBox: string) {
    const [, , width = 0, height = 0] = viewBox
        .trim()
        .split(/[\s,]+/)
        .map(Number);
    return {
        width: Number.isFinite(width) && width > 0 ? width : 0,
        height: Number.isFinite(height) && height > 0 ? height : 0,
    };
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
