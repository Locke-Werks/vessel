# Component Specifications

Specifications for every recurring UI element in the Vessel design system. Each
section gives the resting visual contract, hover/active states, and exact token
values. Pair this with `tokens/tokens.ts` and the live HTML specimens in
`specimens/`.

> Recreate these in your codebase's existing component framework (React + your
> own primitives, Vue, SwiftUI, etc.). Do not ship the HTML mocks directly.

---

## Button

The button is the most-used component and carries the brand's red accent. There
are four variants — **primary, secondary, ghost, danger** — and three sizes —
**sm, md (default), lg**.

### Shared

- Font: `Chakra Petch`, weight 600
- Text: `UPPERCASE`, `letter-spacing: 0.025em` (sm/md) or `0.05em` (lg)
- `border-radius: 2px`
- `transition: all 200ms ease-out`
- `display: inline-flex; align-items: center; justify-content: center;`
- Disabled: `opacity: 0.4; pointer-events: none;`
- Focus ring: `outline: 1px solid #FF0000; outline-offset: 2px;`

### Sizes

| Size | Padding         | Font size | Notes                                       |
| ---- | --------------- | --------- | ------------------------------------------- |
| sm   | `8px 16px`      | 13px      | Used for inline actions, "Resume →" links.  |
| md   | `12px 24px`     | 14px      | Default. Sign In, Manage, etc.              |
| lg   | `16px 28–32px`  | 16px      | Hero CTAs, primary marketing actions.       |

### Variants

**Primary** — `bg #FF0000 / fg #FFFFFF`. Resting `box-shadow: 0 0 10px rgba(255,0,0,.10)` (sm/md) or `0 0 20px rgba(255,0,0,.20), 0 0 60px rgba(255,0,0,.10)` (lg). Hover `bg #CC0000` + escalate shadow one tier. Press: stays at `#CC0000`, no transform.

**Secondary** — `bg transparent / border 1px #1F1F1F / fg #D5D5D5`. Hover `border #FF0000 / fg #FFFFFF`.

**Ghost** — `bg transparent / fg #8A8A8A`. Hover `fg #FFFFFF` + the global red text-glow rule.

**Danger** — `bg rgba(255,0,0,.10) / fg #FF0000 / border 1px rgba(255,0,0,.20)`. Hover `bg rgba(255,0,0,.15)`.

### Microinteraction (marketing only)

Primary buttons emit a small particle burst from the top-left and top-right
corners on hover — red dots radiate upward over `1.8s` with
`cubic-bezier(0.05, 0.7, 0.1, 1)`. Skip this in dense product surfaces.

---

## Card

Two card variants — **default** and **hero**. Both share sharp corners and
red-glow hover shadows.

**Default**

```
border-radius: 2px;
border: 1px solid #1F1F1F;
background: #0A0A0A;       /* sp-surface */
padding: 24px;             /* p-6 */
transition: border-color 200ms, box-shadow 200ms;
/* Hover */
border-color: rgba(255,0,0,0.30);
box-shadow: 0 0 20px rgba(255,0,0,0.05);
```

**Hero (marketing service cards)**

- `padding: 32px;`
- Icon tile inside the card: `56×56px`, `border-radius: 2px`,
  `background: rgba(255,0,0,0.10)`, icon color `#FF0000`, scales `1.1×` on hover.
- Hover adds a 45°-rotated red square in the top-right corner that translates
  inward by ~8px.
- Hover applies a faint top-down red gradient overlay `linear-gradient(180deg, rgba(255,0,0,0.04), transparent 60%)`.

**Glass card** (only used in `/explore` 3D scene)

```
background: rgba(15,15,15,0.22);
backdrop-filter: blur(6px);
box-shadow:
  inset 0 1px 0 rgba(255,255,255,0.06),
  inset 0 0 40px rgba(255,0,0,0.02);
```

---

## Badge

For risk tiers, status, and short metadata.

```
display: inline-flex; align-items: center; gap: 6px;
padding: 4px 10px;
border-radius: 2px;
border: 1px solid <tier-color, alpha 0.30>;
background: <tier-color, alpha 0.10>;
color: <tier-color>;
font-family: "Chakra Petch"; font-size: 11px; font-weight: 600;
text-transform: uppercase; letter-spacing: 0.15em;
```

