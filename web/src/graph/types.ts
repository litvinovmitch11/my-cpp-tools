export type ControlDependency = {
    id: string;
    controller: string;
    dependent: string;
    branch: string;
    outcome?: string;
    sharesBranch?: boolean;
};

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
    dependencies?: readonly ControlDependency[];
    sourceNodes?: readonly GraphSourceNode[];
};
