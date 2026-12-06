export function setSvgTooltip(group: SVGGElement, description: string) {
    const existing = group.querySelector("title");
    if (existing) {
        existing.textContent = description;
        return;
    }
    const title = group.ownerDocument.createElementNS(
        "http://www.w3.org/2000/svg",
        "title",
    );
    title.textContent = description;
    group.prepend(title);
}
