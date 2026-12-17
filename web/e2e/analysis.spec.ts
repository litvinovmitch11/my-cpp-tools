import { expect, test, type Page } from "@playwright/test";
import { readFileSync } from "node:fs";
import { resolve } from "node:path";

test("builds and renders a CFG by default", async ({ page }) => {
    await page.goto("/");
    await setEditorCode(
        page,
        "int alpha_pipeline(int value) { return value + 42; }",
    );

    await expect(page.getByRole("radio", { name: "CFG" })).toBeChecked();
    await expect(
        page.getByRole("button", { name: "Build", exact: true }),
    ).toBeEnabled();
    await page.keyboard.press("Control+Enter");

    const graph = page.getByTestId("analysis-graph");
    await expect(graph).toContainText("alpha_pipeline");
    const svg = graph.locator("svg");
    await expect(svg).toBeVisible();
    await expect(graph).toContainText("Entry");
    expect(
        await svg.evaluate((element) =>
            window
                .getComputedStyle(element)
                .getPropertyValue("background-color"),
        ),
    ).toBe("rgba(0, 0, 0, 0)");
    expect(
        await graph.evaluate((container) => {
            const renderedGraph = container.querySelector("svg");
            if (!renderedGraph) return false;

            const containerBounds = container.getBoundingClientRect();
            const graphBounds = renderedGraph.getBoundingClientRect();
            return (
                graphBounds.width <= containerBounds.width &&
                graphBounds.height <= containerBounds.height
            );
        }),
    ).toBe(true);

    const fittedBounds = await svg.boundingBox();
    expect(fittedBounds).not.toBeNull();
    await page.getByRole("button", { name: "Zoom in" }).click();
    await expect(page.getByRole("status", { name: "Graph zoom" })).toHaveText(
        "125%",
    );
    await expect
        .poll(async () => (await svg.boundingBox())?.width ?? 0)
        .toBeGreaterThan(fittedBounds?.width ?? 0);
    const pageWidthBeforeWheel = await page.evaluate(() => window.innerWidth);
    await page.getByTestId("graph-viewport").hover();
    await page.keyboard.down("Control");
    await page.mouse.wheel(0, -100);
    await page.keyboard.up("Control");
    await expect(page.getByRole("status", { name: "Graph zoom" })).toHaveText(
        "150%",
    );
    expect(await page.evaluate(() => window.innerWidth)).toBe(
        pageWidthBeforeWheel,
    );
    await page.getByRole("button", { name: "Fit" }).click();
    await expect(page.getByRole("status", { name: "Graph zoom" })).toHaveText(
        "100%",
    );

    expect(
        await page.evaluate(
            () => document.documentElement.scrollWidth <= window.innerWidth,
        ),
    ).toBe(true);
});

test("keeps the graph center in place when zooming and after panning", async ({
    page,
}) => {
    await page.goto("/");
    await page.getByRole("button", { name: "Build", exact: true }).click();
    const viewport = page.getByTestId("graph-viewport");
    const canvas = viewport.locator("svg");
    await expect(canvas).toBeVisible();
    const pointAtCenter = () =>
        viewport.evaluate((element) => {
            const bounds = element.getBoundingClientRect();
            const svg = element.querySelector("svg")!;
            const center = svg.createSVGPoint();
            center.x = bounds.x + element.clientLeft + element.clientWidth / 2;
            center.y = bounds.y + element.clientTop + element.clientHeight / 2;
            const transform = svg.getScreenCTM()!;
            const point = center.matrixTransform(transform.inverse());
            return { x: point.x, y: point.y, scale: transform.a };
        });
    const expectSameCenter = async (
        before: Awaited<ReturnType<typeof pointAtCenter>>,
    ) => {
        const after = await pointAtCenter();
        expect(Math.abs(after.x - before.x) * after.scale).toBeLessThan(2);
        expect(Math.abs(after.y - before.y) * after.scale).toBeLessThan(2);
    };

    const before = await pointAtCenter();
    await page.getByRole("button", { name: "Zoom in" }).click();
    expect((await pointAtCenter()).scale).toBeGreaterThan(before.scale);
    await expectSameCenter(before);

    await viewport.evaluate((element) => element.scrollBy(12, 16));
    const panned = await pointAtCenter();
    const build = page.getByRole("button", { name: "Build", exact: true });
    await build.focus();
    await page.keyboard.press("Shift+Equal");
    const zoom = page.getByRole("status", { name: "Graph zoom" });
    await expect(zoom).toHaveText("150%");
    await expectSameCenter(panned);
    await page.keyboard.press("Control+Equal");
    await expect(zoom).toHaveText("175%");

    await canvas.evaluate((element) =>
        element.setAttribute("data-before-rebuild", ""),
    );
    await build.click();
    await expect(canvas).toBeVisible();
    await expect(canvas).not.toHaveAttribute("data-before-rebuild");
    await expect(zoom).toHaveText("175%");
});

