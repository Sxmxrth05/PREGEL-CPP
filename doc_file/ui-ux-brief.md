# UI/UX Design Brief — Pregel-CPP Dashboard

> **Status: locked.** Sections 3–6 below are now the *final* spec, not options — Signal Cyan was selected from the four palette candidates, and the exact layout is built and shipped as `pregel-cpp-console.jsx`. Treat this document as the source of truth for any future screen; don't re-litigate the palette or type choices without a real reason.

## 0. What "avoid AI slop" means here

Before anything else, the anti-checklist. If the build has any of these, it reads as AI-default regardless of how good the underlying engine is:

- Default shadcn indigo/violet accent left untouched
- A generic purple-to-blue diagonal gradient anywhere
- Inter at default weights with no tracking/leading adjustment
- Uniform glassmorphism cards with no hierarchy between them
- Icon-plus-label buttons using default lucide icons at default size with no custom treatment
- Every spacing value a round multiple of 8 with no rhythm or intentional exceptions
- Motion that plays on every hover "because it's there" instead of only on state change
- Emoji used as UI iconography (fine in the pasted app-flow doc as a placeholder, not fine in the shipped product)

Every decision below exists to avoid one of these.

---

## 1. Direction, in one sentence

**A dark, data-dense systems console — Vercel dashboard meets flight-radar telemetry — with one restrained shader-gradient accent reserved for moments of real significance (idle hero, chaos injection, completion), not sprinkled everywhere.**

This is a tool for watching a distributed system think under pressure. The UI's job is to make that legible at a glance, not to look like a marketing site. Treat it the way Vercel, Linear, and Raycast treat their own dashboards: quiet by default, precise typography, color used as *signal* (which worker, which severity) rather than decoration.

---

## 2. How each reference tool maps to a specific job

Don't blend all of these into one mush — each one owns a specific responsibility:

| Reference | What we take from it | Where it's used |
|---|---|---|
| **Skiper UI** | Dark canvas + Geist type + Vercel/Apple-grade micro-interactions (conic-glow buttons, sheen on hover, magnetic cursor on primary CTAs) | Primary action buttons (`▶ START EXECUTION`, `⚡ INJECT CONGESTION`), nav, overall canvas tone |
| **ShaderGradient** | Animated WebGL mesh gradient — depth and motion a flat CSS gradient can't fake | ONLY the idle/landing hero background and the "job completed" celebration moment. Never behind data. |
| **UI Colors (uicolors.app)** | Method, not a look: generate a full 50→950 Tailwind-style ramp from one brand accent so every tint/shade is systematic, not picked by eye | Building the actual color tokens (Section 3) |
| **v0.dev** | The shadcn/ui + Tailwind baseline — clean primitives, sane defaults, dark mode that isn't just `#000` | Starting point for every component before we push it further with Skiper/Kokonut treatments |
| **10x (UI polish skills)** | A literal audit checklist — hierarchy, typography, color, spacing, depth, motion, responsive — run it against every screen before calling it done | QA pass, Section 7 |
| **norrly.io** | The methodology of "measure the tokens, commit to one personality fully" — half-committing to a look reads as accidental, not intentional | Governs Section 1: pick the console/telemetry personality and don't dilute it with a second aesthetic |
| **anime.js** | Lightweight, precise, timeline-based motion — for the things Framer Motion isn't built for: graph node pulsing, SVG path morphing along edges, coordinated multi-element sequencing | Frontier-node pulse, vertex migration animation (Worker 2 → Worker 3 border color flip), superstep tick |
| **bklit.ui** | Clean shadcn-native chart primitives built specifically for dense analytics dashboards | P95 latency gauges, EWMA line charts, queue-depth area charts |
| **kokonut ui** | Production-grade animated component patterns on top of shadcn — cards, toggles, sliders with real polish, not default browser inputs | Chaos injection sliders, worker kill switch, config selects, toggles |

---

## 3. Color System — FINAL (Signal Cyan)

Signal Cyan was chosen over the Terminal Amber / Deep Space Violet / Graphite alternatives specifically because this is a *distributed-systems / fault-tolerance* portfolio piece — it reads as "real infrastructure tool," not "AI product demo." Violet in particular was rejected as too close to default AI-dashboard purple.

