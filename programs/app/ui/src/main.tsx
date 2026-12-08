import { render } from "preact";
import { App } from "./app";
import { connect } from "./api";
import "./style.css";
import "./theme";

connect();
render(<App />, document.getElementById("app")!);