test("reloads the start screen from the toolbar", async ({ page }) => {
    await page.goto("/");
    await page.getByRole("radio", { name: "AST" }).check();
    const example = page.getByRole("combobox", { name: "Load example" });
    await example.selectOption("branches");
    await page.getByRole("button", { name: "Build", exact: true }).click();
    const graph = page.getByTestId("analysis-graph");
    await expect(graph).toBeVisible();

    await Promise.all([
        page.waitForEvent("domcontentloaded"),
        page
            .getByRole("button", { name: "my-cpp-tools — reload start screen" })
            .click(),
    ]);
    await expect(page.getByRole("radio", { name: "CFG" })).toBeChecked();
    await expect(example).toHaveValue("");
    await expect(graph).toHaveCount(0);
});

test("drags, expands and restores the source and graph panes", async ({
    page,
}) => {
    await page.goto("/");
    await page.getByRole("button", { name: "Build", exact: true }).click();
    const graph = page.getByTestId("analysis-graph");
    await expect(graph).toBeVisible();
    const separator = page.getByRole("separator", {
        name: "Resize source and graph",
    });
    await expect(separator).toHaveAttribute("aria-valuenow", "50");
    const box = (await separator.boundingBox())!;
    await page.mouse.move(box.x + box.width / 2, box.y + 20);
    await page.mouse.down();
    await page.mouse.move(box.x + box.width / 2 - 90, box.y + 20, { steps: 5 });
    await page.mouse.up();
    const resized = await separator.getAttribute("aria-valuenow");
    expect(Number(resized)).toBeLessThan(50);

    await page.getByRole("button", { name: "Show only graph" }).click();
    await expect(page.getByTestId("source-editor")).toBeHidden();
    await expect(graph).toBeVisible();
    await page.getByRole("button", { name: "Restore split view" }).click();
    await expect(separator).toHaveAttribute("aria-valuenow", resized!);

    await page.getByRole("button", { name: "Show only source" }).click();
    await expect(graph).toBeHidden();
    await page.getByRole("button", { name: "Restore split view" }).click();
    await expect(graph).toBeVisible();
    await separator.dblclick({ position: { x: box.width / 2, y: 20 } });
    await expect(separator).toHaveAttribute("aria-valuenow", "50");
});