**Method used:** one brand accent (`#3FD0E0`), with canvas/surface/border built as a manual step system rather than run through a generator — exact values below are final, not to be hand-tweaked per-screen.

### Base canvas
| Token | Hex | Use |
|---|---|---|
| Canvas | `#0A0A0B` | App background |
| Surface | `#131316` | Panels, cards |
| Surface raised | `#1A1A1E` | Popovers, dropdown menus, modals |
| Border | `#232328` | All hairlines — never a plain `#333` |
| Text primary | `#EDEDEF` | Body/labels |
| Text muted | `#8E8E93` | Secondary labels, metadata, placeholder text |

### Accent
`#3FD0E0` — used for the primary action button (`RUN BSP`), the active/accent chip, focus rings, and the frontier-node dist labels. Nowhere else. An accent used everywhere stops meaning anything.

### Worker palette (locked — consistent everywhere a worker appears: canvas, telemetry, decision feed)
| Worker | Hex |
|---|---|
| W1 | `#5B8DEF` |
| W2 | `#4FB87A` |
| W3 | `#E0A94F` |
| W4 | `#9B7FE0` |

### Status colors
| State | Hex | Reserved for |
|---|---|---|
| Healthy | `#3FAE6E` | Ambient — never a "success!" flash |
| Warning | `#E0A83F` | Congestion, climbing P95, active chaos injection |
| Critical | `#E0503F` | Crashed worker, checkpoint rollback — only the affected element changes, never the whole screen |

---

## 4. Typography — FINAL

- **All data — metrics, logs, node IDs, latency tables, timestamps, action names: strict monospace.** `JetBrains Mono` primary, `Fira Code` fallback, `ui-monospace` system fallback beneath that. This supersedes the earlier Geist Mono suggestion — for a console this dense, committing 100% to monospace for anything numeric or log-like reads more authentically "terminal/ops tool" than mixing Geist Sans body copy with a mono data layer.
- **UI chrome (nav title, section labels, button text)** also runs monospace in the shipped build (`PREGEL-CPP // BSP DISTRIBUTED GRAPH ENGINE` styling) — the whole console commits to one typeface family rather than pairing sans + mono, which is the more restrained, more "real ops tool" choice per norrly.io's "commit fully" principle from Section 2.
- **Scale actually used in the build:** 9 / 9.5 / 10 / 10.5 / 11 / 11.5 / 12 px for the dense telemetry/log/nav layer, with uppercase tracking-wide labels at 10–11px for section headers. This is deliberately much smaller and denser than a typical marketing type scale — appropriate for a screen whose job is showing a lot of live data at once, not persuading anyone of anything.
- **Tabular numerals matter here** — latency/queue/memory values update every ~700ms; without tabular figures the columns visibly jitter as digits change width.

---

## 5. Motion & Depth

Motion here has a job: **show system state changing**, not decorate idle UI.

- **anime.js** for anything tied to the graph/telemetry data itself: a vertex's border color morphing from W2's color to W3's when the AI agent migrates it, a frontier node's pulse animation keyed to actual "active this superstep" state, the superstep counter's tick. This is where a general-purpose animation library earns its keep over CSS transitions — coordinated multi-element timelines.
- **Kokonut/Skiper-style micro-interactions** for UI chrome: button hover sheens, slider thumb spring-back, toggle switches. These should feel expensive but be genuinely subtle — a 150–200ms ease, not a bouncy 600ms spring on every element.
- **ShaderGradient** is the one deliberately "loud" element, and it's rationed: idle/landing hero only, and maybe a brief full-bleed moment on `job_completed`. If it shows up behind the live telemetry panels, it's competing with the data for attention — don't do that.
- **Depth via elevation, not drop-shadows-on-everything:** use the `--bg-surface` / `--bg-surface-raised` step system from Section 3 plus a 1px border, not `box-shadow: 0 4px 20px rgba(0,0,0,0.3)` slapped on every card. Real depth here comes from panel layering (config panel behind canvas behind modal), not blur.

---

## 6. Screen-by-screen look and feel

### Landing / Cloud Demo idle state
Full-bleed ShaderGradient mesh behind a centered, minimal hero: product name, one-line description, one CTA (`▶ START EXECUTION` or "Try live demo"). This is the *only* screen that's allowed to look like a landing page. Everything past this point is console, not marketing. *(Not yet built — the shipped artifact starts directly at the main console below.)*

