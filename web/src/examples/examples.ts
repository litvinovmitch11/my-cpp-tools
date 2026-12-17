import basic from "../../../cpp/examples/basic.cpp?raw";
import branches from "../../../cpp/examples/branches.cpp?raw";
import cdgHierarchy from "../../../cpp/examples/cdg_hierarchy.cpp?raw";
import controlFlow from "../../../cpp/examples/control_flow.cpp?raw";
import exceptions from "../../../cpp/examples/exceptions_and_labels.cpp?raw";
import loops from "../../../cpp/examples/loops.cpp?raw";
import rangeFor from "../../../cpp/examples/range_for.cpp?raw";
import switchAndGoto from "../../../cpp/examples/switch_and_goto.cpp?raw";
import templates from "../../../cpp/examples/templates_and_methods.cpp?raw";

export const examples = [
    { id: "basic", label: "Basic", code: basic },
    { id: "branches", label: "Branches", code: branches },
    { id: "cdg_hierarchy", label: "CDG hierarchy", code: cdgHierarchy },
    { id: "control_flow", label: "Control flow", code: controlFlow },
    {
        id: "exceptions_and_labels",
        label: "Exceptions and labels",
        code: exceptions,
    },
    { id: "loops", label: "Loops", code: loops },
    { id: "range_for", label: "Range-based for", code: rangeFor },
    { id: "switch_and_goto", label: "Switch and goto", code: switchAndGoto },
    {
        id: "templates_and_methods",
        label: "Templates and methods",
        code: templates,
    },
];