test("switches between graph kinds without retaining the old graph", async ({
    page,
}) => {
    await page.goto("/");
    await setEditorCode(
        page,
        "int choose(int value) { if (value > 0) return 1; return 0; }",
    );

    await page.getByRole("radio", { name: "AST" }).check();
    await page.getByRole("button", { name: "Build", exact: true }).click();
    const graph = page.getByTestId("analysis-graph");
    await expect(graph).toContainText("IfStmt");
    if (process.env.CAPTURE_README_SCREENSHOT === "true") {
        await page.screenshot({
            path: resolve("../docs/assets/ast-viewer.png"),
            fullPage: true,
        });
    }

    await page.getByRole("radio", { name: "CFG" }).check();
    await expect(page.getByText("CFG graph")).toBeVisible();
    await expect(page.getByText("Select Build to view the CFG")).toBeVisible();
    await expect(graph).toHaveCount(0);

    await page.getByRole("button", { name: "Build", exact: true }).click();
    const cfgGraph = page.getByTestId("analysis-graph");
    await expect(cfgGraph).toContainText("choose");
    await expect(cfgGraph).toContainText("Entry");
    await expect(cfgGraph).toContainText("Exit");
    await expect(cfgGraph).toContainText("true");
    await expect(cfgGraph).toContainText("false");
    await expect(cfgGraph).not.toContainText("IfStmt");

    await page.getByRole("radio", { name: "AST" }).check();
    await expect(cfgGraph).toHaveCount(0);
    await expect(page.getByText("AST graph")).toBeVisible();
});

test("builds CDG separately and aligns functions in a row", async ({
    page,
}) => {
    await page.goto("/");
    await setEditorCode(
        page,
        "int first(int n) { if (n) return 1; return 0; } int second() { return 2; }",
    );
    await page.getByRole("button", { name: "Build", exact: true }).click();
    const graph = page.getByTestId("analysis-graph");
    await expect(graph.locator('[id^="cfg_"]').first()).toBeVisible();

    await page.getByRole("radio", { name: "CDG", exact: true }).check();
    await expect(page.getByText("CDG graph")).toBeVisible();
    await expect(graph).toHaveCount(0);
    const request = page.waitForRequest(
        (request) =>
            request.method() === "POST" &&
            new URL(request.url()).pathname === "/api/v1/cdg",
    );
    await page.getByRole("button", { name: "Build", exact: true }).click();
    await request;

    const svg = graph.locator("svg");
    await expect(svg.locator("#f0_n0 text")).toHaveText("first");
    await expect(svg.locator("#f1_n0 text")).toHaveText("second");
    await expect(
        svg.locator("g.cdg-edge > text").filter({ hasText: /^true$/ }),
    ).toBeVisible();
    await expect(svg.locator('[id^="cfg_"]')).toHaveCount(0);
    await expect(
        graph.getByRole("button", { name: "Dependencies", exact: true }),
    ).toHaveCount(0);
    const titles = svg.locator("g.cluster > text");
    await expect(titles).toHaveCount(2);
    expect(await titles.nth(0).getAttribute("y")).toBe(
        await titles.nth(1).getAttribute("y"),
    );
    expect(Number(await titles.nth(0).getAttribute("x"))).toBeLessThan(
        Number(await titles.nth(1).getAttribute("x")),
    );
});

test("fits the complete range-for graph on build and lets the user zoom in", async ({
    page,
}) => {
    const code = readFileSync(resolve("../cpp/examples/range_for.cpp"), "utf8");
    await page.goto("/");
    await setEditorCode(page, code);
    await page.getByRole("radio", { name: "CFG" }).check();
    const [request] = await Promise.all([
        page.waitForRequest(
            (request) =>
                request.method() === "POST" &&
                new URL(request.url()).pathname === "/api/v1/cfg",
        ),
        page.getByRole("button", { name: "Build", exact: true }).click(),
    ]);
    expect(request.postDataJSON()).toEqual({ code });

    const graph = page.getByTestId("analysis-graph");
    const viewport = graph.getByTestId("graph-viewport");
    const binding = graph.getByText(/^const int Value = \*%begin\d+$/);
    await expect(binding).toHaveCount(2);
    await expect(
        graph.locator("g.edge").getByText("throws", { exact: true }),
    ).toHaveCount(5);
    const scrolls = () =>
        viewport.evaluate((pane) => pane.scrollHeight > pane.clientHeight);
    const labelHeight = () =>
        binding
            .first()
            .evaluate((label) => label.getBoundingClientRect().height);
    await expect.poll(scrolls).toBe(false);
    const fit = graph.getByRole("button", { name: "Fit", exact: true });
    await expect(fit).toBeDisabled();
    await expect(
        graph.getByRole("combobox", { name: "Focused function graph" }),
    ).toHaveValue("all");
    const fittedHeight = await labelHeight();
    await graph.getByRole("button", { name: "Zoom in" }).click();
    await expect.poll(labelHeight).toBeGreaterThan(fittedHeight);
    await expect.poll(scrolls).toBe(true);
    await fit.click();
    await expect.poll(scrolls).toBe(false);
});

