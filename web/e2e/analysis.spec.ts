import { expect, test, type Page } from "@playwright/test";
import { readFileSync } from "node:fs";
import { resolve } from "node:path";

test("builds and renders an AST by default", async ({ page }) => {
    await page.goto("/");
    await setEditorCode(
        page,
        "int alpha_pipeline(int value) { return value + 42; }",
    );

    await expect(page.getByRole("radio", { name: "AST" })).toBeChecked();
    await expect(page.getByRole("button", { name: "Build AST" })).toBeEnabled();
    await page.keyboard.press("Control+Enter");

    const graph = page.getByTestId("analysis-graph");
    await expect(graph).toContainText("alpha_pipeline");
    const svg = graph.locator("svg");
    await expect(svg).toBeVisible();
    if (process.env.CAPTURE_README_SCREENSHOT === "true") {
        await page.screenshot({
            path: resolve("../docs/assets/ast-viewer.png"),
            fullPage: true,
        });
    }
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

test("switches between graph kinds without retaining the old graph", async ({
    page,
}) => {
    await page.goto("/");
    await setEditorCode(
        page,
        "int choose(int value) { if (value > 0) return 1; return 0; }",
    );

    await page.getByRole("button", { name: "Build AST" }).click();
    const graph = page.getByTestId("analysis-graph");
    await expect(graph).toContainText("IfStmt");

    await page.getByRole("radio", { name: "CFG" }).check();
    await expect(page.getByText("CFG graph")).toBeVisible();
    await expect(
        page.getByText("Enter C++ code and select Build CFG"),
    ).toBeVisible();
    await expect(graph).toHaveCount(0);

    await page.getByRole("button", { name: "Build CFG" }).click();
    const cfgGraph = page.getByTestId("analysis-graph");
    await expect(cfgGraph).toContainText("choose");
    await expect(cfgGraph).toContainText("Entry");
    await expect(cfgGraph).toContainText("Exit");
    await expect(cfgGraph).toContainText("true");
    await expect(cfgGraph).toContainText("false");
    await expect(cfgGraph).not.toContainText("IfStmt");

    await page.getByRole("radio", { name: "CDG" }).check();
    await expect(page.getByText("CDG graph")).toBeVisible();
    await expect(
        page.getByText("Enter C++ code and select Build CDG"),
    ).toBeVisible();
    await expect(cfgGraph).toHaveCount(0);

    await page.getByRole("button", { name: "Build CDG" }).click();
    const cdgGraph = page.getByTestId("analysis-graph");
    await expect(cdgGraph).toContainText("choose");
    await expect(cdgGraph).toContainText("Entry");
    await expect(cdgGraph).toContainText("Exit");
    await expect(cdgGraph).toContainText("true");
    await expect(cdgGraph).toContainText("false");
});

test("changes CDG layers without rebuilding or moving the focused CFG", async ({
    page,
}) => {
    await page.goto("/");
    await setEditorCode(
        page,
        "int choose(int value) { if (value > 0) return 1; return 0; } int zero() { return 0; }",
    );

    const analysis = page.getByTestId("analysis-graph");
    const svg = analysis.locator("svg");
    const nodePositions = () =>
        svg.locator("g.node").evaluateAll((nodes) =>
            nodes
                .map((node) => {
                    const text = node.querySelector("text");
                    return [
                        node.querySelector("title")?.textContent,
                        text?.getAttribute("x"),
                        text?.getAttribute("y"),
                    ];
                })
                .sort(),
        );

    await page.getByRole("radio", { name: "CFG" }).check();
    await page.getByRole("button", { name: "Build CFG" }).click();
    await expect(svg.locator("g.cluster")).toHaveCount(2);
    const cfgPositions = await nodePositions();
    const cfgViewBox = await svg.getAttribute("viewBox");

    await page.getByRole("radio", { name: "CDG" }).check();
    await page.getByRole("button", { name: "Build CDG" }).click();
    const layerControls = analysis.getByRole("group", { name: "Graph layers" });
    await expect(
        layerControls.getByRole("button", { name: "Both" }),
    ).toHaveAttribute("aria-pressed", "true");
    const dependencyEdges = svg.locator("g.cdg-edge");
    await expect(dependencyEdges.first()).toBeHidden();
    await layerControls
        .getByRole("button", { name: "Show all dependencies" })
        .click();
    await expect(
        svg
            .locator(
                "g.cdg-edge:visible, g.cfg-edge[data-shared-branch]:visible",
            )
            .first(),
    ).toBeVisible();
    expect(await nodePositions()).toEqual(cfgPositions);
    await expect(svg).toHaveAttribute("viewBox", cfgViewBox!);

    const focus = analysis.getByRole("combobox", {
        name: "Focused function graph",
    });
    await focus.selectOption("0");
    const focusedViewBox = await svg.getAttribute("viewBox");
    expect(focusedViewBox).not.toBe(cfgViewBox);
    await svg.evaluate((element) =>
        element.setAttribute("data-existing-graph", "true"),
    );
    let analysisRequests = 0;
    page.on("request", (request) => {
        if (request.method() === "POST" && request.url().includes("/api/v1/")) {
            analysisRequests += 1;
        }
    });

    await layerControls.getByRole("button", { name: "CFG" }).click();
    await expect(svg.locator("g.cdg-edge").first()).toBeHidden();
    const branch = svg.getByRole("button", {
        name: "Show dependent nodes: true",
        exact: true,
    });
    const hitPosition = await branch
        .locator(".dependency-hit-area")
        .evaluate((element) => {
            const path = element as SVGPathElement;
            const matrix = path.getScreenCTM()!;
            const middle = path.getTotalLength() / 2;
            const point = path.getPointAtLength(middle).matrixTransform(matrix);
            const next = path
                .getPointAtLength(middle + 1)
                .matrixTransform(matrix);
            const dx = next.x - point.x;
            const dy = next.y - point.y;
            const length = Math.hypot(dx, dy);
            return {
                x: point.x - (3 * dy) / length,
                y: point.y + (3 * dx) / length,
            };
        });
    await page.mouse.click(hitPosition.x, hitPosition.y);
    await expect(branch).toHaveAttribute("aria-pressed", "true");

    await layerControls.getByRole("button", { name: "CDG" }).click();
    await expect(svg.locator("g.cfg-edge").first()).toBeHidden();
    await expect(
        svg.locator("g.cdg-edge.dependency-related").first(),
    ).toBeVisible();
    await layerControls.getByRole("button", { name: "Both" }).click();
    await expect(svg.locator("g.cfg-edge").first()).toBeVisible();
    await layerControls
        .getByRole("button", { name: "Clear selection" })
        .click();
    await expect(dependencyEdges.first()).toBeHidden();
    await expect(svg).toHaveAttribute("viewBox", focusedViewBox!);
    await expect(svg).toHaveAttribute("data-existing-graph", "true");
    await expect(focus).toHaveValue("0");
    expect(await nodePositions()).toEqual(cfgPositions);
    expect(analysisRequests).toBe(0);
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
        page.getByRole("button", { name: "Build CFG" }).click(),
    ]);
    expect(request.postDataJSON()).toEqual({ code });

    const graph = page.getByTestId("analysis-graph");
    const viewport = graph.getByTestId("graph-viewport");
    const binding = graph.getByText(/^const int Value = \*%begin\d+$/);
    await expect(binding).toHaveCount(2);
    await expect(graph.getByText("throws", { exact: true })).toHaveCount(5);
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

test("draws each shared branch once when showing both layers", async ({
    page,
}) => {
    await page.goto("/");
    await page
        .getByRole("combobox", { name: "Load example" })
        .selectOption("branches");
    await page.getByRole("radio", { name: "CDG" }).check();
    await page.getByRole("button", { name: "Build CDG" }).click();

    const graph = page.getByTestId("analysis-graph");
    const layers = graph.getByRole("group", { name: "Graph layers" });
    const ternary = graph
        .locator("g.node")
        .filter({
            has: page.getByText("Ready", { exact: true }),
        })
        .nth(1);
    await expect(ternary.locator("title")).toHaveText(
        "Ready (ImplicitCastExpr)",
    );
    await ternary.press("Enter");

    const sharedBranches = graph.locator(
        ".cfg-edge[data-shared-branch].dependency-related:visible",
    );
    const dependencies = graph.locator(".cdg-edge.dependency-related:visible");
    await expect(sharedBranches).toHaveCount(2);
    await expect(dependencies).toHaveCount(0);
    const titles = await sharedBranches.locator("title").allTextContents();
    expect(titles.sort()).toEqual([
        "CFG + CDG · Ready → false",
        "CFG + CDG · Right == 0 → false",
    ]);

    await layers.getByRole("button", { name: "CDG", exact: true }).click();
    await expect(sharedBranches).toHaveCount(0);
    await expect(dependencies).toHaveCount(2);
});

// FIXME(litvinovmitch11): unmute test
//
// test("keeps the exception path subdued while highlighting five catch dependencies", async ({
//     page,
// }) => {
//     await page.goto("/");
//     await page
//         .getByRole("combobox", { name: "Load example" })
//         .selectOption("range_for");
//     await page.getByRole("radio", { name: "CDG" }).check();
//     await page.getByRole("button", { name: "Build CDG" }).click();
//     const graph = page.getByTestId("analysis-graph");
//     await graph
//         .getByRole("combobox", { name: "Focused function graph" })
//         .selectOption("1");
//     await expect(graph.locator("#cluster_0")).toBeHidden();
//     await expect(graph.locator("#cluster_1")).toBeVisible();
//     const catchReturn = graph
//         .getByText("return -1", { exact: true })
//         .locator("..");
//     await expect(catchReturn.locator("title")).toHaveText("return -1");
//     await catchReturn.press("Enter");

//     await expect(
//         graph.locator(
//             ".cdg-edge.exceptional-control.dependency-related:visible",
//         ),
//     ).toHaveCount(5);
//     const exceptionFlow = graph.locator(".cfg-edge:visible").filter({
//         has: page.getByText("throws", { exact: true }),
//     });
//     await expect(exceptionFlow).toHaveCount(5);
//     await expect(exceptionFlow.first()).toHaveCSS("opacity", "0.42");
//     await expect(
//         graph.getByText("exception dispatch", { exact: true }),
//     ).toBeVisible();
// });

test("shows one shared exceptional arrow in Both and keeps direct throws in CFG", async ({
    page,
}) => {
    await page.goto("/");
    await page
        .getByRole("combobox", { name: "Load example" })
        .selectOption("exceptions_and_labels");
    await page.getByRole("radio", { name: "CDG" }).check();
    await page.getByRole("button", { name: "Build CDG" }).click();

    const graph = page.getByTestId("analysis-graph");
    const layers = graph.getByRole("group", { name: "Graph layers" });
    const focus = graph.getByRole("combobox", {
        name: "Focused function graph",
    });
    await focus.selectOption({ label: "parseOrDefault : int (int)" });
    await layers.getByRole("button", { name: "Show all dependencies" }).click();
    const sharedFlow = graph
        .locator('g.exceptional-flow[data-shared-branch="exceptional"]:visible')
        .filter({ has: page.getByText("throws", { exact: true }) });
    const sharedDependence = graph
        .locator("g.exceptional-control[data-shared-dependence]:visible")
        .filter({ has: page.getByText("throws", { exact: true }) });
    await expect(sharedFlow).toHaveCount(1);
    await expect(sharedFlow.locator("title")).toHaveText(/^CFG \+ CDG/);
    await expect(sharedDependence).toHaveCount(0);

    await layers.getByRole("button", { name: "CDG", exact: true }).click();
    await expect(sharedFlow).toHaveCount(0);
    await expect(sharedDependence).toHaveCount(1);

    await focus.selectOption({ label: "firstMatchingHandler : int (void)" });
    await expect(graph.locator("g.exceptional-control:visible")).toHaveCount(0);
    await layers.getByRole("button", { name: "Both", exact: true }).click();
    const directThrow = graph.locator("g.exceptional-flow:visible");
    await expect(directThrow).toHaveCount(1);
    await expect(directThrow).toContainText("catch const int &");
    await expect(directThrow).toHaveCSS("opacity", "1");
});

for (const kind of ["AST", "CFG", "CDG"] as const) {
    test(`maps ${kind} nodes to multiline source and back after UTF-8 text`, async ({
        page,
    }) => {
        await page.goto("/");
        await setEditorCode(
            page,
            "int choose(int x) {\n  // π 😀\n  if (x > 0)\n    return\n        42;\n  throw 0;\n}\n",
        );
        if (kind !== "AST")
            await page.getByRole("radio", { name: kind }).check();
        await page.getByRole("button", { name: `Build ${kind}` }).click();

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
        if (kind === "CDG")
            await expect(
                graph
                    .locator(
                        ".cdg-edge.dependency-related:visible, .cfg-edge[data-shared-branch].dependency-related:visible",
                    )
                    .first(),
            ).toBeVisible();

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
        if (kind !== "AST") {
            await page.getByRole("radio", { name: kind }).check();
        }
        await setEditorCode(page, "int broken(");

        const buildButton = page.getByRole("button", {
            name: `Build ${kind}`,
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
    test(`loads and explores ${example} in all three graph views`, async ({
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
            await page.getByRole("button", { name: `Build ${kind}` }).click();
            expect((await request).postDataJSON()).toEqual({ code });
            const svg = graph.locator("svg");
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
                await graph
                    .getByRole("button", { name: "Fit", exact: true })
                    .click();
                await expect(svg).toHaveAttribute("viewBox", viewBox!);
            }
        }
    });
}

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

    await page.getByRole("button", { name: "Build AST" }).click();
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
    await page.getByRole("button", { name: "Build AST" }).click();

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

    await viewport.press("Escape");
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
    await page.getByRole("button", { name: "Build AST" }).click();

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
