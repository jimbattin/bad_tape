import { render } from "preact";
import { App } from "./App";
import { simBoard } from "./sim";

const root = document.getElementById("root");
if (!root) throw new Error("editor.html has no #root");
if (simBoard(location.search) !== null) document.title += " (simulated pedal)";
render(<App />, root);
