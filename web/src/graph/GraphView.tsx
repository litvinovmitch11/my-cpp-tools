import {
    useCallback,
    useEffect,
    useLayoutEffect,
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
import { maxZoom, minZoom, useGraphZoom } from "./useGraphZoom";

type GraphRegion = {
    id: string;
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
    const svg = result?.svg;
    const cleanMarkup = useMemo(
        () => ({ __html: svg ? sanitizeSvg(svg) : "" }),
        [svg],
    );
    useGraphSourceNodes(
        canvasRef,
        result?.sourceNodes,
        svg,
        highlightedNodes,
        revealHighlightedNode,
    );
    const focusedFunction = regions.find(
        ({ id }) => id === focusedRegion,
    )?.functionIndex;

    const activateTarget = (target: EventTarget | null) => {
        onSelectNode?.(sourceNodeTarget(target)?.id ?? null);
    };

    useLayoutEffect(() => {
        setFocusedRegion("all");
        setHelpOpen(false);
    }, [result?.renderId]);

    useLayoutEffect(() => {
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
            id: regionId(cluster, index),
            functionIndex: graphFunctionIndex(cluster.id),
            label:
                cluster.querySelector("text")?.textContent?.trim() ||
                `Graph ${index + 1}`,
        }));
        setRegions(nextRegions);
    }, [cleanMarkup, result?.renderId]);

    useLayoutEffect(() => {
        const svg = canvasRef.current?.querySelector("svg");
        if (!svg) return;
        applyRegionViewBox(svg, focusedRegion, originalViewBoxRef.current);
        for (const group of svg.querySelectorAll("g.cluster, g.node, g.edge")) {
            const owner = graphFunctionIndex(group.id);
            group.toggleAttribute(
                "data-function-hidden",
                focusedFunction !== undefined &&
                    owner !== undefined &&
                    owner !== focusedFunction,
            );
        }
    }, [cleanMarkup, focusedFunction, focusedRegion]);

    const focusRegion = useCallback(
        (value: string) => {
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
                    region: regionId(cluster, index),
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

            focusRegion(matchingRegion?.region ?? "all");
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
                    if (sourceNodeTarget(event.target)) {
                        event.preventDefault();
                        activateTarget(event.target);
                    }
                    return;
                case "escape":
                    if (highlightedNodes?.size) {
                        event.preventDefault();
                        onSelectNode?.(null);
                    } else if (focusedRegion !== "all") {
                        event.preventDefault();
                        focusRegion("all");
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
                regions={regions}
                focusedRegion={focusedRegion}
                onFocusRegion={focusRegion}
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
                    if (!sourceNodeTarget(event.target)) {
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

function applyRegionViewBox(
    svg: SVGSVGElement,
    region: string,
    original: string,
) {
    if (region === "all") {
        if (original) svg.setAttribute("viewBox", original);
        else svg.removeAttribute("viewBox");
        return;
    }

    const cluster = Array.from(
        svg.querySelectorAll<SVGGElement>("g.cluster"),
    ).find((element, index) => regionId(element, index) === region);
    if (!cluster) return;
    const bounds = boundsInRootCoordinates(svg, cluster);
    const padding = Math.max(12, Math.min(bounds.width, bounds.height) * 0.08);
    svg.setAttribute(
        "viewBox",
        `${bounds.x - padding} ${bounds.y - padding} ${bounds.width + padding * 2} ${bounds.height + padding * 2}`,
    );
}

function regionId(cluster: SVGGElement, index: number) {
    return graphFunctionIndex(cluster.id) ?? `region-${index}`;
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
