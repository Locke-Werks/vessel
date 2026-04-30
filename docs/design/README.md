# Specter Point Intelligence — Design System Handoff

A complete, framework-agnostic export of the Specter Point Intelligence design
system. Hand this folder to a developer (or to Claude Code) to bootstrap any
future build that needs to look and sound like Specter Point.

---

## About these files

The HTML/CSS files in this bundle are **design references**, not production
code. They are static prototypes that show:

- the exact visual contract (colors, type, radii, shadows, hover states),
- the brand's two registers (cinematic marketing vs. dense product portal),
- and the copy voice that ties them together.

**Your job is to recreate these designs in the target codebase's existing
environment** (React, Vue, SvelteKit, SwiftUI, native, etc.) using its
established patterns and component libraries. If the project is greenfield,
match the upstream stack the system was extracted from — Next.js (App Router) +
React 19 + Tailwind v4 — so the tokens map cleanly.

## Fidelity

This is a **high-fidelity** handoff. Colors are exact hex, spacing is exact
pixels, typography is named (Chakra Petch + Outfit, both on Google Fonts),
shadows and easing curves are documented. Recreate the look pixel-for-pixel
where the target framework allows.

The one place fidelity drops is the marketing site's animated WebGL/canvas
backgrounds (3D `/explore`, hero particle constellation): we ship them as
static CSS grids + radial gradients. If you need the motion fidelity, see
"Motion notes" below.

---

## What's in this bundle

```
design_handoff_specter_point/
├── README.md                  ← you are here
├── COMPONENTS.md              ← per-component visual contracts (button, card, etc.)
├── VOICE.md                   ← writing style, casing rules, copy patterns
│
├── tokens/
│   ├── colors_and_type.css    ← drop-in CSS variables + base classes
│   ├── tokens.ts              ← typed token export for TS/JS projects
│   └── tailwind.preset.cjs    ← Tailwind preset mirroring the system
│
├── assets/
│   ├── logo.png               ← primary wordmark + glyph (red on transparent)
│   ├── logo-512.png           ← square app icon
│   ├── apple-touch-icon.png
│   ├── favicon.svg
│   └── favicon-96x96.png
│
├── specimens/                 ← static HTML cards, one per concern
│   ├── color-palette.html
│   ├── color-neutrals.html
│   ├── color-semantic.html
│   ├── type-display.html
│   ├── type-body.html
│   ├── type-scale.html
│   ├── buttons.html
│   ├── badges.html
│   ├── cards.html
│   ├── inputs.html
│   ├── eyebrows.html
│   ├── shadows.html
│   ├── radii.html
│   ├── spacing.html
│   ├── logo.html
│   ├── iconography.html
│   └── motifs.html
│
└── ui_kits/
    ├── marketing/index.html   ← scrollable marketing home recreation
    └── portal/index.html      ← logged-in dashboard recreation
```

Open the two `ui_kits/*/index.html` files side-by-side first. They establish
the two tonal registers; everything else in the system is in service of them.

---

## Brand at a glance

**Specter Point Intelligence** is a Colorado-Springs cybersecurity firm + SaaS
platform serving SMBs that need real security posture (HIPAA, SOC 2, NIST CSF,
PCI DSS, CMMC, etc.) without enterprise pricing.

The system has **two registers**:

1. **Marketing** — dark, cinematic, almost noir. Animated red particle
   constellation, scan lines, glitch text on accent words. Used on the public
   site.
2. **Portal** — same palette, calmer. Sticky left sidebar, dense data, sharp
   cards, risk-tier color coding. Used inside the product.

Three named platform products live under the brand:

- **Specter Aware** — always-on Windows agent for asset/network telemetry.
- **ARCHON** — curated threat intel (CVEs, actors, sector campaigns).
- **Crucible** — AI-narrated tabletop exercises against NIST CSF 2.0.

---

## Design tokens (cheat sheet)

> Source of truth: `tokens/colors_and_type.css`, `tokens/tokens.ts`. The
> values here mirror what's in those files.

### Palette
Monochromatic black → gray → white, with **one accent: `#FF0000` Specter Red.**
That is the entire palette. Red is used *sparingly* — eyebrows, CTAs, hover
state, status dots, accent hairlines, focus rings. **Never as a block fill.**
**No blue/purple/teal anywhere. No gradient-as-color.**