test("shows the lecture CDG by levels and keeps source navigation", async ({
    page,
}) => {
    await page.goto("/");
    await page
        .getByRole("combobox", { name: "Load example" })
        .selectOption("cdg_hierarchy");
    await page.getByRole("radio", { name: "CDG", exact: true }).check();
    await page.getByRole("button", { name: "Build", exact: true }).click();

    const graph = page.getByTestId("analysis-graph");
    const focus = graph.getByRole("combobox", {
        name: "Focused function graph",
    });
    await focus.selectOption("0");
    const svg = graph.locator("svg");
    const rank = async (id: string) =>
        Number(await svg.locator(`#${id} text`).getAttribute("y"));
    await expect(svg.locator("#f0_n0 text")).toHaveText("fib");
    await expect(svg.locator("#f0_n1")).toHaveCount(0);
    await expect(svg.locator('[id^="cfg_"]')).toHaveCount(0);
    await expect(focus).toHaveValue("0");
    expect(await rank("f0_n9")).toBe(await rank("f0_n14"));
    expect(await rank("f0_n11")).toBeGreaterThan(await rank("f0_n9"));
    await graph.getByRole("button", { name: "return c", exact: true }).click();
    await expect.poll(() => highlightedSource(page)).toBe("return c");
});

test("keeps throw paths in the CFG and puts handlers below dispatch in the CDG", async ({
    page,
}) => {
    await page.goto("/");
    await page
        .getByRole("combobox", { name: "Load example" })
        .selectOption("range_for");
    const graph = page.getByTestId("analysis-graph");
    const focus = graph.getByRole("combobox", {
        name: "Focused function graph",
    });
    const catchFunction = { label: "sumThrowingRange : int (ThrowingRange &)" };
    await page.getByRole("button", { name: "Build", exact: true }).click();
    await focus.selectOption(catchFunction);
    const flow = graph.locator("g.edge:visible").filter({
        has: page.getByText("throws", { exact: true }),
    });
    await expect(flow).toHaveCount(5);

    await page.getByRole("radio", { name: "CDG", exact: true }).check();
    await page.getByRole("button", { name: "Build", exact: true }).click();
    await focus.selectOption(catchFunction);
    await expect(graph.locator('[id^="cfg_"]')).toHaveCount(0);
    const svg = graph.locator("svg");
    const dispatch = svg.locator("#f1_n6 text");
    const handler = svg.locator("#f1_n3 text");
    await expect(dispatch).toHaveText("exception dispatch");
    await expect(handler).toHaveText("return -1");
    await expect(svg.locator("#cdg_f1_e1 title")).toHaveText("f1_n6->f1_n3");
    await expect(svg.locator("#cdg_f1_e1 text")).toHaveText("catch ...");
    expect(Number(await handler.getAttribute("y"))).toBeGreaterThan(
        Number(await dispatch.getAttribute("y")),
    );
    await graph
        .getByRole("button", { name: "return -1", exact: true })
        .press("Enter");
    await expect.poll(() => highlightedSource(page)).toBe("return -1");
});