### Main console — FINAL, shipped as `pregel-cpp-console.jsx`
Strict **Split-Horizon (50/50 dual-pane)** layout, not the earlier sidebar-plus-canvas sketch from the app-flow doc. This is the actual built spec:

**Top nav (48px):** title + `C++20 POSIX CORE` chip on the left; a live cluster ticker center-right (superstep counter, frontier node count, msg/sec throughput, pulsing status dot + `ENGINE_RUNNING`/`ENGINE_IDLE`/`ENGINE_HALTED`); `MODE: INTERACTIVE DEMO` chip + repo link on the right.

**Left pane (50%):**
- Top sub-panel — SVG graph canvas: 20 nodes across 4 worker shards (5 each), 46 directed weighted edges (40 intra-shard solid, 6 cross-shard dashed), arrowheads showing direction, node = `N00` id + `dist: 0`/`dist: ∞` label, active frontier nodes get an SVG-native pulsing ring (`<animate>`, not a CSS/JS-driven loop — cheaper and more reliable for a ring that needs to run continuously on multiple nodes at once).
- Bottom sub-panel — execution control (algorithm select, RUN/PAUSE, RESET) + chaos injection console (worker target select, latency jitter slider 50–600ms, packet loss slider 0–30%, INJECT CONGESTION toggle, SIGKILL WORKER emergency button).

**Right pane (50%):**
- Top sub-panel — EWMA latency chart (Recharts, one line per worker in its shard color, dashed red `mean + 2σ` reference line) + a compact per-worker metric table (latency / queue depth / PMR memory / health tag).
- Bottom sub-panel — AI decision stream: monospace terminal-style log, each entry timestamped to the millisecond, action name color-coded (warning tone for migrations, critical tone for failovers), formatted to match the TRD's structured audit schema (Section 6.3 of `technicalrequirment.md`) but rendered as readable log lines rather than raw JSON.

**Simulation is fully self-contained** — true Dijkstra computed once at load from node 0, revealed one distance-level per superstep (17 levels on the current graph), so the "BSP superstep" framing is mathematically real, not faked. Chaos injection tracks 3 consecutive EWMA-over-threshold ticks before triggering a migration, matching the TRD's stated invariant. No backend required for the demo to be legitimate.

### Chaos state (worker flagged, migration in progress)
The specific worker's health tag and chart line cross into warning color, the decision feed gets a new line, and one boundary node's circle stroke transitions (animated, 600ms) from the source worker's color to the target worker's. Nothing else on screen changes color — the eye should go straight to what's actually wrong.

### Worker crash state
Health tag flips to critical, that worker's nodes render with a dashed gray stroke instead of their shard color, queue depth drops to zero, and a `FAILOVER_WORKER` entry lands in the decision stream citing the checkpoint superstep it rolled back to.

### Completion modal *(not yet built)*
The one remaining piece from the original app-flow spec: a brief moment with the AI-managed vs. static-scheduling comparison (the 15–30% number from the TRD) once `ENGINE_HALTED` is reached. Gold highlight on the shortest path in the canvas per the original app-flow spec. Reasonable next addition once the console above is reviewed.

---

## 7. Pre-ship checklist (run the 10x categories against every screen)

- [x] **No emojis anywhere** — lucide-react vector icons only (Activity, Terminal, Cpu, Server, Zap, ShieldAlert, Play, Pause, RotateCcw, ArrowRight, GitBranch, Github used in the shipped build)
- [x] **Hierarchy** — one dominant element per panel (the graph canvas; the chart; the log)
- [x] **Typography** — strict monospace throughout, tabular numerals on live data
- [x] **Color** — Signal Cyan tokens only, worker colors consistent across canvas/chart/log
- [ ] **Spacing** — intentional rhythm; re-check once real content lengths (long node counts, long audit lines) are tested, not just the demo dataset
- [x] **Depth** — elevation via `canvas → surface → surface-raised` layering, hairline borders, no stacked shadows
- [x] **Motion** — SVG-native pulse rings tied to actual frontier state; color-transition on migration tied to actual migration event; nothing decorative
- [ ] **Responsive** — the shipped console is desktop-first by design (it's a systems console); a mobile-degraded view is not yet built and may not be worth building — confirm intent before investing here
- [ ] **Landing/hero + completion modal** — not yet built, see Section 6