| Token            | Hex / value                | Usage                                   |
| ---------------- | -------------------------- | --------------------------------------- |
| `sp-black`       | `#000000`                  | Page background                         |
| `sp-red`         | `#FF0000`                  | Accent — eyebrows, CTAs, focus, dots    |
| `sp-red-dark`    | `#CC0000`                  | Hover/press of red surfaces             |
| `sp-white`       | `#FFFFFF`                  | Headlines, primary fg                   |
| `sp-surface`     | `#0A0A0A`                  | Section bg, cards (alternates with #000)|
| `sp-elevated`    | `#141414`                  | Inputs, raised tiles                    |
| `sp-border`      | `#1F1F1F`                  | Hairlines, dividers                     |
| `sp-gray-200`    | `#D5D5D5`                  | Body primary                            |
| `sp-gray-400`    | `#8A8A8A`                  | Body secondary, nav inactive            |
| `sp-gray-600`    | `#4A4A4A`                  | Captions, footer text                   |

Alpha-layered red: `0.20`, `0.15`, `0.10`, `0.08`, `0.05`, `0.02` — used for
glows, tinted hover surfaces, accent borders.

**Semantic (status only — never decorative):**
`success #00CC66` · `warning #FFB800` · `info #0088FF` · `danger = sp-red`.

### Risk tier → color (portal)

| Tier     | Color     |
| -------- | --------- |
| Low      | `#00CC66` |
| Medium   | `#FFB800` |
| High     | `#FF0000` |
| Critical | `#CC0000` |

### Typography

- **Heading**: Chakra Petch — weights 400/500/600/700. `letter-spacing 0.025em`
  on every heading, `text-wrap: balance`.
- **Body**: Outfit — weights 300/400/500/600.
- **Mono**: system mono stack (`ui-monospace, "SF Mono", Menlo, Consolas`),
  used **only** for ≤11px product sub-labels and inline data identifiers
  (e.g. `ASMT-0214`, `CVE-2025-04821`).
- Eyebrow tracking: `0.2em` (default) or `0.3em` (hero pill).
- H1 fluid `clamp(2.75rem, 5.5vw, 4.5rem)`, H2 `clamp(1.875rem, 3.5vw, 3rem)`.

Both Chakra Petch and Outfit are on Google Fonts — load via
`next/font/google` or `<link>`/`@import`.

> ⚠️ The wordmark in `assets/logo.png` is set in a custom display face (not
> Chakra Petch). **Always use the supplied PNG.** Never reset the wordmark in
> live text.

### Radii — the system is sharp

- `2px` (`--radius-sm`) is the **default for everything**: buttons, cards,
  badges, inputs, nav pills.
- `9999px` (full) only for status dots and step-number circles.
- **No medium radii (8/12/16px) exist anywhere in the codebase.**

### Shadows — exclusively red-glow

| Token              | Value                                                                 | Usage                       |
| ------------------ | --------------------------------------------------------------------- | --------------------------- |
| `red-glow-sm`      | `0 0 10px rgba(255,0,0,0.10)`                                         | Subtle card lift            |
| `red-glow`         | `0 0 20px rgba(255,0,0,0.15)`                                         | Primary button rest         |
| `red-glow-lg`      | `0 0 30px rgba(255,0,0,0.20), 0 0 60px rgba(255,0,0,0.10)`            | Hero CTA, big glow          |
| `card-hover`       | `0 0 20px rgba(255,0,0,0.05)`                                         | Card hover                  |

**Never** use a neutral drop shadow. There is no `shadow-md` equivalent.

### Spacing

Tailwind 4 scale. Standard section padding-y is `112px` (`py-28`), hero is
`128px` (`py-32`). Card grids `gap-8` (32px), tight metadata `gap-6` (24px).
Container max-width `1280px` with gutters `24/32/48px`.

### Borders

- Default hairline: `1px solid #1F1F1F` — every card, divider, input,
  sidebar edge.
- Accent hairline: `1px solid rgba(255,0,0,0.20)` — CTAs, eyebrow pills.
- Footer top: `1px solid rgba(255,0,0,0.30)` — brighter, site-closing rule.
- **No double, dotted, or dashed borders, anywhere.**

### Easing & motion

Limited and intentional. No bounces, springs, or overshoot.

- `ease-out` — entries, stat counts.
- `cubic-bezier(0.05, 0.7, 0.1, 1)` — particle burst (damped decelerate).
- `cubic-bezier(0.4, 0, 0.2, 1)` — detail-overlay slide-in.
- Marketing timings: 0.7s scroll-fade-up, 2s stat counter, 4s glitch pulse,
  8s scan line, 1.8s particle burst.
- Portal: transitions only — color/border hovers, 200–300ms. **No motion.**

---

## Layout & screen specs

### Marketing page anatomy

```
[ navbar fixed 64px ]
[ hero — min-height 100vh, padding 160/32/120; grid+radial bg; scan line ]
[ stats band — 4 hairline cells, py-20 ]
[ services grid — 3 cards, py-28 ]
[ platform grid — 3 cards on alt #0A0A0A band ]
[ process — 3 numbered red-circle steps ]
[ why us — 4 denial-as-claim panels ]
[ cta — centered, radial red wash ]
[ footer — red top border ]
```

Bands alternate `#000` / `#0A0A0A` strictly, with a `1px #1F1F1F` divider
between. Every section leads with a red eyebrow → H2 → optional short paragraph.

### Portal page anatomy

```
┌──────────┬─────────────────────────────────────────┐
│ sidebar  │ topbar (crumb + H1 + search + avatar)   │
│ 260px    ├─────────────────────────────────────────┤
│ sticky   │ risk banner (4 hairline cells)          │
│          ├─────────────────────────────────────────┤
│          │ active assessments panel · quick actions│
│          ├─────────────────────────────────────────┤
│          │ subscription card · ARCHON feed         │
└──────────┴─────────────────────────────────────────┘
```

Sidebar has 9 module groups (Dashboard, Cybersecurity, Network, Threat Intel,
Tabletop, Compliance, Billing, Admin, Account). Active state is a red-tinted
filled pill (`bg rgba(255,0,0,0.10) / fg #FF0000`).

---

## Component specs

See **`COMPONENTS.md`** for detailed contracts (resting state, hover/active,
sizing tables) for: Button, Card, Badge, Input, Eyebrow, Navigation,
Section/Layout, Stat band, Process steps, Iconography, Logo, and the global
hover signature.

---

## Voice & content

See **`VOICE.md`** for casing rules, person/address conventions, the recurring
rhetorical patterns (denial-as-claim, two-beat headlines, framework
name-drops), and a copy don't list.

The TL;DR: **operator-confident.** Methodical, direct, discreet. Zero emoji.
No exclamation points. Headlines have periods. Eyebrows are red and
ALL-CAPS-tracked. The signature "We don't…" denial-claim should appear roughly
once per marketing section.

---

## Iconography

- **Library**: `lucide-react` ~0.577. Use this for any icon need. Stroke-only,
  `viewBox 0 0 24 24`, `strokeWidth 1.5` (decorative) or `2` (UI).
- **No emoji. No icon fonts. No PNG icons** for UI.
- Icon tiles in cards: `40–56px` square, `bg rgba(255,0,0,0.10)`, icon color
  `#FF0000`, scales `1.1×` on card hover.

---

## Motion notes (if you need full fidelity)

The marketing site's hero in production runs a `<canvas>` animation: 60×60
grid + 60 red-tinted particles (opacity 0.1–0.6, size 0.5–2.5px) connected with
thin red lines under 150px apart. Two radial gradients at 30/50 and 70/30
percent give ambient glow. A 2px red bar translates top-to-bottom every 8s at
1.5% opacity as a scan line.

The `/explore` page is a react-three-fiber scene with `drei` ScrollControls
over 6 pages, Bloom postprocessing at intensity 0.8, magnetic hover transforms
on cards. **Not included in this bundle** — it would need its own artifact.

---

## Implementation checklist

When standing up a new Specter Point feature in a real codebase:

- [ ] Add Chakra Petch + Outfit via `next/font/google` (or your framework's font loader)
- [ ] Drop `tokens/colors_and_type.css` (or import `tokens/tokens.ts` / register
      the Tailwind preset)
- [ ] Place the noise overlay once at app root (`fixed inset-0 z-50 pointer-events-none opacity-0.03`)
- [ ] Wire up the global `a:hover, button:hover` red text-glow rule
- [ ] Use only `border-radius: 2px` for everything except dots/step circles
- [ ] Use only red-glow shadows; never neutral drop shadows
- [ ] Pull icons from `lucide-react` only
- [ ] Use `assets/logo.png` for the brand mark — never reset in text
- [ ] Apply alternating `#000` / `#0A0A0A` section banding with hairline dividers
- [ ] Lead every marketing section with a red eyebrow + H2 in two-beat form
- [ ] Match risk tier → color in any portal status surface

---

## Files in this bundle

The HTML/CSS specimens and UI kits are intended as **read-only references**.
Open them in a browser to see the live styles, then translate to your
framework's components.

Files of note:

- `tokens/colors_and_type.css` — paste-in-able CSS variables and base classes.
- `tokens/tokens.ts` — TS export of every token; safe to import directly.
- `tokens/tailwind.preset.cjs` — `presets: [...]` entry for Tailwind.
- `specimens/*.html` — atomic visual specimens, one concern each.
- `ui_kits/marketing/index.html` — full marketing page recreation.
- `ui_kits/portal/index.html` — dashboard recreation with sidebar.
- `assets/*` — brand marks. The PNG logo is the canonical wordmark.

A developer who wasn't in the original conversation should be able to
implement Specter Point UI from this folder alone. If anything is ambiguous,
the live HTML in `ui_kits/` is the tiebreaker.
