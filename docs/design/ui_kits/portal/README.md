# Portal UI Kit

Recreation of the **logged-in client portal** — the calmer, denser register used once a client is inside the product. Built as `index.html` with inline styles.

### What's in it
- **Sidebar** (260px, sticky) — logo, grouped nav (Overview / Cybersecurity / Network / Intel & Drills / Account), active state as a red-10 filled pill with red text.
- **Topbar** — breadcrumb + personalized H1, search field, initials avatar.
- **Risk banner** — 4-cell hairline-bordered grid: Posture · Open Findings · Frameworks · Assets.
- **Active Assessments panel** — 4 rows with title, lead/due metadata, risk badge, thin progress bar, ghost button.
- **Quick Actions** — 2×2 grid of card-buttons with lucide-style icons in red.
- **Subscription card** — red-tinted panel showing Specter Aware seat utilization with a meter.
- **ARCHON feed** — threat items with colored glow-dots (red/amber/blue), mono source-tag, timestamp.

### Conventions lifted from the codebase
- Everything is `rounded-sm` (2px). No soft corners anywhere.
- Sidebar active: `bg-sp-red/10 text-sp-red`. Inactive hover: `bg-sp-surface text-sp-white`.
- Risk tier → badge color: Low → success green, Medium → warning amber, High → red, Critical → red-dark.
- Section headings inside panels use Chakra Petch 16px 600, `tracking-wide`.
- Meta rows use **mono** for identifiers (ASMT-0214, CVE-2025-04821) to visually separate data from prose.

### What this mock doesn't try to do
- No real auth, routing, or data — single static snapshot.
- The real portal has 9 modules (Dashboard, Cybersecurity, Network, Threat Intel, Tabletop, Compliance, Billing, Admin, Account); this kit covers the Dashboard landing.
- No dark/light toggle — the portal is dark-only by design.