**Risk tier mapping**

| Tier     | Color     | Token       |
| -------- | --------- | ----------- |
| Low      | `#00CC66` | `success`   |
| Medium   | `#FFB800` | `warning`   |
| High     | `#FF0000` | `red`       |
| Critical | `#CC0000` | `red-dark`  |

A leading `8×8px` circle dot is optional. Animate the dot with a 2s pulse
(opacity 1 → 0.4 → 1) for live/active states only.

---

## Input

Text inputs, select, textarea share the same shell.

```
background: #141414;             /* sp-elevated */
border: 1px solid #1F1F1F;
border-radius: 2px;
padding: 10px 12px;
color: #FFFFFF;
font-family: "Outfit"; font-size: 14px;
transition: border-color 200ms;
```

- Placeholder `color: #4A4A4A`.
- Focus: `border-color: #FF0000; outline: none;` (outline replaced by border tint).
- Error: `border-color: #FF0000; ::after` shows error message in `font-mono`,
  `color: #FF0000`, `font-size: 11px; letter-spacing: 0.1em`.
- Label sits above, `Chakra Petch`, weight 500, 12px, uppercase, `letter-spacing: 0.2em`, color `#8A8A8A`.

---

## Eyebrow

The signature label. Three forms:

**Plain eyebrow** — used above every section H2.
```
font-family: "Chakra Petch"; font-size: 12px; font-weight: 600;
text-transform: uppercase; letter-spacing: 0.2em;
color: #FF0000;
```

**Pill eyebrow** — used in hero and CTAs.
```
display: inline-flex; align-items: center; gap: 8px;
padding: 8px 16px;
border: 1px solid rgba(255,0,0,0.20);
background: rgba(255,0,0,0.05);
border-radius: 2px;
/* + same type as plain, but letter-spacing: 0.3em */
```
Often paired with a leading 8px pulsing red dot.

**Mono micro-label**: sits above product or component names (Vessel Host, Vessel Client).
```
font-family: ui-monospace, ...; font-size: 11px;
text-transform: uppercase; letter-spacing: 0.2em;
color: #FF0000;
```

---

## Navigation

### Marketing navbar

- Fixed top, height `64px`, full width.
- Background `rgba(0,0,0,0.95)` + `backdrop-filter: blur(8px)`.
- Bottom border `1px solid #1F1F1F`.
- Inner: `max-width: 1280px`, gutters `32px`, `flex justify-between align-center`.
- Logo height `32px` on left.
- Nav `<ul>` (right of logo): `gap: 32px`, items follow `sp-nav-link` style:
  Chakra Petch 12–14px, weight 500, uppercase, `letter-spacing: 0.2em`,
  `color: #8A8A8A`. Hover `color: #FFFFFF` + global red text-glow.
- Far right: a primary button (often "Sign In" or "Start an Assessment").

### Portal sidebar

- Fixed left, width `260px`, sticky `top: 0`, full height, `overflow-y: auto`.
- Background `#0A0A0A`, right border `1px solid #1F1F1F`.
- Brand block at top: logo `26px`, padding `4px 20px 20px`, bottom hairline.
- Group label: `Chakra Petch` 10px weight 600, uppercase, tracked `0.2em`, `color: #4A4A4A`, padded `16px 12px 6px 20px`.
- Nav row: `display: flex; align-items: center; gap: 12px;`
  padding `9px 20px`, `margin: 0 8px`, `border-radius: 2px`,
  `color: #8A8A8A`, font Chakra Petch 13px weight 500.
- Inactive hover: `bg #141414; color: #FFFFFF;`
- **Active**: `bg rgba(255,0,0,0.10); color: #FF0000;` — a filled red-tinted pill.
- Icons inside rows: 16px, strokeWidth 2, color inherited.

---

## Section / Layout

Marketing pages are vertical compositions of full-width **bands**.