for (const kind of ["AST", "CFG"] as const) {
    test(`maps ${kind} nodes to multiline source and back after UTF-8 text`, async ({
        page,
    }) => {
        await page.goto("/");
        await setEditorCode(
            page,
            "int choose(int x) {\n  // π 😀\n  if (x > 0)\n    return\n        42;\n  throw 0;\n}\n",
        );
        await page.getByRole("radio", { name: kind }).check();
        await page.getByRole("button", { name: "Build", exact: true }).click();

        const graph = page.getByTestId("analysis-graph");
        const node = (label: string) =>
            graph.locator("g.node").filter({
                has: page.getByText(label, { exact: true }),
            });
        const returnNode = node(kind === "AST" ? "ReturnStmt" : "return 42");
        const highlight = page.locator(".source-range-highlight");
        await returnNode.click();
        await expect(returnNode).toHaveClass(/source-related/);
        await expect
            .poll(async () =>
                (await highlight.allTextContents())
                    .map((text) => text.trim())
                    .filter(Boolean),
            )
            .toEqual(["return", "42"]);
        if (kind !== "AST") {
            const entry = node("Entry");
            await entry.click();
            await expect(entry).toHaveClass(/source-related/);
            await expect(highlight).toHaveCount(0);
        }

        const editor = page
            .getByTestId("source-editor")
            .locator(".monaco-editor");
        await editor.click();
        await page.keyboard.press("Control+Home");
        for (let line = 0; line < 4; line++)
            await page.keyboard.press("ArrowDown");
        await page.keyboard.press("End");
        await page.keyboard.press("ArrowLeft");
        await page.keyboard.press("ArrowLeft");
        if (kind === "AST")
            await expect(node("IntegerLiteral 42")).toHaveClass(
                /source-related/,
            );
        await expect(returnNode).toHaveClass(/source-related/);

        await page.keyboard.insertText(" ");
        await expect(graph).toHaveCount(0);
        await expect(highlight).toHaveCount(0);
    });

    test(`shows compiler diagnostics for invalid ${kind} source`, async ({
        page,
    }) => {
        await page.goto("/");
        await page.getByRole("radio", { name: kind }).check();
        await setEditorCode(page, "int broken(");

        const buildButton = page.getByRole("button", {
            name: "Build",
            exact: true,
        });
        await expect(buildButton).toBeEnabled();
        await buildButton.click();

        const error = page.getByTestId("analysis-error");
        await expect(error).toContainText("source code could not be parsed");
        await expect(error).toContainText("input.cpp");
        await expect(buildButton).toBeEnabled();
    });
}

for (const example of [
    "basic",
    "branches",
    "control_flow",
    "exceptions_and_labels",
    "loops",
    "range_for",
    "switch_and_goto",
    "templates_and_methods",
]) {
    test(`loads and explores ${example} in AST, CFG, and CDG`, async ({
        page,
    }) => {
        const code = readFileSync(
            resolve(`../cpp/examples/${example}.cpp`),
            "utf8",
        );
        await page.goto("/");
        await expect(
            page.getByTestId("source-editor").locator(".monaco-editor"),
        ).toBeVisible();
        const examples = page.getByRole("combobox", { name: "Load example" });
        await examples.selectOption(example);
        const graph = page.getByTestId("analysis-graph");
        await expect(graph).toHaveCount(0);

        for (const kind of ["AST", "CFG", "CDG"] as const) {
            await page.getByRole("radio", { name: kind }).check();
            const request = page.waitForRequest(
                (request) =>
                    request.method() === "POST" &&
                    new URL(request.url()).pathname ===
                        `/api/v1/${kind.toLowerCase()}`,
            );
            await page
                .getByRole("button", { name: "Build", exact: true })
                .click();
            expect((await request).postDataJSON()).toEqual({ code });
            await expect(examples).toHaveValue(example);
            const svg = graph.locator("svg");
            await expect(svg).toBeVisible();
            if (kind === "CDG") {
                await expect(svg.locator("g.cdg-edge").first()).toBeVisible();
                await expect(svg.locator('[id^="cfg_"]')).toHaveCount(0);
            }
            const mappedNode = svg.locator("g.node[data-source-range]").first();
            await expect(mappedNode).toBeVisible();
            await mappedNode.press("Enter");
            await expect(mappedNode).toHaveClass(/source-related/);
            await expect(
                page.locator(".source-range-highlight").first(),
            ).toBeVisible();

            const focus = graph.getByRole("combobox", {
                name: "Focused function graph",
            });
            if (await focus.count()) {
                const viewBox = await svg.getAttribute("viewBox");
                await focus.selectOption("0");
                await expect(svg).not.toHaveAttribute("viewBox", viewBox!);
                await focus.selectOption("all");
                await expect(svg).toHaveAttribute("viewBox", viewBox!);
            }
        }
    });
}

