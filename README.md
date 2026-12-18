# Paper

Write white papers in Markdown, lay them out, and export them as PDF, EPUB, Word and more.
A native Omarchy app (Qt 6 / QML), themed from your Omarchy theme.

![Paper main window](share/screenshots/main.png)
![Frames and layers](share/screenshots/layers.png)

## What it does

- **Markdown that styles as you type.** `**bold**`, `*italic*`, `` `code` ``, `# headings`, lists, quotes and
  links change appearance in the editor itself, with the markers dimmed. Colors show in their real color.
  Enter continues a list and keeps the indent; Tab and Shift+Tab move lines by two spaces.
  A right-click menu holds the common formats.
- **Tabs.** Several papers open at once (Ctrl+T, Ctrl+W, Ctrl+Tab); the session reopens on the next launch.
- **Live pages beside the text.** The preview is the same renderer the PDF uses, so what you see is what you export.
- **Any system font** for body and headings, each shown in its own face, searchable.
- **Layout:** paper size (A4, Letter, A5, 6×9, Legal), margins, 1–3 columns, line spacing, justification,
  paper color, accent color, header, footer, page numbers, title page, chapters on new pages.
  Single pages can carry their own colors, header and background image (faded for readability).
- **Text color:** paint a span or a whole section from the editor's color button.
  The title page has its own text color and sizes for the title, subtitle and author.
- **Layers:** images and text placed on the page with opacity, rotation and blend modes (multiply, screen,
  overlay, ...), behind or over the text, on chosen pages (all, first, odd, `2, 4-6`). Click to select, drag to move.
  Draw a frame on the page for a picture, resize it by its corners or edges, Shift-drag to shift the picture inside,
  and pick a rectangle, rounded or ellipse frame with a border.
- **Table of contents:** put `[TOC]` on its own line (or press Ctrl+Shift+T). Page numbers are filled in.
- **Export:** PDF, EPUB, Word (.docx), OpenDocument (.odt), HTML, Markdown, plain text.

## Markdown extras

| Write | You get |
|---|---|
| `[TOC]` | a table of contents |
| `{pagebreak}` | a new page |
| `![caption\|60%](pic.png)` | an image at 60% of the text width |
| `{{#b4232a\|text}}` | that text in that color |
| `{color:#b4232a}` … `{/color}` | every section between the two lines in that color |

A colored span holds plain text; put `**bold**` or `*italic*` outside the span. The `{color:}` and
`{/color}` markers go on their own lines.

## Keys

Ctrl+N/O/S open and save, Ctrl+E export, Ctrl+B / I bold and italic, Ctrl+K link, Ctrl+1–3 headings,
Ctrl+Shift+8 / 7 / 9 lists and quote, Ctrl+Enter page break, F3 outline, F4 settings, F1 all shortcuts.

## Files

A document is one Markdown file. Fonts, page setup and layers live in its front matter (`paper:` and
`layers:` lines), so the file is still plain Markdown anywhere else. Image paths next to the file are stored
relative, so the folder can move.

## Notes on exports

- Layers appear in the preview and the **PDF**. A page whose layer uses a blend mode is written to the PDF as a
  picture (Qt's PDF writer has no blend modes); other pages keep real, selectable text.
- Per-page styles also show in the preview and the PDF only. Section colors travel with the text into
  every format that keeps formatting (PDF, EPUB, Word, ODT, HTML).
- **EPUB** uses a full-page image layer on the first page as its cover; Word, HTML and ODT carry the text,
  tables and images but not layers.
- Word gets a real contents field, which Word fills in when you open the file.
- In two or three columns a page break moves to the next column.

## Build and install

```bash
sudo pacman -S --needed cmake qt6-base qt6-declarative qt6-svg
bin/build
cmake --install build --prefix ~/.local      # adds Paper to the launcher
bin/test
```

## From a script or an agent

No window needed; all commands take `--json` and exit 0 or 1.

```bash
whitepaper check paper.md            # pages, words, headings with pages, missing images and fonts
whitepaper export paper.md out.pdf   # pdf, epub, docx, odt, html, md, txt by extension
whitepaper skill install             # installs an agent skill describing these commands
```

File dialogs adapt the portal file picker from [Omacut](https://github.com/omacom/omacut) (MIT).
