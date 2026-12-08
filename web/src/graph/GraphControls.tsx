import { useEffect, useId, useRef } from "react";
import type { GraphLayer } from "./useControlDependencies";

type Props = {
    regionLabels: readonly string[];
    focusedRegion: string;
    onFocusRegion: (region: string) => void;
    layer?: GraphLayer;
    onToggleDependencies: () => void;
    onToggleDependenciesOnly: () => void;
    helpOpen: boolean;
    onHelpChange: (open: boolean) => void;
    zoomPercent: number;
    canZoomIn: boolean;
    canZoomOut: boolean;
    onZoomIn: () => void;
    onZoomOut: () => void;
    onFit: () => void;
};

export function GraphControls({
    regionLabels,
    focusedRegion,
    onFocusRegion,
    layer,
    onToggleDependencies,
    onToggleDependenciesOnly,
    helpOpen,
    onHelpChange,
    zoomPercent,
    canZoomIn,
    canZoomOut,
    onZoomIn,
    onZoomOut,
    onFit,
}: Props) {
    const helpId = useId();
    const helpRef = useRef<HTMLDivElement>(null);

    useEffect(() => {
        if (!helpOpen) return;

        const closeOnOutsidePress = (event: PointerEvent) => {
            if (
                event.target instanceof Node &&
                !helpRef.current?.contains(event.target)
            )
                onHelpChange(false);
        };
        const closeOnEscape = (event: KeyboardEvent) => {
            if (event.key !== "Escape" || event.defaultPrevented) return;
            event.preventDefault();
            onHelpChange(false);
            if (helpRef.current?.contains(document.activeElement))
                helpRef.current.querySelector("button")?.focus();
        };

        document.addEventListener("pointerdown", closeOnOutsidePress, true);
        document.addEventListener("keydown", closeOnEscape, true);
        return () => {
            document.removeEventListener(
                "pointerdown",
                closeOnOutsidePress,
                true,
            );
            document.removeEventListener("keydown", closeOnEscape, true);
        };
    }, [helpOpen, onHelpChange]);

    return (
        <div
            className="graph-controls"
            role="group"
            aria-label="Graph controls"
        >
            {regionLabels.length > 1 && (
                <select
                    className="graph-focus-select"
                    aria-label="Focused function graph"
                    value={focusedRegion}
                    onChange={(event) => onFocusRegion(event.target.value)}
                >
                    <option value="all">All functions</option>
                    {regionLabels.map((label, index) => (
                        <option key={index} value={index}>
                            {label}
                        </option>
                    ))}
                </select>
            )}
            {layer && (
                <div
                    className="graph-layer-controls"
                    role="group"
                    aria-label="Control dependencies"
                >
                    <button
                        type="button"
                        aria-pressed={layer === "Both"}
                        aria-keyshortcuts="D"
                        title="Toggle the dependency overlay (D)"
                        onClick={onToggleDependencies}
                    >
                        Dependencies
                    </button>
                    <button
                        type="button"
                        aria-pressed={layer === "CDG"}
                        aria-keyshortcuts="Shift+D"
                        title="Toggle the CDG-only view (Shift+D)"
                        onClick={onToggleDependenciesOnly}
                    >
                        CDG only
                    </button>
                </div>
            )}
            <div
                className="graph-zoom-controls"
                role="group"
                aria-label="Zoom controls"
            >
                <button
                    type="button"
                    aria-label="Zoom out"
                    disabled={!canZoomOut}
                    onClick={onZoomOut}
                >
                    −
                </button>
                <output aria-label="Graph zoom">{zoomPercent}%</output>
                <button
                    type="button"
                    aria-label="Zoom in"
                    disabled={!canZoomIn}
                    onClick={onZoomIn}
                >
                    +
                </button>
                <button
                    type="button"
                    className="graph-fit-button"
                    aria-keyshortcuts="F"
                    title="Fit current view (F)"
                    disabled={!canZoomOut}
                    onClick={onFit}
                >
                    Fit
                </button>
            </div>
            <div className="graph-shortcuts" ref={helpRef}>
                <button
                    type="button"
                    aria-label="Keyboard shortcuts"
                    aria-controls={helpId}
                    aria-expanded={helpOpen}
                    aria-keyshortcuts="?"
                    title="Keyboard shortcuts (?)"
                    onClick={() => onHelpChange(!helpOpen)}
                >
                    ?
                </button>
                <div className="graph-popover" id={helpId} hidden={!helpOpen}>
                    <p>
                        Click the graph background or tab to the graph to use
                        its shortcuts.
                    </p>
                    <dl>
                        <dt>
                            <kbd>Ctrl/⌘ + Enter</kbd>
                        </dt>
                        <dd>Build</dd>
                        {layer && (
                            <>
                                <dt>
                                    <kbd>D</kbd>
                                </dt>
                                <dd>Toggle dependencies</dd>
                                <dt>
                                    <kbd>Shift+D</kbd>
                                </dt>
                                <dd>Toggle CDG-only view</dd>
                            </>
                        )}
                        <dt>
                            <kbd>F</kbd>
                        </dt>
                        <dd>Fit current view</dd>
                        <dt>
                            <kbd>Shift+F</kbd>
                        </dt>
                        <dd>Fit all functions</dd>
                        <dt>
                            <kbd>?</kbd>
                        </dt>
                        <dd>Toggle keyboard shortcuts</dd>
                        <dt>
                            <kbd>+</kbd> / <kbd>−</kbd>
                        </dt>
                        <dd>Zoom</dd>
                        <dt>
                            <kbd>Esc</kbd>
                        </dt>
                        <dd>Clear selection, then show all functions</dd>
                    </dl>
                </div>
            </div>
        </div>
    );
}