test("keeps the example name after edits and restores its original source", async ({
    page,
}) => {
    await page.goto("/");
    const examples = page.getByRole("combobox", { name: "Load example" });
    await examples.selectOption("branches");
    const editor = page.getByTestId("source-editor").locator(".monaco-editor");
    await editor.click();
    await page.keyboard.press("Control+End");
    const edit = "// release test";
    await page.keyboard.insertText(edit);
    await expect(editor).toContainText(edit);
    await expect(examples.locator("option:checked")).toHaveText(
        "Branches (edited)",
    );

    await page.getByRole("radio", { name: "CFG" }).check();
    await page.getByRole("button", { name: "Build", exact: true }).click();
    await expect(page.getByTestId("analysis-graph")).toBeVisible();
    await expect(examples.locator("option:checked")).toHaveText(
        "Branches (edited)",
    );

    await page.getByRole("button", { name: "Reset example" }).click();
    await expect(editor).not.toContainText(edit);
    await expect(examples.locator("option:checked")).toHaveText("Branches");
    await expect(page.getByTestId("analysis-graph")).toHaveCount(0);
});

test("supports editor font size and word navigation", async ({ page }) => {
    await page.goto("/");
    await setEditorCode(page, "// alpha beta");

    const editor = page.getByTestId("source-editor");
    await page.keyboard.press("Control+ArrowLeft");
    await page.keyboard.insertText("X");
    await expect(editor).toContainText("// alpha Xbeta");

    const editorText = editor.locator(".view-lines");
    await expect(editorText).toHaveCSS("font-size", "15px");
    await page
        .getByRole("button", { name: "Increase editor font size" })
        .click();
    await expect(editorText).toHaveCSS("font-size", "16px");
    await expect(page.getByRole("status", { name: "Font size" })).toHaveText(
        "16px",
    );
});

