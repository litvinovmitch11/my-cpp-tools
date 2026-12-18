import {
    useCallback,
    useEffect,
    useMemo,
    useState,
    type CSSProperties,
} from "react";
import { SplitPane } from "./SplitPane";
import { Editor } from "./editor/Editor";
import { analysisKinds, type AnalysisKind } from "./api/analysis";
import { GraphView } from "./graph/GraphView";
import { mapSourceNodes, nodesAtOffset } from "./graph/sourceMapping";
import {
    useAnalysisGraph,
    type AnalysisGraphStatus,
} from "./graph/useAnalysisGraph";
import { getZoomDirection } from "./keyboard/zoom";

import { INITIAL_CODE } from "./examples/demo";
import { examples } from "./examples/examples";

const minEditorFontSize = 11;
const maxEditorFontSize = 22;
const minDiagnosticsFontSize = 11;
const maxDiagnosticsFontSize = 24;

type SourceSelection = { renderId: number } & (
    { nodeId: string } | { offset: number }
);

export function App() {
    const [code, setCode] = useState(INITIAL_CODE);
    const [exampleId, setExampleId] = useState("");
    const [editorFontSize, setEditorFontSize] = useState(15);
    const [diagnosticsFontSize, setDiagnosticsFontSize] = useState(13);
    const [selection, setSelection] = useState<SourceSelection | null>(null);
    const {
        kind,
        selectKind,
        status,
        result,
        error,
        build,
        invalidate,
        restart,
    } = useAnalysisGraph();
    const selectedExample = examples.find(({ id }) => id === exampleId);
    const exampleEdited = selectedExample && selectedExample.code !== code;

    const sourceNodes = useMemo(
        () => result?.sourceNodes && mapSourceNodes(code, result.sourceNodes),
        [code, result],
    );
    const activeSelection =
        selection?.renderId === result?.renderId ? selection : null;
    const selectedNode =
        activeSelection && "nodeId" in activeSelection
            ? activeSelection.nodeId
            : undefined;
    const highlightedNodes = useMemo(() => {
        if (selectedNode) return new Set([selectedNode]);
        if (sourceNodes && activeSelection && "offset" in activeSelection)
            return nodesAtOffset(sourceNodes, activeSelection.offset);
        return undefined;
    }, [activeSelection, selectedNode, sourceNodes]);
    const editorHighlight = selectedNode
        ? sourceNodes?.get(selectedNode)
        : undefined;

    const replaceSource = useCallback(
        (next: string) => {
            if (next === code) return;
            invalidate();
            setCode(next);
        },
        [code, invalidate],
    );
    const selectSourceOffset = useCallback(
        (offset: number) => {
            if (result) setSelection({ renderId: result.renderId, offset });
        },
        [result],
    );
    const selectGraphNode = useCallback(
        (nodeId: string | null) => {
            setSelection(
                nodeId && result ? { renderId: result.renderId, nodeId } : null,
            );
        },
        [result],
    );

    const buttonLabel = getButtonLabel(status, kind);
    const kindLabel = getKindLabel(kind);

    const changeEditorFontSize = useCallback((delta: number) => {
        setEditorFontSize((current) =>
            clamp(current + delta, minEditorFontSize, maxEditorFontSize),
        );
    }, []);
    const changeDiagnosticsFontSize = useCallback((delta: number) => {
        setDiagnosticsFontSize((current) =>
            clamp(
                current + delta,
                minDiagnosticsFontSize,
                maxDiagnosticsFontSize,
            ),
        );
    }, []);

    useEffect(() => {
        const onKeyDown = (event: KeyboardEvent) => {
            if (event.ctrlKey || event.metaKey) {
                const direction = getZoomDirection(event);
                const activeElement = document.activeElement;
                if (
                    direction !== 0 &&
                    activeElement?.closest('[data-font-target="editor"]')
                ) {
                    event.preventDefault();
                    changeEditorFontSize(direction);
                    return;
                }
                if (
                    direction !== 0 &&
                    activeElement?.closest('[data-font-target="diagnostics"]')
                ) {
                    event.preventDefault();
                    changeDiagnosticsFontSize(direction);
                    return;
                }
            }
            if (
                event.key === "Enter" &&
                (event.ctrlKey || event.metaKey) &&
                status === "ready"
            ) {
                event.preventDefault();
                void build(code);
            }
        };

        window.addEventListener("keydown", onKeyDown, { capture: true });
        return () =>
            window.removeEventListener("keydown", onKeyDown, {
                capture: true,
            });
    }, [build, changeDiagnosticsFontSize, changeEditorFontSize, code, status]);

    return (
        <div className="app">
            <div className="toolbar">
                <button
                    type="button"
                    className="title"
                    aria-label="my-cpp-tools — reload start screen"
                    title="Reload start screen"
                    onClick={() => window.location.reload()}
                >
                    my-cpp-tools
                </button>
                <fieldset
                    className="analysis-selector"
                    disabled={status !== "ready"}
                >
                    <legend>Analysis</legend>
                    {analysisKinds.map((analysisKind) => (
                        <AnalysisOption
                            key={analysisKind}
                            kind={analysisKind}
                            selectedKind={kind}
                            onSelect={selectKind}
                        />
                    ))}
                </fieldset>
                <button
                    className="primary"
                    onClick={() => void build(code)}
                    disabled={status !== "ready"}
                    aria-keyshortcuts="Control+Enter Meta+Enter"
                    title="Ctrl/⌘ + Enter"
                >
                    {buttonLabel}
                </button>
                <span className="shortcut" aria-hidden="true">
                    Ctrl/⌘ + Enter
                </span>
                {status === "worker-error" && (
                    <button onClick={restart}>Retry initialization</button>
                )}
            </div>

            <SplitPane>
                <div className="pane" data-font-target="editor">
                    <div className="pane-header pane-header-with-controls">
                        <span>Source</span>
                        <div className="source-example-controls">
                            <select
                                className="source-example-select"
                                aria-label="Load example"
                                value={exampleId}
                                onChange={(event) => {
                                    const example = examples.find(
                                        ({ id }) => id === event.target.value,
                                    );
                                    if (!example) return;
                                    setExampleId(example.id);
                                    replaceSource(example.code);
                                }}
                            >
                                <option value="" disabled>
                                    Load example…
                                </option>
                                {examples.map(({ id, label }) => (
                                    <option key={id} value={id}>
                                        {id === exampleId && exampleEdited
                                            ? `${label} (edited)`
                                            : label}
                                    </option>
                                ))}
                            </select>
                            {selectedExample && (
                                <button
                                    className="source-example-reset"
                                    type="button"
                                    disabled={!exampleEdited}
                                    onClick={() =>
                                        replaceSource(selectedExample.code)
                                    }
                                >
                                    Reset example
                                </button>
                            )}
                        </div>
                        <FontSizeControls
                            label="Editor font size"
                            outputLabel="Font size"
                            value={editorFontSize}
                            minimum={minEditorFontSize}
                            maximum={maxEditorFontSize}
                            onChange={changeEditorFontSize}
                        />
                    </div>
                    <div
                        className="pane-body editor-host"
                        data-testid="source-editor"
                    >
                        <Editor
                            value={code}
                            onChange={replaceSource}
                            fontSize={editorFontSize}
                            highlight={editorHighlight}
                            onCursorOffset={selectSourceOffset}
                        />
                    </div>
                </div>

                <div
                    className="pane"
                    data-font-target={error ? "diagnostics" : undefined}
                >
                    <div className="pane-header pane-header-with-controls">
                        <span>{kindLabel} graph</span>
                        {error && (
                            <FontSizeControls
                                label="Diagnostics font size"
                                outputLabel="Diagnostics font size"
                                value={diagnosticsFontSize}
                                minimum={minDiagnosticsFontSize}
                                maximum={maxDiagnosticsFontSize}
                                onChange={changeDiagnosticsFontSize}
                            />
                        )}
                    </div>
                    <div className="pane-body graph-pane">
                        {error && (
                            <div
                                className="error-panel"
                                role="alert"
                                tabIndex={0}
                                data-testid="analysis-error"
                                style={
                                    {
                                        "--diagnostics-font-size": `${diagnosticsFontSize}px`,
                                    } as CSSProperties
                                }
                                onPointerDown={(event) =>
                                    event.currentTarget.focus({
                                        preventScroll: true,
                                    })
                                }
                            >
                                <strong>{error.message}</strong>
                                {error.diagnostics && (
                                    <pre>{error.diagnostics}</pre>
                                )}
                            </div>
                        )}
                        <GraphView
                            key={kind}
                            result={error ? null : result}
                            emptyMessage={
                                error
                                    ? undefined
                                    : getEmptyMessage(status, kind)
                            }
                            highlightedNodes={highlightedNodes}
                            revealHighlightedNode={!selectedNode}
                            onSelectNode={selectGraphNode}
                        />
                    </div>
                </div>
            </SplitPane>
        </div>
    );
}

