import type { KeyboardEvent } from "react";
import type { GraphLayer } from "./useControlDependencies";

type Props = {
    regionLabels: readonly string[];
    focusedRegion: string;
    onFocusRegion: (region: string) => void;
    layer?: GraphLayer;
    onToggleDependencies: () => void;
    onToggleDependenciesOnly: () => void;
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
    zoomPercent,
    canZoomIn,
    canZoomOut,
    onZoomIn,
    onZoomOut,
    onFit,
}: Props) {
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
                    className="graph-dependency-controls"
                    role="group"
                    aria-label="Control dependencies"
                >
                    <button
                        type="button"
                        aria-pressed={layer !== "CFG"}
                        aria-keyshortcuts="D"
                        title="Toggle control dependencies (D)"
                        onClick={onToggleDependencies}
                    >
                        Dependencies
                    </button>
                    <details
                        className="graph-disclosure"
                        name="graph-controls-menu"
                        onKeyDown={closeOnEscape}
                    >
                        <summary
                            aria-label="Dependency view"
                            title="Dependency view"
                        >
                            ▾
                        </summary>
                        <div className="graph-popover">
                            <button
                                type="button"
                                aria-pressed={layer === "CDG"}
                                onClick={(event) => {
                                    onToggleDependenciesOnly();
                                    closeDisclosure(
                                        event.currentTarget.closest("details"),
                                    );
                                }}
                            >
                                Dependencies only
                            </button>
                        </div>
                    </details>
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
            <details
                className="graph-disclosure graph-shortcuts"
                name="graph-controls-menu"
                onKeyDown={closeOnEscape}
            >
                <summary
                    aria-label="Keyboard shortcuts"
                    title="Keyboard shortcuts"
                >
                    ?
                </summary>
                <div className="graph-popover">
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
                            </>
                        )}
                        <dt>
                            <kbd>F</kbd>
                        </dt>
                        <dd>Fit current view</dd>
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
            </details>
        </div>
    );
}

function closeOnEscape(event: KeyboardEvent<HTMLDetailsElement>) {
    if (event.key !== "Escape" || !event.currentTarget.open) return;
    event.preventDefault();
    closeDisclosure(event.currentTarget);
}

function closeDisclosure(disclosure: HTMLDetailsElement | null) {
    if (!disclosure) return;
    disclosure.open = false;
    disclosure.querySelector("summary")?.focus();
}
