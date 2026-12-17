export type SourceRange = {
    start: number;
    end: number;
};

export type GraphSourceNode = {
    id: string;
    range?: SourceRange;
    detail?: string;
};

export type LayoutResult = {
    renderId: number;
    svg: string;
    sourceNodes?: readonly GraphSourceNode[];
};
