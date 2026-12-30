import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

// Relative, so the site works at the root of a domain and in a folder (govijr.github.io/TUITron/) alike.
export default defineConfig({ base: "./", plugins: [react()] });
