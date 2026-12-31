import { mount } from "svelte";
import SecurityWindow from "./ams/SecurityWindow.svelte";
import "./app.css";

mount(SecurityWindow, { target: document.getElementById("app")! });