```
section {
  padding: 112px 32px;          /* py-28, gutters scale 24/32/48 */
  border-bottom: 1px solid #1F1F1F;
}
section.alt { background: #0A0A0A; }   /* alternate */
.inner { max-width: 1280px; margin: 0 auto; }
```

- Hero overrides padding to `160px 32px 120px` (top extra-tall to clear navbar).
- Stat bands tighten to `py-20`.
- About/long-form prose constrains width to `max-w-3xl` (768px).

Every section that introduces new content leads with eyebrow → H2 → optional
short paragraph, then the grid/content.

---

## Stat band

A horizontal row of 3–4 numeric cells, hairline-bordered.

- 4-column grid, no gaps.
- Each cell: `padding: 24px 28px;` `border-right: 1px solid #1F1F1F;` (last: no right border). Outer border `1px solid #1F1F1F` wraps the band.
- Label: `Chakra Petch` 10–12px uppercase, tracked `0.2em`, `color: #8A8A8A`, margin-bottom `12px`.
- Value: `Chakra Petch` weight 700, 32–48px, `color: #FFFFFF`. Trailing accent
  (`+`, `.`, `%`) rendered in `#FF0000`.
- Optional sub-line below value: `Outfit` 12px, `color: #8A8A8A`, with deltas in
  `#00CC66` (down/good) or `#FF0000` (up/bad).

Animated counters: count from 0 → final on first scroll into viewport, 2s
`ease-out-cubic`, IntersectionObserver triggered.

---

## Process steps

A row of 3 numbered cards used for "how we work."

- Number badge: `96×96px` circle (`border-radius: 9999px`),
  `border: 1px solid rgba(255,0,0,0.20)`, big numeral inside in
  `Chakra Petch` weight 700, 36px, `color: #FF0000`.
- Title under the badge: `Chakra Petch` 18px weight 600.
- Body: `Outfit` 14–16px, `color: #8A8A8A`.
- Optional thin red hairline connector between badges (1px,
  `rgba(255,0,0,0.15)`).

---

## Iconography

- **Library**: `lucide-react` ~0.577 (npm) for any framework that has React
  available; otherwise use lucide as inline SVGs (the marketing site does this).
- All icons: `viewBox="0 0 24 24"`, `fill="none"`, `stroke="currentColor"`,
  `strokeWidth: 1.5` (decorative) or `2` (UI affordance).
- Sizes: `16px` (sidebar), `20px` (inline UI), `24px` (default), `28px` (service
  card icon tiles), `40–56px` icon tiles (inside `bg rgba(255,0,0,0.10)`).
- **No emoji.** **No icon fonts.** **No PNG icons.** Color comes from a parent
  `text-sp-red` or whatever role color is in play.

---

## Logo

Use `assets/logo.png` (or `logo-512.png` for square placements). It is the Vessel ship
mark, the same art as the app icon. **Never redraw or recolor it.** Minimum clear space equals
the logo's cap height on all sides. Place only on `#000` or `#0A0A0A`. Never on
red, never on white, never inside a frosted/photographic surface.

---

## Global ::hover signature

A site-wide CSS rule attaches the brand's signature interaction to every link
and button: a soft red text-glow.

```css
a:hover, button:hover {
  text-shadow: 0 0 10px rgba(255,0,0,0.5), 0 0 20px rgba(255,0,0,0.2);
  transition: text-shadow 300ms ease-out;
}
```

Keep this. It is the cheapest, most-recognizable micro-detail in the system.

---

## Background motifs

Three composable layers that show up across the system:

1. **Noise overlay** — `position: fixed; inset: 0; z-index: 50; pointer-events: none; opacity: 0.03;` filled with SVG `feTurbulence type="fractalNoise" baseFrequency="0.9"`. Apply once at app root; do not duplicate per page.
2. **Grid + radial** — for hero/explore sections. 60×60 grid drawn from two `linear-gradient(rgba(255,0,0,0.04) 1px, transparent 1px)` layers, layered over two large red `radial-gradient`s at 30/50 and 70/30 percent.
3. **Scan line** — a 2px horizontal red bar, animated `translateY(-10px → 100vh)` over `8s linear infinite`, opacity peaks at `0.15`. Decorative; never blocks interaction.
