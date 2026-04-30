# Marketing UI Kit

Recreation of the Specter Point **marketing site** home page — the dark, cinematic register that greets prospective clients. Built as a single scrollable `index.html` with inline styles; no build step.

### What's in it
- **Navbar** — fixed, 64px tall, blurred black, logo + uppercase nav + red CTA pill.
- **Hero** — 100vh black with grid + radial glow + animated scan line, "Now Accepting Clients" pill, glitch-accented headline, dual CTA, framework namedrop strip.
- **Stats band** — 4 hairline-bordered cells: 36+ / 20+ / 100% / CO.
- **Services grid** (3) — GRC Assessments, Network Visibility, Threat Intel. Icon tile in red-10, corner-square hover accent.
- **Platform grid** (3) — Specter Aware · ARCHON · Crucible on the darker `#0A0A0A` band with mono eyebrows.
- **Process** — three numbered steps in red-hairline circles.
- **Why Us** — four denial-as-claim panels with left red stripe.
- **CTA** — centered, radial red wash behind.
- **Footer** — red-top-border, columnar link set, uppercase base line.

### Conventions lifted from the codebase
- Section padding: `py-28` (112px). Alternating `#000` / `#0A0A0A` bands with 1px hairlines between.
- Every section leads with a red `eyebrow` (`0.2em` tracked caps) before the H2.
- H2s use two-beat structure and a red accent clause — `Cybersecurity, End to End.` / `Three Steps. Zero Ambiguity.`
- Primary CTAs carry `shadow: 0 0 20px rgba(255,0,0,.2), 0 0 60px rgba(255,0,0,.1)`.
- Global `a:hover` gets a red text-glow — the site's signature micro-interaction.

### Deviations from the source
- Hero particle canvas is rendered as a **static CSS grid + radial** for file weight; the real site runs a 60-particle JS animation. Swap in if you need motion fidelity.
- Animated stat counters are **shown as final values**; real site counts up on scroll.
- 3D `/explore` variant is **not included** — that's a react-three-fiber scene and would need its own artifact.
