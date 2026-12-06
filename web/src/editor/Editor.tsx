import { lazy, Suspense, useEffect, useState } from "react";
import type { editor, IPosition } from "monaco-editor";
import type { SourceRange } from "../graph/types";

const MonacoEditor = lazy(async () => {
    const [, editorModule] = await Promise.all([
        import("./monaco"),
        import("@monaco-editor/react"),
    ]);
    return { default: editorModule.default };
});

type Props = {
    value: string;
    onChange: (next: string) => void;
    fontSize: number;
    highlight?: SourceRange;
    onCursorOffset: (offset: number) => void;
};

export function Editor({
    value,
    onChange,
    fontSize,
    highlight,
    onCursorOffset,
}: Props) {
    const [instance, setInstance] = useState<editor.IStandaloneCodeEditor>();

    useEffect(() => {
        if (!instance) return;
        const reportPosition = (position: IPosition) => {
            const model = instance.getModel();
            if (model) onCursorOffset(model.getOffsetAt(position));
        };
        const cursor = instance.onDidChangeCursorPosition(({ position }) =>
            reportPosition(position),
        );
        const pointer = instance.onMouseDown(({ target }) => {
            if (target.position) reportPosition(target.position);
        });
        return () => {
            cursor.dispose();
            pointer.dispose();
        };
    }, [instance, onCursorOffset]);

    useEffect(() => {
        const model = instance?.getModel();
        if (!instance || !model || !highlight || model.getValue() !== value)
            return;

        const start = model.getPositionAt(highlight.start);
        const end = model.getPositionAt(highlight.end);
        const range = {
            startLineNumber: start.lineNumber,
            startColumn: start.column,
            endLineNumber: end.lineNumber,
            endColumn: end.column,
        };
        const decorations = instance.createDecorationsCollection([
            { range, options: { inlineClassName: "source-range-highlight" } },
        ]);
        instance.revealRangeInCenterIfOutsideViewport(range);
        return () => decorations.clear();
    }, [highlight, instance, value]);

    return (
        <Suspense
            fallback={<div className="editor-loading">Loading editor…</div>}
        >
            <MonacoEditor
                height="100%"
                defaultLanguage="cpp"
                theme="vs-dark"
                value={value}
                onMount={setInstance}
                onChange={(next) => onChange(next ?? "")}
                options={{
                    automaticLayout: true,
                    fixedOverflowWidgets: true,
                    minimap: { enabled: false },
                    fontSize,
                    lineHeight: Math.round(fontSize * 1.5),
                    scrollBeyondLastLine: false,
                    renderLineHighlight: "line",
                    padding: { top: 8 },
                    fontFamily: "JetBrains Mono, Consolas, Menlo, monospace",
                    fontLigatures: true,
                }}
            />
        </Suspense>
    );
}
