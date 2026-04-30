/**
 * Specter Point Intelligence — Design Tokens
 * Framework-agnostic. Import in TS/JS or copy values to your own token system.
 *
 * Source of truth: tokens/colors_and_type.css
 * Brand rule: monochromatic black/gray/white + ONE accent (#FF0000). Do not add hues.
 */

export const colors = {
  // Brand
  black:    "#000000", // page background
  red:      "#FF0000", // signature accent — eyebrows, CTAs, focus, active state
  redDark:  "#CC0000", // hover/press of red surfaces; never as a fill at rest
  white:    "#FFFFFF", // headlines, primary fg
  surface:  "#0A0A0A", // section bg, cards (alternates with #000)
  elevated: "#141414", // inputs, raised tiles
  border:   "#1F1F1F", // hairlines (default)

  // Grays — these are the only gray ramps allowed
  gray200:  "#D5D5D5", // body primary
  gray400:  "#8A8A8A", // body secondary, nav inactive
  gray600:  "#4A4A4A", // captions, footer text

  // Alpha-layered red (for glows, tinted hover surfaces, accent borders)
  redGlow:    "rgba(255, 0, 0, 0.15)",
  redSubtle:  "rgba(255, 0, 0, 0.08)",
  red20:      "rgba(255, 0, 0, 0.20)",
  red10:      "rgba(255, 0, 0, 0.10)",
  red05:      "rgba(255, 0, 0, 0.05)",
  red02:      "rgba(255, 0, 0, 0.02)",

  // Semantic — RESERVED for status (risk tiers, subscription state). Never decorative.
  success:  "#00CC66",
  warning:  "#FFB800",
  danger:   "#FF0000", // alias of red
  info:     "#0088FF",
} as const;

export const fonts = {
  heading: '"Chakra Petch", ui-sans-serif, system-ui, sans-serif',
  body:    '"Outfit", ui-sans-serif, system-ui, sans-serif',
  mono:    'ui-monospace, "SF Mono", Menlo, Consolas, monospace',
} as const;

/** Letter-spacing — critical to brand voice. */
export const tracking = {
  heading: "0.025em", // all h1–h6
  wider:   "0.05em",
  wide:    "0.025em",
  eyebrow: "0.2em",   // ALL CAPS eyebrows + nav labels
  caps:    "0.3em",   // hero eyebrow pill, button caps where extra emphasis needed
} as const;

/** Type scale — clamp() for fluid headings, fixed sizes for body/UI. */
export const fontSize = {
  // Display / hero
  display:    "clamp(2.75rem, 5.5vw, 4.5rem)", // h1: 44–72px
  h1:         "clamp(2.75rem, 5.5vw, 4.5rem)",
  h2:         "clamp(1.875rem, 3.5vw, 3rem)",  // 30–48px
  h3:         "1.25rem",                        // 20px (card / sub-section)
  h4:         "1rem",                           // 16px
  // UI
  body:       "1rem",
  bodySm:     "0.875rem",
  bodyXs:     "0.75rem",
  eyebrow:    "0.75rem",   // 12px UPPERCASE
  monoLabel:  "0.6875rem", // 11px mono product sub-label
  buttonLg:   "1rem",
  button:     "0.875rem",
  navLabel:   "0.875rem",
} as const;

export const lineHeight = {
  display: 1.05,
  h1:      1.1,
  h2:      1.15,
  h3:      1.3,
  h4:      1.35,
  body:    1.6,
  tight:   1.5,
} as const;

export const fontWeight = {
  light:    300,
  regular:  400,
  medium:   500,
  semibold: 600,
  bold:     700,
} as const;

/** Radii — the system is sharp. 2px is the standard everywhere. */
export const radii = {
  none: "0",
  sm:   "2px",      // buttons, cards, badges, inputs, nav pills — DEFAULT
  full: "9999px",   // status dots, step-number circles, only
} as const;

/** Spacing — Tailwind 4 scale. */
export const space = {
  1:  "4px",
  2:  "8px",
  3:  "12px",
  4:  "16px",
  5:  "20px",
  6:  "24px",
  8:  "32px",
  10: "40px",
  12: "48px",
  16: "64px",
  20: "80px",
  28: "112px", // STANDARD section padding-y
  32: "128px", // HERO padding-y
} as const;

/** Layout. */
export const layout = {
  containerMax: "1280px", // max-w-7xl
  proseMax:     "672px",  // max-w-2xl — single-column text
  aboutMax:     "768px",  // max-w-3xl — long-form prose
  gutter: { sm: "24px", md: "32px", lg: "48px" },
  navHeight:    "64px",
  sidebarWidth: "260px",
} as const;

/** Shadows — exclusively red-glow. Never a neutral drop shadow. */
export const shadows = {
  redGlowSm:   "0 0 10px rgba(255, 0, 0, 0.10)",                                 // subtle card lift
  redGlow:     "0 0 20px rgba(255, 0, 0, 0.15)",                                 // primary button rest
  redGlowLg:   "0 0 30px rgba(255, 0, 0, 0.20), 0 0 60px rgba(255, 0, 0, 0.10)", // hero CTA, big glow
  cardHover:   "0 0 20px rgba(255, 0, 0, 0.05)",
  glassInset:  "inset 0 1px 0 rgba(255,255,255,0.06), inset 0 0 40px rgba(255, 0, 0, 0.02)", // 3D explore-card only
} as const;

/** Borders. */
export const borders = {
  hairline:      "1px solid #1F1F1F",            // every card, divider, input
  hairlineRed:   "1px solid rgba(255,0,0,0.20)", // accent CTAs, eyebrow pills
  footerTop:     "1px solid rgba(255,0,0,0.30)", // brighter, site-closing rule
} as const;

/** Easing — limited and intentional. No bounces, springs, or overshoot. */
export const easing = {
  out:           "cubic-bezier(0, 0, 0.2, 1)",      // entries, stat counts
  particleBurst: "cubic-bezier(0.05, 0.7, 0.1, 1)", // damped decelerate
  overlayIn:     "cubic-bezier(0.4, 0, 0.2, 1)",    // detail-overlay slide-in
} as const;

export const duration = {
  fast:   "150ms",
  base:   "200ms",
  slow:   "300ms",
  reveal: "700ms",
  count:  "2000ms",
} as const;

/** Risk tier → semantic color (used in portal). */
export const riskTier = {
  low:      colors.success, // #00CC66
  medium:   colors.warning, // #FFB800
  high:     colors.red,
  critical: colors.redDark,
} as const;

/** Z-index ladder. */
export const z = {
  base:    0,
  dropdown:10,
  sticky:  20,
  modal:   30,
  navbar:  40,
  noise:   50, // full-page noise overlay sits on top of everything
} as const;

export const tokens = {
  colors, fonts, tracking, fontSize, lineHeight, fontWeight,
  radii, space, layout, shadows, borders, easing, duration, riskTier, z,
};

export default tokens;
