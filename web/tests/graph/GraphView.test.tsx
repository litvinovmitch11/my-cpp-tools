import { Graphviz } from "@hpcc-js/wasm-graphviz";
import { readFileSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { act, fireEvent, render, screen } from "@testing-library/react";
import { describe, expect, it } from "vitest";
import { GraphView } from "../../src/graph/GraphView";
import { layoutGraph } from "../../src/workers/layoutGraph";

const firstGraph = {
    renderId: 1,
    svg: '<svg viewBox="0 0 10 10"><text>main</text></svg>',
};

const multipleGraphs = {
    renderId: 2,
    svg: `<svg viewBox="0 0 100 100">
        <g id="cluster_0" class="cluster" data-bounds="0 0 40 40"><text>first()</text></g>
        <g id="cluster_1" class="cluster" data-bounds="0 0 40 40" data-translate="50 50"><text>second()</text></g>
        <g id="f0_n0" class="node"><text>first node</text></g>
        <g id="f1_n0" class="node"><text>second node</text></g>
    </svg>`,
};

describe("GraphView", () => {
    it("switches layers and selects dependencies on the existing SVG", () => {
        const layered = {
            renderId: 3,
            svg: `<svg viewBox="0 0 30 30">
                <g id="predicate" class="node"><text>ready</text></g>
                <g id="work-node" class="node"><text>work</text></g>
                <g id="other" class="node"><text>skip</text></g>
                <g id="yes" class="cfg-edge"><path d="M0,0 L15,15"/><text>true</text></g>
                <g id="no" class="cfg-edge"><text>false</text></g>
                <g id="yes-dependence" class="cdg-edge"></g>
                <g id="no-dependence" class="cdg-edge"></g>
            </svg>`,
            dependencies: [
                {
                    id: "yes-dependence",
                    controller: "predicate",
                    dependent: "work-node",
                    branch: "yes",
                },
                {
                    id: "no-dependence",
                    controller: "predicate",
                    dependent: "other",
                    branch: "no",
                },
            ],
        };
        const { container } = render(
            <GraphView result={layered} emptyMessage="Build a graph" />,
        );
        const svg = container.querySelector("svg");
        const canvas = container.querySelector(".graph-canvas");
        const dependencies = screen.getByRole("button", {
            name: "Dependencies",
        });
        expect(canvas?.getAttribute("data-graph-layer")).toBe("CFG");
        expect(canvas?.getAttribute("data-dependency-display")).toBe("none");
        expect(
            screen.queryByRole("button", {
                name: "Show dependent nodes: true",
            }),
        ).toBeNull();
        const viewport = screen.getByTestId("graph-viewport");
        fireEvent.pointerDown(viewport);
        expect(document.activeElement).toBe(viewport);
        fireEvent.keyDown(viewport, { key: "d" });
        expect(canvas?.getAttribute("data-dependency-display")).toBe("all");
        expect(dependencies.getAttribute("aria-pressed")).toBe("true");
        const hitArea = container.querySelector("#yes .dependency-hit-area");
        expect(hitArea?.getAttribute("d")).toBe("M0,0 L15,15");
        fireEvent.click(hitArea!);
        expect(canvas?.getAttribute("data-dependency-display")).toBe(
            "selected",
        );
        expect(dependencies.getAttribute("aria-pressed")).toBe("true");
        expect(
            container
                .querySelector("#work-node")
                ?.classList.contains("dependency-related"),
        ).toBe(true);
        expect(
            container
                .querySelector("#other")
                ?.classList.contains("dependency-related"),
        ).toBe(false);

        fireEvent.keyDown(viewport, { key: "+" });
        const only = screen.getByRole("button", { name: "CDG only" });
        fireEvent.click(only);
        expect(canvas?.getAttribute("data-graph-layer")).toBe("CDG");
        expect(only.getAttribute("aria-pressed")).toBe("true");
        expect(dependencies.getAttribute("aria-pressed")).toBe("false");
        fireEvent.keyDown(viewport, { key: "D", shiftKey: true });
        expect(dependencies.getAttribute("aria-pressed")).toBe("true");
        fireEvent.keyDown(viewport, { key: "D", shiftKey: true });
        const node = screen.getByRole("button", {
            name: "Show controllers: skip",
        });
        fireEvent.keyDown(node, { key: "Enter" });
        expect(node.getAttribute("aria-pressed")).toBe("true");
        expect(
            container
                .querySelector("#predicate")
                ?.classList.contains("dependency-related"),
        ).toBe(true);
        expect(
            container
                .querySelector("#yes-dependence")
                ?.classList.contains("dependency-related"),
        ).toBe(false);
        expect(
            container
                .querySelector("#no-dependence")
                ?.classList.contains("dependency-related"),
        ).toBe(true);

        fireEvent.click(viewport);
        expect(canvas?.getAttribute("data-dependency-display")).toBe("all");
        expect(node.getAttribute("aria-pressed")).toBe("false");
        fireEvent.click(dependencies);
        expect(canvas?.getAttribute("data-graph-layer")).toBe("Both");
        fireEvent.click(dependencies);
        expect(canvas?.getAttribute("data-dependency-display")).toBe("none");
        expect(
            screen.queryByRole("button", { name: "Show controllers: skip" }),
        ).toBeNull();
        expect(container.querySelector("svg")).toBe(svg);
        expect(
            screen.getByRole("status", { name: "Graph zoom" }).textContent,
        ).toBe("125%");
    });

    it("dismisses shortcut help without swallowing actions outside it", () => {
        render(<GraphView result={firstGraph} emptyMessage="Build a graph" />);
        const viewport = screen.getByTestId("graph-viewport");
        const button = screen.getByRole("button", {
            name: "Keyboard shortcuts",
        });
        fireEvent.keyDown(viewport, { key: "?", shiftKey: true });
        expect(button.getAttribute("aria-expanded")).toBe("true");
        fireEvent.pointerDown(screen.getByText("Fit all functions"));
        expect(button.getAttribute("aria-expanded")).toBe("true");

        const zoomIn = screen.getByRole("button", { name: "Zoom in" });
        fireEvent.pointerDown(zoomIn);
        fireEvent.click(zoomIn);
        expect(button.getAttribute("aria-expanded")).toBe("false");
        expect(
            screen.getByRole("status", { name: "Graph zoom" }).textContent,
        ).toBe("125%");

        fireEvent.click(button);
        fireEvent.keyDown(button, { key: "Escape" });
        expect(button.getAttribute("aria-expanded")).toBe("false");
    });

    it("keeps the visible center stable when zooming a panned graph", () => {
        const { container } = render(
            <GraphView result={firstGraph} emptyMessage="Build a graph" />,
        );
        const viewport = screen.getByTestId("graph-viewport");
        Object.defineProperties(viewport, {
            clientWidth: { value: 400 },
            clientHeight: { value: 300 },
        });
        const canvas = container.querySelector<HTMLElement>(".graph-canvas")!;
        const svg = canvas.querySelector("svg")!;
        Object.defineProperty(svg, "getScreenCTM", {
            value: () => {
                const scale = Number.parseFloat(canvas.style.width) / 100;
                const left = viewport.scrollLeft;
                const top = viewport.scrollTop;
                return { a: scale, b: 0, c: 0, d: scale, e: -left, f: -top };
            },
        });

        fireEvent.click(screen.getByRole("button", { name: "Zoom in" }));
        expect(viewport.scrollLeft).toBeCloseTo(50);
        expect(viewport.scrollTop).toBeCloseTo(37.5);

        viewport.scrollLeft = 80;
        viewport.scrollTop = 70;
        fireEvent.keyDown(viewport, { key: "+" });
        expect(viewport.scrollLeft).toBeCloseTo(136);
        expect(viewport.scrollTop).toBeCloseTo(114);

        fireEvent.wheel(viewport, { deltaY: 100, ctrlKey: true });
        expect(viewport.scrollLeft).toBeCloseTo(80);
        expect(viewport.scrollTop).toBeCloseTo(70);

        fireEvent.keyDown(viewport, { key: "f" });
        expect(viewport.scrollLeft).toBe(0);
        expect(viewport.scrollTop).toBe(0);
    });

    it("renders an empty state without graph controls", () => {
        render(<GraphView result={null} emptyMessage="Build a graph" />);

        expect(screen.getByText("Build a graph")).toBeTruthy();
        expect(screen.queryByRole("button", { name: "Zoom in" })).toBeNull();
    });

    it("selects all five exceptional dependencies of the range-for catch return", async () => {
        const rangeForCdg = readFileSync(
            resolve(
                dirname(fileURLToPath(import.meta.url)),
                "../../../cpp/tests/golden/cdg/range_for.dot",
            ),
            "utf8",
        );
        const graphviz = await Graphviz.load();
        const result = {
            ...layoutGraph(graphviz, rangeForCdg, "cdg"),
            renderId: 4,
        };
        const { container } = render(
            <GraphView result={result} emptyMessage="Build a graph" />,
        );
        const catchReturn = screen.getByRole("button", { name: "return -1" });
        expect(
            container
                .querySelector(".graph-canvas")
                ?.getAttribute("data-dependency-display"),
        ).toBe("none");
        fireEvent.click(screen.getByRole("button", { name: "Dependencies" }));
        fireEvent.keyDown(catchReturn, { key: "Enter" });
        expect(
            container.querySelectorAll(
                ".cdg-edge.exceptional-control.dependency-related:not([data-shared-dependence])",
            ),
        ).toHaveLength(5);
        expect(
            container.querySelectorAll(
                ".cfg-edge.exceptional-flow.dependency-related",
            ),
        ).toHaveLength(0);
        fireEvent.keyDown(catchReturn, { key: "Escape" });
        expect(container.querySelectorAll(".dependency-related")).toHaveLength(
            0,
        );
    });

    it("zooms with controls and resets to fit", () => {
        render(<GraphView result={firstGraph} emptyMessage="Build a graph" />);
        const zoom = screen.getByRole("status", { name: "Graph zoom" });

        expect(zoom.textContent).toBe("100%");
        fireEvent.click(screen.getByRole("button", { name: "Zoom in" }));
        expect(zoom.textContent).toBe("125%");
        expect(
            (
                screen.getByRole("button", {
                    name: "Zoom out",
                }) as HTMLButtonElement
            ).disabled,
        ).toBe(false);

        fireEvent.click(screen.getByRole("button", { name: "Fit" }));
        expect(zoom.textContent).toBe("100%");
    });

    it("fits a tall graph to the pane on its first render", () => {
        const tall = { renderId: 7, svg: '<svg viewBox="0 0 300 1100"></svg>' };
        const { container } = render(
            <GraphView result={tall} emptyMessage="Build a graph" />,
        );
        const canvas = container.querySelector<HTMLElement>(".graph-canvas");
        expect(canvas?.style.minHeight).toBe("");
        expect(
            (screen.getByRole("button", { name: "Fit" }) as HTMLButtonElement)
                .disabled,
        ).toBe(true);
        expect(canvas?.querySelector("svg")?.getAttribute("viewBox")).toBe(
            "0 0 300 1100",
        );
    });

    it("handles Ctrl+wheel without allowing browser zoom", () => {
        render(<GraphView result={firstGraph} emptyMessage="Build a graph" />);
        const viewport = screen.getByTestId("graph-viewport");
        const event = new WheelEvent("wheel", {
            bubbles: true,
            cancelable: true,
            ctrlKey: true,
            deltaY: -100,
        });

        act(() => viewport.dispatchEvent(event));

        expect(event.defaultPrevented).toBe(true);
        expect(
            screen.getByRole("status", { name: "Graph zoom" }).textContent,
        ).toBe("125%");
    });

    it("handles Ctrl plus and supports zoom up to 800 percent", () => {
        render(<GraphView result={firstGraph} emptyMessage="Build a graph" />);
        const viewport = screen.getByTestId("graph-viewport");
        viewport.focus();

        fireEvent.keyDown(viewport, { key: "+", ctrlKey: true });
        expect(
            screen.getByRole("status", { name: "Graph zoom" }).textContent,
        ).toBe("125%");

        for (let index = 0; index < 40; index += 1) {
            fireEvent.click(screen.getByRole("button", { name: "Zoom in" }));
        }
        expect(
            screen.getByRole("status", { name: "Graph zoom" }).textContent,
        ).toBe("800%");
        expect(
            (
                screen.getByRole("button", {
                    name: "Zoom in",
                }) as HTMLButtonElement
            ).disabled,
        ).toBe(true);
    });

    it("shows only dependencies in the focused function and restores the complete view", () => {
        const originalGetBBox = Object.getOwnPropertyDescriptor(
            Element.prototype,
            "getBBox",
        );
        const originalGetCTM = Object.getOwnPropertyDescriptor(
            Element.prototype,
            "getCTM",
        );
        const originalGetBoundingClientRect = Object.getOwnPropertyDescriptor(
            Element.prototype,
            "getBoundingClientRect",
        );
        Object.defineProperty(Element.prototype, "getBBox", {
            configurable: true,
            value(this: Element) {
                const [x, y, width, height] = (
                    this.getAttribute("data-bounds") ?? "0 0 0 0"
                )
                    .split(" ")
                    .map(Number);
                return { x, y, width, height };
            },
        });
        Object.defineProperty(Element.prototype, "getCTM", {
            configurable: true,
            value(this: Element) {
                const [e, f] = (this.getAttribute("data-translate") ?? "0 0")
                    .split(" ")
                    .map(Number);
                return { a: 1, b: 0, c: 0, d: 1, e, f };
            },
        });
        Object.defineProperty(Element.prototype, "getBoundingClientRect", {
            configurable: true,
            value(this: Element) {
                const [left, top, width, height] = (
                    this.getAttribute("data-bounds") ?? "0 0 0 0"
                )
                    .split(" ")
                    .map(Number);
                const [translateX, translateY] = (
                    this.getAttribute("data-translate") ?? "0 0"
                )
                    .split(" ")
                    .map(Number);
                return {
                    x: left + translateX,
                    y: top + translateY,
                    left: left + translateX,
                    top: top + translateY,
                    right: left + translateX + width,
                    bottom: top + translateY + height,
                    width,
                    height,
                    toJSON: () => ({}),
                };
            },
        });

        try {
            const { container } = render(
                <GraphView
                    result={{
                        ...multipleGraphs,
                        dependencies: [
                            {
                                id: "cdg_f0_e0",
                                branch: "cfg_f0_e0",
                                controller: "f0_n0",
                                dependent: "f0_n0",
                            },
                        ],
                    }}
                    emptyMessage="Build a graph"
                />,
            );
            const selector = screen.getByRole("combobox", {
                name: "Focused function graph",
            });
            expect(selector.textContent).toContain("first()");
            expect(selector.textContent).toContain("second()");

            fireEvent.click(
                screen.getByRole("button", { name: "Dependencies" }),
            );
            const canvas = container.querySelector(".graph-canvas");
            expect(canvas?.getAttribute("data-dependency-display")).toBe("all");
            const viewport = screen.getByTestId("graph-viewport");
            fireEvent.doubleClick(viewport, { clientX: 70, clientY: 70 });
            expect((selector as HTMLSelectElement).value).toBe("1");
            expect(canvas?.getAttribute("data-dependency-display")).toBe(
                "none",
            );
            expect(
                container.querySelector("svg")?.getAttribute("viewBox"),
            ).toBe("38 38 64 64");
            fireEvent.keyDown(viewport, { key: "Escape" });
            expect((selector as HTMLSelectElement).value).toBe("all");
            expect(canvas?.getAttribute("data-dependency-display")).toBe("all");
            expect(
                container.querySelector("svg")?.getAttribute("viewBox"),
            ).toBe("0 0 100 100");

            fireEvent.change(selector, { target: { value: "0" } });
            fireEvent.keyDown(viewport, { key: "+" });
            fireEvent.keyDown(viewport, { key: "f" });
            expect((selector as HTMLSelectElement).value).toBe("0");
            expect(
                screen.getByRole("status", { name: "Graph zoom" }).textContent,
            ).toBe("100%");

            fireEvent.keyDown(viewport, { key: "F", shiftKey: true });
            expect((selector as HTMLSelectElement).value).toBe("all");
            expect(
                container.querySelector("svg")?.getAttribute("viewBox"),
            ).toBe("0 0 100 100");

            fireEvent.change(selector, { target: { value: "0" } });
            fireEvent.doubleClick(viewport, { clientX: 120, clientY: 120 });
            expect((selector as HTMLSelectElement).value).toBe("all");
        } finally {
            if (originalGetBBox) {
                Object.defineProperty(
                    Element.prototype,
                    "getBBox",
                    originalGetBBox,
                );
            } else {
                Reflect.deleteProperty(Element.prototype, "getBBox");
            }
            if (originalGetCTM) {
                Object.defineProperty(
                    Element.prototype,
                    "getCTM",
                    originalGetCTM,
                );
            } else {
                Reflect.deleteProperty(Element.prototype, "getCTM");
            }
            if (originalGetBoundingClientRect) {
                Object.defineProperty(
                    Element.prototype,
                    "getBoundingClientRect",
                    originalGetBoundingClientRect,
                );
            } else {
                Reflect.deleteProperty(
                    Element.prototype,
                    "getBoundingClientRect",
                );
            }
        }
    });

    it("zooms with plain and modified plus while Build has focus", () => {
        render(
            <>
                <button>Build</button>
                <input aria-label="Source" />
                <GraphView result={firstGraph} emptyMessage="Build a graph" />
            </>,
        );
        const zoom = screen.getByRole("status", { name: "Graph zoom" });
        const build = screen.getByRole("button", { name: "Build" });
        build.focus();
        fireEvent.keyDown(build, { key: "+", shiftKey: true });
        expect(zoom.textContent).toBe("125%");
        fireEvent.keyDown(build, { key: "=", ctrlKey: true });
        expect(zoom.textContent).toBe("150%");
        fireEvent.keyDown(screen.getByRole("textbox", { name: "Source" }), {
            key: "+",
        });
        expect(zoom.textContent).toBe("150%");
    });

    it("retains zoom and scroll position through a rebuild", () => {
        const { rerender } = render(
            <GraphView result={firstGraph} emptyMessage="Build a graph" />,
        );
        const viewport = screen.getByTestId("graph-viewport");
        const event = new WheelEvent("wheel", {
            bubbles: true,
            cancelable: true,
            deltaY: -100,
        });
        viewport.dispatchEvent(event);
        expect(event.defaultPrevented).toBe(false);
        fireEvent.click(screen.getByRole("button", { name: "Zoom in" }));
        viewport.scrollLeft = 32;
        viewport.scrollTop = 24;
        fireEvent.scroll(viewport);

        rerender(<GraphView result={null} emptyMessage="Building" />);
        rerender(
            <GraphView
                result={{ ...firstGraph, renderId: 2 }}
                emptyMessage="Build a graph"
            />,
        );

        const nextViewport = screen.getByTestId("graph-viewport");
        expect(
            screen.getByRole("status", { name: "Graph zoom" }).textContent,
        ).toBe("125%");
        expect(nextViewport.scrollLeft).toBe(32);
        expect(nextViewport.scrollTop).toBe(24);
    });
});
