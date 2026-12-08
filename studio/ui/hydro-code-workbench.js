/* HYDRO_CODE_WORKBENCH_V1
 * Adds editor actions and an isolated output window.
 * Does not register keyboard/input handlers on #codeInput.
 */
(() => {
  "use strict";

  if (window.__HYDRO_CODE_WORKBENCH_V1__) return;
  window.__HYDRO_CODE_WORKBENCH_V1__ = true;

  const STYLE_ID = "hydro-code-workbench-style";
  const TOOLBAR_ID = "hydro-code-workbench-toolbar";
  const OUTPUT_ID = "hydro-code-workbench-output-window";

  const styles = `
    #${TOOLBAR_ID} {
      flex: 0 0 auto;
      min-height: 42px;
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 10px;
      padding: 6px 12px;
      background: #1b2029;
      border-bottom: 1px solid #303540;
      color: #9eabbc;
      font: 12px system-ui, sans-serif;
    }
    #${TOOLBAR_ID} .hydro-wb-actions {
      display: flex;
      align-items: center;
      flex-wrap: wrap;
      gap: 6px;
    }
    #${TOOLBAR_ID} button,
    #${OUTPUT_ID} button {
      min-height: 32px;
      padding: 6px 11px;
      border: 1px solid #3a4656;
      border-radius: 7px;
      background: #252e3a;
      color: #dce8f5;
      font: 600 12px system-ui, sans-serif;
      cursor: pointer;
      touch-action: manipulation;
    }
    #${TOOLBAR_ID} button:active,
    #${OUTPUT_ID} button:active { background: #34465a; }
    #${TOOLBAR_ID} button[data-action="run"] {
      border-color: #167fa5;
      background: #075d7d;
      color: #effaff;
    }
    #${TOOLBAR_ID} button:disabled,
    #${OUTPUT_ID} button:disabled {
      opacity: .55;
      cursor: wait;
    }
    #${OUTPUT_ID} {
      position: fixed;
      inset: 0;
      z-index: 100000;
      display: none;
      align-items: center;
      justify-content: center;
      padding: 16px;
      background: rgba(3, 7, 13, .76);
      color: #e4edf7;
      font: 13px system-ui, sans-serif;
    }
    #${OUTPUT_ID}.open { display: flex; }
    #${OUTPUT_ID} .hydro-wb-window {
      display: flex;
      flex-direction: column;
      width: min(900px, 100%);
      height: min(76vh, 720px);
      min-height: 240px;
      overflow: hidden;
      border: 1px solid #35465a;
      border-radius: 12px;
      background: #101722;
      box-shadow: 0 18px 70px #000b;
    }
    #${OUTPUT_ID}.fullscreen { padding: 0; }
    #${OUTPUT_ID}.fullscreen .hydro-wb-window {
      width: 100%;
      height: 100%;
      min-height: 0;
      border: 0;
      border-radius: 0;
    }
    #${OUTPUT_ID} .hydro-wb-head,
    #${OUTPUT_ID} .hydro-wb-foot {
      display: flex;
      flex: 0 0 auto;
      align-items: center;
      justify-content: space-between;
      flex-wrap: wrap;
      gap: 8px;
      padding: 10px 12px;
      background: #192434;
    }
    #${OUTPUT_ID} .hydro-wb-head { border-bottom: 1px solid #2c3a4d; }
    #${OUTPUT_ID} .hydro-wb-foot { border-top: 1px solid #2c3a4d; }
    #${OUTPUT_ID} .hydro-wb-title {
      color: #73d6ff;
      font-size: 12px;
      font-weight: 800;
      letter-spacing: 1px;
    }
    #${OUTPUT_ID} .hydro-wb-head-actions,
    #${OUTPUT_ID} .hydro-wb-foot-actions {
      display: flex;
      flex-wrap: wrap;
      gap: 6px;
    }
    #${OUTPUT_ID} .hydro-wb-content {
      flex: 1 1 auto;
      min-height: 0;
      overflow: auto;
      padding: 14px;
      background: #0b111b;
      color: #dbe7f5;
      white-space: pre-wrap;
      overflow-wrap: anywhere;
      font: 13px/1.6 ui-monospace, SFMono-Regular, Consolas, monospace;
    }
    #${OUTPUT_ID} .hydro-wb-line { margin: 0 0 8px; }
    #${OUTPUT_ID} .hydro-wb-info { color: #a9c8e8; }
    #${OUTPUT_ID} .hydro-wb-success { color: #72e0aa; }
    #${OUTPUT_ID} .hydro-wb-error { color: #ff9292; }
    #${OUTPUT_ID} .hydro-wb-muted { color: #8291a5; }
    #${OUTPUT_ID} .hydro-wb-pre {
      margin: 0;
      white-space: pre-wrap;
      overflow-wrap: anywhere;
      font: inherit;
    }
    @media (max-width: 600px) {
      #${TOOLBAR_ID} { align-items: flex-start; flex-direction: column; }
      #${TOOLBAR_ID} .hydro-wb-actions { width: 100%; }
      #${TOOLBAR_ID} button { flex: 1 1 auto; }
      #${OUTPUT_ID} { padding: 7px; }
      #${OUTPUT_ID} .hydro-wb-window { height: 88vh; }
      #${OUTPUT_ID}.fullscreen .hydro-wb-window { height: 100%; }
    }
  `;

  function addStyles() {
    if (document.getElementById(STYLE_ID)) return;
    const style = document.createElement("style");
    style.id = STYLE_ID;
    style.textContent = styles;
    document.head.appendChild(style);
  }

  function validateStructure(source) {
    const pairs = { "(": ")", "[": "]", "{": "}" };
    const openers = new Set(Object.keys(pairs));
    const closers = new Set(Object.values(pairs));
    const stack = [];
    const issues = [];
    let quote = null;
    let quoteStart = null;
    let escaped = false;
    let lineComment = false;
    let line = 1;
    let column = 1;

    const advance = character => {
      if (character === "\n") {
        line += 1;
        column = 1;
      } else {
        column += 1;
      }
    };

    for (let i = 0; i < source.length; i += 1) {
      const character = source[i];
      const next = source[i + 1];

      if (lineComment) {
        if (character === "\n") lineComment = false;
        advance(character);
        continue;
      }

      if (quote !== null) {
        if (escaped) {
          escaped = false;
        } else if (character === "\\") {
          escaped = true;
        } else if (character === quote) {
          quote = null;
          quoteStart = null;
        }
        advance(character);
        continue;
      }

      if (character === "/" && next === "/") {
        lineComment = true;
        i += 1;
        column += 2;
        continue;
      }

      if (character === "'" || character === '"') {
        quote = character;
        quoteStart = { line, column };
        advance(character);
        continue;
      }

      if (openers.has(character)) {
        stack.push({ character, expected: pairs[character], line, column });
      } else if (closers.has(character)) {
        const latest = stack[stack.length - 1];
        if (!latest || latest.expected !== character) {
          issues.push(`Unexpected '${character}' at line ${line}, column ${column}.`);
        } else {
          stack.pop();
        }
      }

      advance(character);
    }

    if (quote !== null && quoteStart) {
      issues.push(`Unclosed ${quote === '"' ? "double" : "single"} quote opened at line ${quoteStart.line}, column ${quoteStart.column}.`);
    }

    for (let i = stack.length - 1; i >= 0; i -= 1) {
      const item = stack[i];
      issues.push(`Unclosed '${item.character}' (expected '${item.expected}') from line ${item.line}, column ${item.column}.`);
    }

    return { ok: issues.length === 0, issues };
  }

  function mount() {
    const input = document.getElementById("codeInput");
    const tabs = document.getElementById("tabs");
    const editorArea = document.querySelector(".editor-area");
    if (!input || !tabs || !editorArea) {
      console.error("Hydro Workbench: editor elements not found; UI was not mounted.");
      return;
    }
    if (document.getElementById(TOOLBAR_ID)) return;

    addStyles();

    const toolbar = document.createElement("div");
    toolbar.id = TOOLBAR_ID;
    toolbar.setAttribute("role", "toolbar");
    toolbar.setAttribute("aria-label", "Code Editor Actions");
    toolbar.innerHTML = `
      <div class="hydro-wb-actions">
        <button type="button" data-action="run">▶ Run</button>
        <button type="button" data-action="test">✓ Test</button>
        <button type="button" data-action="help">Help</button>
        <button type="button" data-action="output">Output</button>
      </div>
      <span data-role="runtime-status" class="hydro-wb-runtime-status">Runtime checked when Run is pressed</span>
    `;
    tabs.insertAdjacentElement("afterend", toolbar);

    const outputWindow = document.createElement("div");
    outputWindow.id = OUTPUT_ID;
    outputWindow.setAttribute("role", "dialog");
    outputWindow.setAttribute("aria-modal", "true");
    outputWindow.setAttribute("aria-label", "Hydro Output");
    outputWindow.innerHTML = `
      <section class="hydro-wb-window">
        <header class="hydro-wb-head">
          <strong class="hydro-wb-title">HYDRO OUTPUT</strong>
          <div class="hydro-wb-head-actions">
            <button type="button" data-action="fullscreen">Fullscreen Output</button>
            <button type="button" data-action="close">Close</button>
          </div>
        </header>
        <div class="hydro-wb-content" data-role="content" aria-live="polite">
          <div class="hydro-wb-line hydro-wb-muted">Output will appear here.</div>
        </div>
        <footer class="hydro-wb-foot">
          <span data-role="status" class="hydro-wb-muted">Ready</span>
          <div class="hydro-wb-foot-actions">
            <button type="button" data-action="copy">Copy Output</button>
            <button type="button" data-action="clear">Clear</button>
          </div>
        </footer>
      </section>
    `;
    document.body.appendChild(outputWindow);

    const content = outputWindow.querySelector('[data-role="content"]');
    const outputStatus = outputWindow.querySelector('[data-role="status"]');
    const runtimeStatus = toolbar.querySelector('[data-role="runtime-status"]');
    const runButton = toolbar.querySelector('[data-action="run"]');
    let lastOutput = "Output will appear here.";

    function activeFileName() {
      const active = tabs.querySelector(".tab.active");
      return active ? active.textContent.trim() : "current file";
    }

    function sourceText() {
      return input.value || "";
    }

    function openOutput(label) {
      if (label) {
        const heading = outputWindow.querySelector(".hydro-wb-title");
        heading.textContent = "HYDRO OUTPUT · " + label.toUpperCase();
      }
      outputWindow.classList.add("open");
      outputWindow.querySelector('[data-action="close"]').focus();
    }

    function closeOutput() {
      outputWindow.classList.remove("open", "fullscreen");
      const fullButton = outputWindow.querySelector('[data-action="fullscreen"]');
      fullButton.textContent = "Fullscreen Output";
      input.focus({ preventScroll: true });
    }

    function clearOutput() {
      content.replaceChildren();
      lastOutput = "";
    }

    function appendOutput(message, type = "info") {
      const row = document.createElement("div");
      row.className = "hydro-wb-line hydro-wb-" + type;
      row.textContent = String(message);
      content.appendChild(row);
      lastOutput += (lastOutput ? "\n" : "") + String(message);
      content.scrollTop = content.scrollHeight;
    }

    function appendCodeBlock(message) {
      const block = document.createElement("pre");
      block.className = "hydro-wb-pre";
      block.textContent = message;
      content.appendChild(block);
      lastOutput += (lastOutput ? "\n" : "") + message;
      content.scrollTop = content.scrollHeight;
    }

    function setStatus(message, type = "muted") {
      outputStatus.textContent = message;
      outputStatus.className = "hydro-wb-" + type;
    }

    function formatResult(result) {
      if (typeof result === "string") return result;
      if (result === undefined || result === null) return "Execution completed.";
      try {
        return JSON.stringify(result, null, 2) ?? String(result);
      } catch (_) {
        return String(result);
      }
    }

    async function runCode() {
      openOutput("Run");
      clearOutput();
      setStatus("Checking Runtime…");
      appendOutput("File: " + activeFileName(), "info");

      const runtime = window.HydroRuntime;
      if (!runtime || typeof runtime.run !== "function") {
        runtimeStatus.textContent = "Runtime not connected";
        appendOutput("Hydro Runtime API is not connected. No code was executed.", "error");
        appendOutput("Connect window.HydroRuntime.run(source) to enable Run.", "muted");
        setStatus("Run unavailable · Runtime not connected", "error");
        return;
      }

      runtimeStatus.textContent = "Runtime connected";
      runButton.disabled = true;
      setStatus("Running…", "info");
      appendOutput("Sending editor source to Hydro Runtime…", "info");

      try {
        const result = await runtime.run(sourceText());
        const formatted = formatResult(result);
        if (formatted) appendCodeBlock(formatted);
        setStatus("Execution completed", "success");
      } catch (error) {
        const message = error && (error.stack || error.message)
          ? (error.stack || error.message)
          : String(error);
        appendOutput(message, "error");
        setStatus("Execution failed", "error");
      } finally {
        runButton.disabled = false;
      }
    }

    function testCode() {
      openOutput("Test");
      clearOutput();
      appendOutput("Structural check · " + activeFileName(), "info");
      appendOutput("Checks only quotes, // comments, and matching (), [] and {}.", "muted");

      const result = validateStructure(sourceText());
      if (result.ok) {
        appendOutput("PASS: Structure check passed.", "success");
        appendOutput("This is not a compiler test; language semantics and runtime behavior were not checked.", "muted");
        setStatus("Passed · Structural check only", "success");
      } else {
        appendOutput("FAIL: " + result.issues.length + " structural issue(s) found.", "error");
        result.issues.forEach(issue => appendOutput("• " + issue, "error"));
        setStatus("Failed · Structural issues found", "error");
      }
    }

    const helpText = `HYDRO LANGUAGE QUICK HELP

STARTER EXAMPLE
// Welcome to Hydro Studio
import pkg official "draw"

window("My First Project")
canvas(800, 600, 60)
background("#080D1C")
color("#00D9FF")
rect(100, 120, 600, 360)
text(150, 250, "Hello Hydro", "#FFFFFF", 44)
present()

OFFICIAL PACKAGE IMPORT
import pkg official "draw"
The official package is imported with this form. In the current Hydro design,
its package commands are called directly after import (without a namespace prefix).

EDITOR KEY BEHAVIOR
• Tab inserts four spaces.
• Enter keeps the current line indentation.
• Ctrl+S / Cmd+S saves the current editor file.

LANGUAGE WORDS RECOGNIZED BY THE CURRENT EDITOR HINTS
import, pkg, official, if, else, for, while, function, return,
true, false, null

FUNCTIONS SHOWN IN THE CURRENT EDITOR / STARTER FILE
window(...), canvas(width, height, fps), background(...), color(...), rect(...), block(...), circle(...), line(...), pixel(...), text(...), present(), print(...)

COMMENTS AND STRINGS
// This is a single-line comment
print("Text goes inside quotes")

ABOUT TEST AND RUN
Test checks matching (), [] and {}, and basic quote pairing. It does not
compile Hydro or verify that a command exists.
Run sends the editor text to window.HydroRuntime.run(source). Run stays
unavailable until that Runtime API is connected.

Note: This quick help reflects syntax visible in the current Hydro Studio
source and the established official-package import design. It is not a
complete language specification.`;

    function showHelp() {
      openOutput("Help");
      clearOutput();
      appendCodeBlock(helpText);
      setStatus("Hydro language quick help", "info");
    }

    toolbar.addEventListener("click", event => {
      const button = event.target.closest("button[data-action]");
      if (!button) return;
      const action = button.dataset.action;
      if (action === "run") void runCode();
      else if (action === "test") testCode();
      else if (action === "help") showHelp();
      else if (action === "output") {
        openOutput("Output");
        setStatus("Ready", "muted");
      }
    });

    outputWindow.addEventListener("click", event => {
      if (event.target === outputWindow) {
        closeOutput();
        return;
      }
      const button = event.target.closest("button[data-action]");
      if (!button) return;
      const action = button.dataset.action;
      if (action === "close") closeOutput();
      else if (action === "clear") {
        clearOutput();
        setStatus("Cleared", "muted");
      } else if (action === "copy") {
        const text = lastOutput;
        if (navigator.clipboard && navigator.clipboard.writeText) {
          navigator.clipboard.writeText(text).then(
            () => setStatus("Output copied", "success"),
            () => setStatus("Copy failed · Select and copy the output", "error")
          );
        } else {
          setStatus("Clipboard unavailable · Select and copy the output", "error");
        }
      } else if (action === "fullscreen") {
        const enabled = outputWindow.classList.toggle("fullscreen");
        button.textContent = enabled ? "Exit Fullscreen" : "Fullscreen Output";
      }
    });

    outputWindow.addEventListener("keydown", event => {
      if (event.key === "Escape") {
        event.preventDefault();
        closeOutput();
      }
    });

    window.HydroWorkbench = {
      version: "1.0.0",
      validateStructure,
      run: runCode,
      test: testCode,
      help: showHelp
    };
  }

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", mount, { once: true });
  } else {
    mount();
  }
})();