test("loads Monaco icons and zooms the active pane with the keyboard", async ({
    page,
}) => {
    await page.setViewportSize({ width: 720, height: 600 });
    await page.goto("/");
    const editor = page.getByTestId("source-editor");
    await editor.locator(".monaco-editor").click();
    await page.keyboard.press("Control+f");
    const findWidget = editor.locator(".find-widget");
    await expect(findWidget).toBeVisible();
    await findWidget.locator(".button.toggle").click();
    expect(
        await editor.evaluate((container) => {
            const widget = container.querySelector<HTMLElement>(".find-widget");
            if (!widget) return false;
            const containerBounds = container.getBoundingClientRect();
            const widgetBounds = widget.getBoundingClientRect();
            return (
                widgetBounds.left >= containerBounds.left &&
                widgetBounds.right <= containerBounds.right
            );
        }),
    ).toBe(true);
    const regexButton = findWidget.locator(".codicon-regex");
    await regexButton.hover();
    const hover = page.locator(".workbench-hover-container").last();
    await expect(hover).toBeVisible();
    await expect(hover).toContainText("Use Regular Expression");
    const hoverContents = hover.locator(".hover-contents");
    await expect(hoverContents).toBeVisible();
    const hoverVisibility = await hoverContents.evaluate((element) => {
        const bounds = element.getBoundingClientRect();
        const hoverContainer = element.closest<HTMLElement>(
            ".workbench-hover-container",
        );
        const hitTestElements = hoverContainer
            ? [
                  hoverContainer,
                  ...hoverContainer.querySelectorAll<HTMLElement>("*"),
              ]
            : [];
        const previousPointerEvents = hitTestElements.map((hitTestElement) => ({
            element: hitTestElement,
            value: hitTestElement.style.getPropertyValue("pointer-events"),
            priority:
                hitTestElement.style.getPropertyPriority("pointer-events"),
        }));
        for (const hitTestElement of hitTestElements) {
            hitTestElement.style.setProperty(
                "pointer-events",
                "auto",
                "important",
            );
        }
        const topmostElement = document.elementFromPoint(
            bounds.left + bounds.width / 2,
            bounds.top + bounds.height / 2,
        );
        for (const previous of previousPointerEvents) {
            if (previous.value) {
                previous.element.style.setProperty(
                    "pointer-events",
                    previous.value,
                    previous.priority,
                );
            } else {
                previous.element.style.removeProperty("pointer-events");
            }
        }
        return {
            inViewport:
                bounds.top >= 0 &&
                bounds.left >= 0 &&
                bounds.right <= window.innerWidth &&
                bounds.bottom <= window.innerHeight,
            topmostWithinHover:
                topmostElement !== null &&
                (topmostElement === element ||
                    element.contains(topmostElement)),
        };
    });
    expect(hoverVisibility).toMatchObject({
        inViewport: true,
        topmostWithinHover: true,
    });

    await findWidget.getByRole("textbox", { name: "Find" }).fill("int");
    for (const { buttonName, tooltipText } of [
        {
            buttonName: /Previous Match/,
            tooltipText: "Previous Match",
        },
        {
            buttonName: /Close/,
            tooltipText: "Close",
        },
    ]) {
        const button = findWidget.getByRole("button", { name: buttonName });
        await button.hover();
        const buttonHover = page.locator(".workbench-hover-container").last();
        await expect(buttonHover).toContainText(tooltipText);
        const buttonHitTest = await button.evaluate((element) => {
            const bounds = element.getBoundingClientRect();
            const topmostElement = document.elementFromPoint(
                bounds.left + bounds.width / 2,
                bounds.top + bounds.height / 2,
            );
            return {
                withinButton:
                    topmostElement === element ||
                    (topmostElement !== null &&
                        element.contains(topmostElement)),
                topmostClass:
                    topmostElement instanceof HTMLElement
                        ? topmostElement.className
                        : "",
                topmostTag: topmostElement?.tagName ?? "",
            };
        });
        expect(buttonHitTest).toMatchObject({ withinButton: true });
    }
    await expect
        .poll(() => page.evaluate(() => document.fonts.check("16px codicon")))
        .toBe(true);

    await page.keyboard.press("Escape");
    await page.keyboard.press("Control+=");
    await expect(editor.locator(".view-lines")).toHaveCSS("font-size", "16px");

    await page.getByRole("button", { name: "Build", exact: true }).click();
    const viewport = page.getByTestId("graph-viewport");
    await viewport.click();
    await page.keyboard.press("Control+=");
    await expect(page.getByRole("status", { name: "Graph zoom" })).toHaveText(
        "125%",
    );
});

