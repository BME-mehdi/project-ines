# Repository Guidelines

## Project Structure & Module Organization

This repository currently contains the project context and source materials for a proposed cerebral CT iodinated contrast management app. `CONTEXT.md` is the working brief: it records scope, clinical rules, open questions, and next steps. Reference PDFs and the PowerPoint deck sit in the repository root. There is no application source, test directory, or asset tree yet; the technology stack remains undecided. Keep new research notes and design documents clearly named, and keep original reference files intact.

## Build, Test, and Development Commands

Prerequisites: CMake ≥ 3.22, Ninja, a C++20 compiler, Qt 6 (Core, Widgets, PrintSupport), SQLite3, GoogleTest; Node.js for the deck; LibreOffice + `pdftoppm` for deck QA.

```bash
cmake -S app -B app/build -G Ninja && cmake --build app/build   # build the Qt app and tests
(cd app/build && ctest)                                          # unit tests + vignettes (writes vignette_results.md)
app/build/ines_contrast_app --capture app/tests/vignettes/N3.json presentation/assets/screens  # synthetic screenshots
(cd presentation && npm install && node build_deck.js)          # rebuild Presentation_PCI_IRA.pptx
```

`build_deck.js` refuses unverified source keys and reads `app/build/vignette_results.md`, so run `ctest` first. For document changes, check that Markdown links, tables and French accents render correctly.

## Writing and Naming Conventions

Use concise Markdown with descriptive headings, short paragraphs, and tables for rules or comparisons. Preserve French clinical terminology where it matches source materials, and define abbreviations on first use. Use UTF-8 filenames; retain existing reference filenames. For future code, follow the formatter and naming conventions adopted by its framework rather than introducing a separate style prematurely.

## Clinical Content and Sources

Treat `CONTEXT.md` as a research summary, not a substitute for its cited references or clinician approval. Attribute clinical thresholds and protocol values to their source. Keep unresolved contradictions and unverified claims visibly marked; do not present assumptions as validated rules. Changes to decision logic should include the source, condition, alert severity, and user-facing explanation. The proposed tool supports operator judgment and must not be described as replacing it.

## Testing and Review

There are no automated tests or coverage requirements yet. Review document edits against the source files and check that they do not silently resolve open clinical questions. Once software is added, document test locations, naming patterns, and how to run the relevant checks; include simulated normal, at-risk, and edge cases for clinical decision rules.

## Commits and Pull Requests

Git history is unavailable in this working directory, so no existing commit convention can be confirmed. Use short, descriptive commit subjects (for example, `docs: clarify CTP protocol sources`). Pull requests should summarize the change, identify affected documents or rules, link any related task, and call out clinical claims that still need validation. Include screenshots only when changing visual materials.
