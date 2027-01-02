// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
//
// The page is complete without this: then it is in Honey, light or dark like the system.

const root = document.documentElement;
const systemDark = matchMedia("(prefers-color-scheme: dark)");
root.classList.add("js");
for (const part of document.querySelectorAll(".js-only")) part.hidden = false;

// 1. The themes of the app recolor the page, and each screenshot changes to the same theme.
const themes = ["Honey", "Matcha", "Sakura", "Tide", "Lavender", "Graphite"];
const swatches = document.querySelector(".swatches");
const look = document.querySelector(".look");
let theme = "honey";
let chosenLook = null; // null: like the system

const dark = () => (chosenLook ?? (systemDark.matches ? "dark" : "light")) === "dark";

function showShots() {
  for (const image of document.querySelectorAll("[data-shot]")) {
    image.parentElement.querySelector("source")?.remove();
    const file = `shots/${image.dataset.shot}-${theme}-${dark() ? "dark" : "light"}.webp`;
    if (image.getAttribute("src") !== file) image.src = file;
  }
}

function update() {
  root.dataset.themeName = theme;
  if (chosenLook) root.dataset.look = chosenLook;
  look.textContent = dark() ? "Show it light" : "Show it dark";
  for (const button of swatches.children) {
    const chosen = button.dataset.themeName === theme;
    button.setAttribute("aria-checked", chosen);
    button.tabIndex = chosen ? 0 : -1;
  }
  const canvas = getComputedStyle(root).backgroundColor;
  for (const meta of document.querySelectorAll("meta[name=theme-color]")) meta.content = canvas;
  showShots();
}

for (const name of themes) {
  const button = document.createElement("button");
  button.type = "button";
  button.title = name;
  button.dataset.themeName = name.toLowerCase(); // themes.css gives it the colors of its theme
  button.setAttribute("role", "radio");
  button.setAttribute("aria-label", name);
  button.append(document.createElement("span"));
  button.addEventListener("click", () => {
    theme = button.dataset.themeName;
    update();
  });
  swatches.append(button);
}
look.addEventListener("click", () => {
  chosenLook = dark() ? "light" : "dark";
  update();
});
systemDark.addEventListener("change", update);

// The arrow keys go through a group of buttons and press the next one.
function arrows(group) {
  group.addEventListener("keydown", (event) => {
    const step = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[event.key];
    const buttons = [...group.children];
    const at = buttons.indexOf(document.activeElement);
    if (!step || at < 0) return;
    event.preventDefault();
    const next = buttons[(at + step + buttons.length) % buttons.length];
    next.focus();
    next.click();
  });
}
arrows(swatches);

// 2. The kinds of files, and the distributions
function tabs(list, show) {
  for (const tab of list.children) {
    tab.addEventListener("click", () => {
      for (const other of list.children) {
        other.setAttribute("aria-selected", other === tab);
        other.tabIndex = other === tab ? 0 : -1;
      }
      show(tab);
    });
  }
  arrows(list);
}

const kinds = {
  pdf: ["Highlight text, add notes and text boxes, and draw with a pen. Ord saves it all in the PDF.", "A PDF in Ord with the bar for annotations"],
  markdown: ["The text and its page, side by side. They scroll together, and Mermaid blocks become diagrams.", "A Markdown text in Ord beside its page, with a table and a diagram"],
  table: ["A CSV file as a table. Click a column to sort it. The file stays as it is.", "A CSV file in Ord as a table with names of columns"],
  program: ["The parts and the symbols of a program or a library, and its bytes if you want them.", "A program in Ord, with facts about it and its symbols"],
};
const [formats, distributions] = document.querySelectorAll("[role=tablist]");
const panel = document.getElementById("format-shot");
tabs(formats, (tab) => {
  const kind = tab.id.replace("pick-", "");
  const image = panel.querySelector("img");
  panel.setAttribute("aria-labelledby", tab.id);
  panel.querySelector(".pick-text").textContent = kinds[kind][0];
  image.dataset.shot = kind;
  image.alt = kinds[kind][1];
  showShots();
});

const showPanel = (tab) => {
  for (const other of distributions.children) {
    document.getElementById(other.getAttribute("aria-controls")).hidden = other !== tab;
  }
};
tabs(distributions, showPanel);
showPanel(distributions.children[0]);

// 3. A button that copies the commands
for (const box of document.querySelectorAll(".panel")) {
  const button = document.createElement("button");
  button.type = "button";
  button.className = "copy";
  button.textContent = "Copy";
  button.addEventListener("click", async () => {
    try {
      await navigator.clipboard.writeText(box.querySelector("code").textContent);
      button.textContent = "Copied";
    } catch {
      button.textContent = "Select the text to copy it";
    }
    setTimeout(() => (button.textContent = "Copy"), 2000);
  });
  box.append(button);
}

update();
