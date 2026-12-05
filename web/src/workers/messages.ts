import type { AnalysisKind } from "../api/analysis";
import type { LayoutResult } from "../graph/types";

export type WorkerRequest = {
    kind: "layout";
    renderId: number;
    analysis: AnalysisKind;
    dot: string;
};

export type WorkerResponse =
    | { kind: "ready" }
    | { kind: "init-error"; message: string }
    | ({ kind: "svg" } & LayoutResult)
    | { kind: "error"; renderId: number; message: string };
