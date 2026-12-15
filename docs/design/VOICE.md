# Voice & Content Guide

Vessel's writing carries as much brand identity as its visuals do.
Use this as a reference whenever you write strings, error messages, marketing
copy, or empty states.

## Voice in one line
**Operator-confident.** A former .gov cyber operator explaining the work to
someone who needs the work done. Tight. Slightly aggressive. Never salesy.

## Three voice pillars
- **Methodical.** Rigor produces reliable results. Same process, every time.
- **Direct.** No sugar-coating. No burying bad news in appendices. No selling
  services you don't need.
- **Discreet.** Confidentiality is absolute. Tenant-scoped, never discussed
  outside the engagement.

## Casing rules

| Surface              | Rule                                                    | Example |
| -------------------- | ------------------------------------------------------- | ------- |
| Headlines (H1/H2)    | Title Case, period at end, two-beat structure          | *Cybersecurity, End to End.* |
| Eyebrows             | ALL CAPS, `letter-spacing 0.2em`, red, ≤2 words         | *WHAT WE DO* |
| Buttons              | ALL CAPS, Chakra Petch semibold                         | *START AN ASSESSMENT* |
| Nav items            | ALL CAPS, tracked                                       | *SERVICES · ABOUT · CONTACT* |
| Product sub-labels   | mono, ALL CAPS, 11px, red, above plain-case product     | `VESSEL HOST` / Always-on telemetry |
| Body                 | sentence case, contractions OK                          | *We don't sell fear.* |

## Person & address
- **"We"**: the project speaks as a collective. Never the product name as a subject in body copy.
- **"You"** — the reader. Rarely "your business"; never "the customer" or
  "the organization."
- Singular sentences land hard: *No filler.* / *Not a firehose.* / *No
  jargon, no guesswork.*

## Recurring rhetorical patterns

1. **Denial-as-claim** — at least one per marketing section.
   *No enterprise sales theater. No 200-page reports. We don't theorize about
   threats — we've operated in environments where they're real.*
2. **Two-beat headlines** — `[Bold claim]. [Reframe].`
   *Enterprise Security, Right-Sized for SMBs.* /
   *Three Steps. Zero Ambiguity.* /
   *Dangerous Competence. Quiet Confidence.*
3. **Stat formatting** — compact numerals with red `+`, `.`, or `%` suffix.
   `36+`  `20+`  `100%`  `Gov.`  `CO.`
4. **Framework name-drops** — comma-separated runs of acronyms as a trust
   signal. `HIPAA, SOC 2, NIST CSF, PCI DSS, GDPR, CMMC`.

## Glyph allowances

- **Zero emoji.** Anywhere.
- `→` / `&rarr;` for affordances: *Resume →*
- `·` middle dot for metadata separators in cards
- `&` only inside permanent labels like *Quotes & Invoices* — body copy
  spells out "and"
- No exclamation points. No ALL-CAPS shouting outside the casing rules above.
- No `™`, `®`, `©` in body — only legal footer.

## Error / empty / loading copy

- **Errors**: state what failed and the single next step. No apology theatre.
  *"Couldn't reach the agent. Check that Vessel Host is running."*
- **Empty states**: name the absence, then the action.
  *"No findings yet. Run an assessment to populate this view."*
- **Loading**: don't narrate progress unless work exceeds 5s. If you must,
  use mono labels: `SCANNING · 14s elapsed`.

## Copy don'ts (drawn from the codebase)

- ❌ "Best-in-class", "world-class", "next-generation", "AI-powered"
- ❌ "Effortless", "seamless", "delight", "magic"
- ❌ "Solutions", "stakeholders", "leverage", "synergize"
- ❌ Anything that smells like enterprise SaaS landing pages

## The vibe in one paragraph
Dark, capable, understated. No exclamation points. No breezy chatter.
Compliance is treated as a first-class craft, not a chore. Write like you've
done the work and you're explaining it once, clearly, to someone who has the
budget and the obligation to act on it.
