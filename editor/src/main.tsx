import { options, render } from "preact";
import { App } from "./App";
import { simBoard } from "./sim";

const root = document.getElementById("root");
if (!root) throw new Error("editor.html has no #root");
if (simBoard(location.search) !== null) document.title += " (simulated pedal)";
// One render per 16 ms, not one per MIDI message: a Space drag brings over 400 a second. Not requestAnimationFrame,
// which stops in a hidden tab.
options.debounceRendering = (render) => setTimeout(render, 16);
render(<App />, root);
