import {
    useCallback,
    useLayoutEffect,
    useRef,
    useState,
    type RefObject,
    type UIEvent,
} from "react";

export const minZoom = 1;
export const maxZoom = 8;
const zoomStep = 0.25;
type Point = { x: number; y: number };

export function useGraphZoom(
    viewportRef: RefObject<HTMLDivElement | null>,
    canvasRef: RefObject<HTMLDivElement | null>,
    renderId: number | undefined,
) {
    const [zoom, setZoom] = useState(minZoom);
    const anchor = useRef<Point | null>(null);
    const scroll = useRef<Point>({ x: 0, y: 0 });

    useLayoutEffect(() => {
        const viewport = viewportRef.current;
        if (renderId === undefined || !viewport) return;
        viewport.scrollLeft = scroll.current.x;
        viewport.scrollTop = scroll.current.y;
    }, [renderId, viewportRef]);

    const onScroll = (event: UIEvent<HTMLDivElement>) => {
        const viewport = event.currentTarget;
        scroll.current = { x: viewport.scrollLeft, y: viewport.scrollTop };
    };

    const changeZoom = useCallback(
        (direction: -1 | 1) => {
            const viewport = viewportRef.current;
            const matrix = canvasRef.current
                ?.querySelector("svg")
                ?.getScreenCTM?.();
            anchor.current =
                viewport && matrix
                    ? pointInGraph(viewportCenter(viewport), matrix)
                    : null;
            setZoom((current) =>
                Math.min(
                    maxZoom,
                    Math.max(minZoom, current + direction * zoomStep),
                ),
            );
        },
        [canvasRef, viewportRef],
    );

    useLayoutEffect(() => {
        const point = anchor.current;
        anchor.current = null;
        if (!point) return;
        const viewport = viewportRef.current;
        const matrix = canvasRef.current
            ?.querySelector("svg")
            ?.getScreenCTM?.();
        if (!viewport || !matrix) return;

        const center = viewportCenter(viewport);
        viewport.scrollLeft +=
            matrix.a * point.x + matrix.c * point.y + matrix.e - center.x;
        viewport.scrollTop +=
            matrix.b * point.x + matrix.d * point.y + matrix.f - center.y;
        scroll.current = { x: viewport.scrollLeft, y: viewport.scrollTop };
    }, [canvasRef, viewportRef, zoom]);

    const fit = useCallback(() => {
        anchor.current = null;
        scroll.current = { x: 0, y: 0 };
        setZoom(minZoom);
        const viewport = viewportRef.current;
        if (viewport) {
            viewport.scrollLeft = 0;
            viewport.scrollTop = 0;
        }
    }, [viewportRef]);

    return { zoom, changeZoom, fit, onScroll };
}

function pointInGraph(point: Point, matrix: DOMMatrix): Point | null {
    const { a, b, c, d, e, f } = matrix;
    const determinant = a * d - b * c;
    if (!determinant) return null;
    const x = point.x - e;
    const y = point.y - f;
    return {
        x: (d * x - c * y) / determinant,
        y: (a * y - b * x) / determinant,
    };
}

function viewportCenter(viewport: HTMLDivElement) {
    const bounds = viewport.getBoundingClientRect();
    return {
        x: bounds.x + viewport.clientLeft + viewport.clientWidth / 2,
        y: bounds.y + viewport.clientTop + viewport.clientHeight / 2,
    };
}
