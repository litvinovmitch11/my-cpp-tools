import {
    useRef,
    useState,
    useSyncExternalStore,
    type CSSProperties,
    type KeyboardEvent,
    type PointerEvent,
    type ReactNode,
} from "react";

const narrowScreen = "(max-width: 560px)";
const minShare = 28;
const maxShare = 100 - minShare;
const equalShare = 50;

type Layout = "split" | "source" | "graph";

export function SplitPane({
    children: [source, graph],
}: {
    children: [ReactNode, ReactNode];
}) {
    const [layout, setLayout] = useState<Layout>("split");
    const [sourceShare, setSourceShare] = useState(equalShare);
    const stacked = useSyncExternalStore(subscribeToScreen, isNarrowScreen);
    const rootRef = useRef<HTMLDivElement>(null);
    const drag = useRef<{ pointerId: number; offset: number } | null>(null);

    const startDrag = (event: PointerEvent<HTMLDivElement>) => {
        if (layout !== "split" || event.button !== 0 || drag.current) return;
        const handle = event.currentTarget;
        const bounds = handle.getBoundingClientRect();
        drag.current = {
            pointerId: event.pointerId,
            offset: stacked
                ? event.clientY - bounds.y
                : event.clientX - bounds.x,
        };
        event.preventDefault();
        handle.focus({ preventScroll: true });
        handle.setPointerCapture(event.pointerId);
    };

    const resize = (event: PointerEvent<HTMLDivElement>) => {
        if (!drag.current || drag.current.pointerId !== event.pointerId) return;
        const root = rootRef.current?.getBoundingClientRect();
        if (!root) return;
        const handle = event.currentTarget.getBoundingClientRect();
        const position = stacked
            ? event.clientY - root.y
            : event.clientX - root.x;
        const space = stacked
            ? root.height - handle.height
            : root.width - handle.width;
        if (space > 0)
            setSourceShare(
                clampShare(((position - drag.current.offset) / space) * 100),
            );
    };

    const endDrag = (event: PointerEvent<HTMLDivElement>) => {
        if (drag.current?.pointerId === event.pointerId) drag.current = null;
    };

    const resizeWithKeyboard = (event: KeyboardEvent<HTMLDivElement>) => {
        const decrease = stacked ? "ArrowUp" : "ArrowLeft";
        const increase = stacked ? "ArrowDown" : "ArrowRight";
        if (event.key === decrease || event.key === increase) {
            event.preventDefault();
            const step = event.key === decrease ? -5 : 5;
            setSourceShare((share) => clampShare(share + step));
        } else if (event.key === "Enter") {
            event.preventDefault();
            setSourceShare(equalShare);
        }
    };

    return (
        <div
            ref={rootRef}
            className="split"
            data-layout={layout}
            style={
                {
                    "--source-share": `${sourceShare}fr`,
                    "--graph-share": `${100 - sourceShare}fr`,
                } as CSSProperties
            }
        >
            <div
                className="split-source"
                id="source-pane"
                hidden={layout === "graph"}
            >
                {source}
            </div>
            <div className="split-divider">
                {layout === "split" && (
                    <div
                        className="split-handle"
                        role="separator"
                        tabIndex={0}
                        aria-label="Resize source and graph"
                        aria-controls="source-pane"
                        aria-orientation={stacked ? "horizontal" : "vertical"}
                        aria-valuemin={minShare}
                        aria-valuemax={maxShare}
                        aria-valuenow={Math.round(sourceShare)}
                        title="Drag to resize. Double-click to reset."
                        onPointerDown={startDrag}
                        onPointerMove={resize}
                        onPointerUp={endDrag}
                        onPointerCancel={endDrag}
                        onLostPointerCapture={endDrag}
                        onKeyDown={resizeWithKeyboard}
                        onDoubleClick={() => setSourceShare(equalShare)}
                    />
                )}
                <div className="split-actions">
                    {layout !== "source" && (
                        <button
                            type="button"
                            aria-label={
                                layout === "split"
                                    ? "Show only graph"
                                    : "Restore split view"
                            }
                            title={
                                layout === "split"
                                    ? "Show only graph"
                                    : "Restore split view"
                            }
                            onClick={() =>
                                setLayout(
                                    layout === "split" ? "graph" : "split",
                                )
                            }
                        >
                            <span aria-hidden="true">
                                {layout === "split" ? "‹" : "›"}
                            </span>
                        </button>
                    )}
                    {layout !== "graph" && (
                        <button
                            type="button"
                            aria-label={
                                layout === "split"
                                    ? "Show only source"
                                    : "Restore split view"
                            }
                            title={
                                layout === "split"
                                    ? "Show only source"
                                    : "Restore split view"
                            }
                            onClick={() =>
                                setLayout(
                                    layout === "split" ? "source" : "split",
                                )
                            }
                        >
                            <span aria-hidden="true">
                                {layout === "split" ? "›" : "‹"}
                            </span>
                        </button>
                    )}
                </div>
            </div>
            <div
                className="split-graph"
                id="graph-pane"
                hidden={layout === "source"}
            >
                {graph}
            </div>
        </div>
    );
}

function clampShare(share: number) {
    return Math.min(maxShare, Math.max(minShare, share));
}

function isNarrowScreen() {
    return window.matchMedia?.(narrowScreen).matches ?? false;
}

function subscribeToScreen(onChange: () => void) {
    const query = window.matchMedia?.(narrowScreen);
    query?.addEventListener("change", onChange);
    return () => query?.removeEventListener("change", onChange);
}
