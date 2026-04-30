/**
 * Specter Point Intelligence — Tailwind preset
 * Drop into tailwind.config.{js,ts}: `presets: [require('./design_handoff_specter_point/tokens/tailwind.preset.cjs')]`
 *
 * The codebase is on Tailwind v4 with @theme inline directives, but this v3-style preset
 * works for any project. Adjust as needed.
 */
module.exports = {
  theme: {
    extend: {
      colors: {
        sp: {
          black:    "#000000",
          red:      "#FF0000",
          "red-dark": "#CC0000",
          white:    "#FFFFFF",
          surface:  "#0A0A0A",
          elevated: "#141414",
          border:   "#1F1F1F",
          "gray-200": "#D5D5D5",
          "gray-400": "#8A8A8A",
          "gray-600": "#4A4A4A",
        },
        success: "#00CC66",
        warning: "#FFB800",
        info:    "#0088FF",
      },
      fontFamily: {
        heading: ['"Chakra Petch"', "ui-sans-serif", "system-ui", "sans-serif"],
        body:    ['"Outfit"', "ui-sans-serif", "system-ui", "sans-serif"],
        mono:    ["ui-monospace", '"SF Mono"', "Menlo", "Consolas", "monospace"],
      },
      letterSpacing: {
        heading: "0.025em",
        eyebrow: "0.2em",
        caps:    "0.3em",
      },
      borderRadius: {
        sm:   "2px",
        DEFAULT: "2px",
        none: "0",
        full: "9999px",
      },
      boxShadow: {
        "red-glow-sm": "0 0 10px rgba(255, 0, 0, 0.10)",
        "red-glow":    "0 0 20px rgba(255, 0, 0, 0.15)",
        "red-glow-lg": "0 0 30px rgba(255, 0, 0, 0.20), 0 0 60px rgba(255, 0, 0, 0.10)",
        "card-hover":  "0 0 20px rgba(255, 0, 0, 0.05)",
      },
      maxWidth: {
        "container": "1280px",
      },
      transitionTimingFunction: {
        "particle-burst": "cubic-bezier(0.05, 0.7, 0.1, 1)",
        "overlay-in":     "cubic-bezier(0.4, 0, 0.2, 1)",
      },
    },
  },
};
