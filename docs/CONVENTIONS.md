# Engineering Conventions

House style for Vessel. Follow these without exception unless a PR explicitly proposes a change.

---

## Voice in the codebase

- Comments explain *what* and *why*, not *how* — the code shows how
- Comments are technical English, written like you'd write them for a colleague picking up the codebase
- No tutorial-style preamble. No "this function does X" when the function is named `doX`
- No celebration ("woohoo, this works!"), no apology ("sorry this is hacky"), no flourish
- No emoji, anywhere — code, comments, commit messages, branch names, PRs, release notes
- No exclamation points

This is the same operator-confident register the Vessel voice guide (`docs/design/VOICE.md`) describes, applied to engineering surfaces.

## Commits

### Conventional commits, no trailers

```
feat(larynx): add WASAPI session enumeration

fix(audio): handle Opus decoder reset on packet loss

refactor(protocol): extract message framing into shared/

docs(plan): clarify Phase 2 kill criteria

chore(ci): bump WDK version pin
```

### Rules

- Subject line ≤ 72 characters
- Imperative mood ("add", "fix", "refactor" — not "added", "adds", "fixed")
- Lowercase subject after the type
- Scope in parentheses where it helps; omit where it doesn't
- Body wraps at 72 characters, separated from subject by a blank line
- No trailers. No `Co-Authored-By`. No `Signed-off-by` unless we adopt DCO formally later
- No GitHub issue auto-close keywords in the subject; reference issues in the body if needed (`Refs #123`, `Closes #456`)

### Scopes

| Scope | Use for |
|-------|---------|
| `host` | Generic host service code |
| `larynx` | WASAPI audio session monitor |
| `diaphragm` | Virtual mic driver |
| `audio` | Audio pipeline (encode/decode/transport) |
| `protocol` | Wire protocol, message definitions |
| `crypto` | Encryption, key management |
| `video` | Encoder pipeline, capture |
| `input` | Keyboard, mouse, pencil |
| `display` | SudoVDA integration, display topology |
| `webui` | Host control panel |
| `ios` | iOS client (anything in `clients/ios/`) |
| `desktop` | Desktop client (anything in `clients/desktop/`) |
| `installer` | Windows installer |
| `ci` | GitHub Actions, build scripts |
| `docs` | Documentation only |
| `chore` | Tooling, dependencies, no functional change |

## Branching

- `main` is always releasable. CI green, no known-broken state at any commit.
- Feature work: `feat/<short-kebab-name>`. Example: `feat/larynx-monitor`.
- Bugfix work: `fix/<short-kebab-name>`.
- Refactor: `refactor/<short-kebab-name>`.
- Branch names are descriptive but compact. Don't encode the issue number in the branch name; PR description has that.
- No personal branches in the shared repo. Push to your fork if you want a scratch branch.

## Pull requests

- Title follows the same format as the commit subject line
- Description references the BUILD_PLAN task ID (e.g., "Phase 2.3.1")
- Description has a "What" section (one paragraph, what this changes) and a "Why" section (one paragraph, what problem it solves)
- "Testing" section: how this was validated. "Manual smoke on Windows 11 24H2" is a valid entry; "trust me" is not.
- Linked issues use `Refs #N` for context, `Closes #N` only when this PR fully resolves the issue
- Squash merge. PR title becomes the squash commit subject; PR description body becomes the squash commit body.

## Code style — C++

- C++17 baseline. C++20 features case-by-case where the toolchain supports them and they materially improve clarity.
- `clang-format` enforced via `.clang-format` at repo root. CI fails on diff.
- Indentation: 4 spaces, no tabs.
- Braces: opening brace on the same line for functions, classes, control flow.
- Naming:
  - Types: `PascalCase`
  - Functions and methods: `camelCase`
  - Variables: `snake_case`
  - Constants: `kPascalCase`
  - Macros: `SCREAMING_SNAKE_CASE` (avoid where a `constexpr` or `inline` works)
  - File names: `snake_case.cpp`, `snake_case.h`
