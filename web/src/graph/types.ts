export type ControlDependency = {
    id: string;
    controller: string;
    dependent: string;
    branch: string;
};

export type LayoutResult = {
    renderId: number;
    svg: string;
    dependencies?: readonly ControlDependency[];
};