type FontSizeControlsProps = {
    label: string;
    outputLabel: string;
    value: number;
    minimum: number;
    maximum: number;
    onChange: (delta: number) => void;
};

function FontSizeControls({
    label,
    outputLabel,
    value,
    minimum,
    maximum,
    onChange,
}: FontSizeControlsProps) {
    return (
        <div className="font-size-controls" aria-label={label}>
            <button
                type="button"
                aria-label={`Decrease ${label.toLowerCase()}`}
                disabled={value <= minimum}
                onClick={() => onChange(-1)}
            >
                A−
            </button>
            <output aria-label={outputLabel}>{value}px</output>
            <button
                type="button"
                aria-label={`Increase ${label.toLowerCase()}`}
                disabled={value >= maximum}
                onClick={() => onChange(1)}
            >
                A+
            </button>
        </div>
    );
}

type AnalysisOptionProps = {
    kind: AnalysisKind;
    selectedKind: AnalysisKind;
    onSelect: (kind: AnalysisKind) => void;
};

function AnalysisOption({ kind, selectedKind, onSelect }: AnalysisOptionProps) {
    const label = getKindLabel(kind);
    return (
        <label className="analysis-option">
            <input
                type="radio"
                name="analysis-kind"
                value={kind}
                checked={selectedKind === kind}
                onChange={() => onSelect(kind)}
            />
            <span>{label}</span>
        </label>
    );
}

function getKindLabel(kind: AnalysisKind) {
    return kind.toUpperCase();
}

function getButtonLabel(status: AnalysisGraphStatus, kind: AnalysisKind) {
    const label = getKindLabel(kind);
    switch (status) {
        case "initializing":
            return "Loading Graphviz…";
        case "building":
            return `Building ${label}…`;
        case "rendering":
            return "Rendering graph…";
        default:
            return "Build";
    }
}

function getEmptyMessage(status: AnalysisGraphStatus, kind: AnalysisKind) {
    const label = getKindLabel(kind);
    if (status === "building") return `The backend is building the ${label}…`;
    if (status === "rendering") return "Graphviz is rendering the graph…";
    return `Select Build to view the ${label}`;
}

function clamp(value: number, minimum: number, maximum: number) {
    return Math.min(maximum, Math.max(minimum, value));
}