- Header guards: `#pragma once`. No `#ifndef VESSEL_FOO_H` triple-line guards.
- Includes: project-local first (`"vessel/foo.h"`), then third-party (`<boost/...>`), then standard library (`<string>`). Alphabetized within groups.
- No `using namespace std;` at file scope. Inside functions or local scopes is fine when it improves readability.
- `auto` where the type is obvious from the right-hand side; explicit type otherwise. Don't `auto`-blind a function signature.
- Smart pointers over raw pointers for ownership. Raw pointers for non-owning references where a reference doesn't fit.
- `[[nodiscard]]` on factory functions, anything returning a status code, anything where ignoring the return value is a bug.
- Error handling: exceptions for exceptional conditions, `std::expected`-style return types for expected-failure paths. Don't mix in a single function.

## Code style — Objective-C / Objective-C++ (iOS client)

- Modern Objective-C: `@property`, `nullability` annotations, generic collections.
- File names match the primary class: `VLAudioSessionController.m` for `VLAudioSessionController`.
- Class prefix: `VL` (Vessel) on every first-party class.
- No `id` without nullability annotation.
- Where Objective-C++ is used (.mm files), keep C++ confined to private implementation; the public ObjC interface stays pure.

## Code style — Swift (iOS client, where used)

- Swift 5.9 baseline.
- `swift-format` enforced via CI.
- File names match the primary type: `AudioSessionController.swift`.
- No global functions or variables; everything in a type or namespace enum.
- Prefer `struct` over `class` unless reference semantics are required.

## License headers

Every first-party source file (.cpp, .h, .m, .mm, .swift) starts with the GPLv3 header:

```cpp
// Vessel — productivity remote desktop
// Copyright (C) <year> Locke Werks
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 3.
//
// Distributed without warranty; see LICENSE for details.
```

`scripts/add-license.sh` prepends the header to a file. Run it on new files; CI checks that every source file has the header.

Vendored upstream code (under `host/third_party/`, `host/src/webui/vendored/`, etc.) keeps its original headers untouched.

## Testing

- Unit tests live alongside the code under test, in a `tests/` subdirectory of each component
- Test framework: GoogleTest for C++, XCTest for iOS
- Every PR that touches non-trivial logic adds or updates tests
- "Non-trivial" is judgment, but: protocol parsing, state machines, encryption, IPC primitives all qualify; UI-only code can defer
- Manual smoke testing is acceptable and documented in the PR description, but doesn't replace unit tests for the categories above

## Documentation

- Public API: every public function/class has a comment block explaining its contract — preconditions, postconditions, ownership semantics
- Internal helpers: only commented when their purpose isn't obvious from name + signature
- `docs/ARCHITECTURE.md` is updated when component boundaries change
- `docs/PROTOCOL.md` is the source of truth for the wire protocol; any change to messages requires updating it in the same PR

## Telemetry

There is none. Don't add any. Not opt-in, not anonymized, not "for crash reports."

If you find yourself wanting to know something about how users use Vessel: improve the logging the user sees locally, or write a survey, or talk to users directly. The product premise is self-hosted, no-account, no-cloud. Telemetry contradicts the premise.

## Security

- Never log secrets — pairing keys, session keys, AEAD nonces (in clear), passwords. Log structured events with redacted placeholders.
- Constant-time comparison for any value that could leak via timing
- AEAD nonces never reused within a key. Increment monotonically; rotate keys before nonce exhaustion.
- Threat model documented in `docs/SECURITY.md`. Update when the boundary changes.
- Security-relevant PRs get a second review and a longer cool-off before merge.

## Dependencies

- Pin every dependency to an exact version
- New dependencies require a PR-level discussion: what does it bring, what's the alternative, what's the maintenance status, what's the license
- License compatibility check: GPLv3 main project means any new dependency must be GPLv3-compatible
- Vendoring over package management when the dependency is small and stable

## CI gates

- Build clean on all supported configurations
- `clang-format --dry-run` clean
- Unit tests pass
- License header check passes
- No new compiler warnings (treat warnings as errors in CI; allow `-Wno-unused-*` style local suppressions where justified)
- Driver builds: SDV (Static Driver Verifier) clean, Driver Verifier enabled

## Local hygiene

- Run `scripts/format.sh` before pushing
- Run `scripts/verify-clean.sh` before pushing — checks for accidentally-committed scratch files, missing license headers, oversized binaries
- `.gitignore` is exhaustive; if you find yourself running `git add -f`, ask why first