test("focuses one function graph from a multi-function result", async ({
    page,
}) => {
    await page.goto("/");
    await setEditorCode(
        page,
        "int first() { return 1; } int second() { return 2; }",
    );
    await page.getByRole("radio", { name: "AST" }).check();
    await page.getByRole("button", { name: "Build", exact: true }).click();

    const selector = page.getByRole("combobox", {
        name: "Focused function graph",
    });
    await expect(selector).toBeVisible();
    await expect(selector).toHaveValue("all");
    const svg = page.getByTestId("analysis-graph").locator("svg");
    const completeViewBox = await svg.getAttribute("viewBox");
    const controls = page.locator(".graph-controls");
    const viewport = page.getByTestId("graph-viewport");
    expect(
        await Promise.all([
            controls.boundingBox(),
            viewport.boundingBox(),
        ]).then(
            ([controlsBounds, viewportBounds]) =>
                controlsBounds !== null &&
                viewportBounds !== null &&
                controlsBounds.y + controlsBounds.height <= viewportBounds.y,
        ),
    ).toBe(true);
    const secondCluster = svg.locator("g.cluster").nth(1);
    const secondClusterBounds = await secondCluster.boundingBox();
    expect(secondClusterBounds).not.toBeNull();
    if (!secondClusterBounds) throw new Error("second graph is not visible");
    await page.mouse.dblclick(
        secondClusterBounds.x + secondClusterBounds.width / 2,
        secondClusterBounds.y + secondClusterBounds.height / 2,
    );
    await expect(selector).toHaveValue("1");
    await expect(svg.locator("#cluster_0")).toBeHidden();
    await expect(svg.locator("g.node[id^='f0_']:visible")).toHaveCount(0);
    await expect(svg.locator("g.edge[id^='ast_f0_']:visible")).toHaveCount(0);
    await expect
        .poll(() => svg.getAttribute("viewBox"))
        .not.toBe(completeViewBox);
    await expect
        .poll(async () => {
            const [clusterBounds, viewportBounds] = await Promise.all([
                svg.locator("g.cluster").nth(1).boundingBox(),
                viewport.boundingBox(),
            ]);
            if (!clusterBounds || !viewportBounds) return false;
            return (
                clusterBounds.x < viewportBounds.x + viewportBounds.width &&
                clusterBounds.x + clusterBounds.width > viewportBounds.x &&
                clusterBounds.y < viewportBounds.y + viewportBounds.height &&
                clusterBounds.y + clusterBounds.height > viewportBounds.y
            );
        })
        .toBe(true);

    const secondViewBox = await svg.getAttribute("viewBox");
    await selector.selectOption("0");
    await expect(svg.locator("#cluster_0")).toBeVisible();
    await expect(secondCluster).toBeHidden();
    await expect(svg).not.toHaveAttribute("viewBox", secondViewBox ?? "");
    await expect
        .poll(async () =>
            Number((await svg.getAttribute("viewBox"))?.split(" ")[2]),
        )
        .toBeGreaterThan(24);

    await viewport.press("Shift+F");
    await expect(selector).toHaveValue("all");
    await expect(svg).toHaveAttribute("viewBox", completeViewBox ?? "");
    await expect(svg.locator("#cluster_0")).toBeVisible();
});

test("scrolls and resizes long diagnostics", async ({ page }) => {
    await page.goto("/");
    await setEditorCode(
        page,
        Array.from(
            { length: 80 },
            (_, index) => `int broken_${index} = ;`,
        ).join("\n"),
    );
    await page.getByRole("button", { name: "Build", exact: true }).click();

    const diagnostics = page.getByTestId("analysis-error");
    await expect(diagnostics).toBeVisible();
    await expect
        .poll(() =>
            diagnostics.evaluate(
                (element) => element.scrollHeight > element.clientHeight,
            ),
        )
        .toBe(true);
    await diagnostics.click();
    await page.keyboard.press("Control+=");
    await expect(
        page.getByRole("status", { name: "Diagnostics font size" }),
    ).toHaveText("14px");
});

async function highlightedSource(page: Page) {
    const tokens = await page
        .locator(".source-range-highlight")
        .allTextContents();
    return tokens.join("").replace(/\s+/g, " ").trim();
}

async function setEditorCode(page: Page, code: string) {
    const editor = page.getByTestId("source-editor").locator(".monaco-editor");
    await expect(editor).toBeVisible();
    // Paste fixtures verbatim without triggering Monaco's typing rules.
    await page.context().grantPermissions(["clipboard-write"], {
        origin: new URL(page.url()).origin,
    });
    await page.evaluate(
        (source) => navigator.clipboard.writeText(source),
        code,
    );
    await editor.click();
    await page.keyboard.press("Control+A");
    await page.keyboard.press("Control+V");
}
