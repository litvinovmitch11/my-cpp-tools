import { fireEvent, render, screen } from "@testing-library/react";
import { expect, it, vi } from "vitest";
import { SplitPane } from "../src/SplitPane";

it("resizes by dragging and resets to an even split on double-click", () => {
    const { container } = render(
        <SplitPane>
            <div>Source</div>
            <div>Graph</div>
        </SplitPane>,
    );
    const workspace = container.querySelector(".split")!;
    const separator = screen.getByRole("separator");
    vi.spyOn(workspace, "getBoundingClientRect").mockReturnValue(
        new DOMRect(20, 0, 628, 500),
    );
    vi.spyOn(separator, "getBoundingClientRect").mockReturnValue(
        new DOMRect(320, 0, 28, 500),
    );
    Object.defineProperty(separator, "setPointerCapture", { value: vi.fn() });

    fireEvent.pointerDown(separator, { pointerId: 1, button: 0, clientX: 330 });
    fireEvent.pointerMove(separator, { pointerId: 1, clientX: 240 });
    expect(separator.getAttribute("aria-valuenow")).toBe("35");
    fireEvent.pointerUp(separator, { pointerId: 1 });
    fireEvent.pointerMove(separator, { pointerId: 1, clientX: 300 });
    expect(separator.getAttribute("aria-valuenow")).toBe("35");

    fireEvent.doubleClick(separator);
    expect(separator.getAttribute("aria-valuenow")).toBe("50");
});

it("restores the same split with both panels still mounted", () => {
    render(
        <SplitPane>
            <input aria-label="Source" defaultValue="code" />
            <button>Graph</button>
        </SplitPane>,
    );
    const source = screen.getByRole("textbox", { name: "Source" });
    const graph = screen.getByRole("button", { name: "Graph" });
    fireEvent.keyDown(screen.getByRole("separator"), { key: "ArrowLeft" });

    fireEvent.click(screen.getByRole("button", { name: "Show only graph" }));
    expect(screen.queryByRole("textbox", { name: "Source" })).toBeNull();
    expect(screen.getByRole("button", { name: "Graph" })).toBe(graph);
    fireEvent.click(screen.getByRole("button", { name: "Restore split view" }));
    expect(screen.getByRole("textbox", { name: "Source" })).toBe(source);

    fireEvent.click(screen.getByRole("button", { name: "Show only source" }));
    expect(screen.queryByRole("button", { name: "Graph" })).toBeNull();
    fireEvent.click(screen.getByRole("button", { name: "Restore split view" }));
    expect(screen.getByRole("button", { name: "Graph" })).toBe(graph);
    expect(screen.getByRole("separator").getAttribute("aria-valuenow")).toBe(
        "45",
    );
});
