# Playground — lpac on the NR7101 / RG502Q-EA (at_csim)

This fork is an experimental playground, shared with invited collaborators. The
goal has two steps, in this order: get things working for both of us on our own
units, then prepare what worked for upstream. Nothing on the experimental line
is a product; it is a place to try, measure and keep the evidence.

Upstream is estkme-group/lpac — an active project, and where the fixes should
end up. The fork is disposable: when a fix lands upstream, it stops being
carried here.

## What runs where

- The units run one release: `v2.3.0-amperstrand-converge-a78a498-r3`
  (`lpac-25.12.4-ramips-mt7621-mipsel-r3.tar.gz`), built from `a78a498` on the
  `converge/no-cancel-plus-replay` line. It is the only published bundle that
  loads on a clean unit; the earlier ones (r1, r2, r483, r484) do not
  (Amperstrand/conwrt#933).
- On the unit, lpac reaches the eUICC through the modem's AT channel with the
  `at_csim` driver (`LPAC_APDU=at_csim`) and hands its SM-DP+ requests to a
  relay on the host over stdio (`LPAC_HTTP=stdio`): Amperstrand/conwrt,
  `docs/nr7101/NADANADA-NR7101-PLAYBOOK.md`.
- Upstream gets one small PR per fix, opened by the repository owner.

## Branches

| branch | what it is |
|---|---|
| `main` | upstream `main` plus two small knobs (the AT timeout override, the ES10b debug dump). No experiments here. |
| `aiexperimentalslop` | the default branch and the experimental trunk. `AGENTS.md` on it lists every patch carried against upstream. |
| `converge/*` | the release lines — what the units run. Never push here. |
| `fix/*`, `pr*-*`, `help-fix-upstream`, `upstream-drafts` | the branches behind our upstream PRs. Never push here: each one is a PR under review. |
| `pin/*`, `amperstrand/*`, `ab/*`, `build/*`, `at-*` | pins, evidence and work in flight. Read-only. |
| `exp/<topic>` | yours: one experiment, one branch, based on the line your unit runs. Open a PR in this fork against `aiexperimentalslop` with what you measured. |

## Rules

1. **One experiment, one commit, on the record.** The commit message says what
   was wrong, what was tried, and what was measured — on which unit, with which
   lpac build and modem firmware.
2. **A fix is a fix on both units.** "Works on mine" is a data point.
3. **The card is the expensive part.** No experiment writes a SIM/eUICC or
   spends an activation code without the owner of that card agreeing in the
   issue first. Read-only probes are free to run.
4. **No identity in the repo.** No activation codes, EIDs, ICCIDs, IMEIs or
   full MACs in commits, issues or logs.
5. **Nothing goes upstream from here.** Issues, PRs, comments and reviews on
   estkme-group/lpac are the repository owner's. A proposal is drafted in this
   fork — as its own branch rebased on upstream `main`, with tests — and stops
   there.

## Where we talk

Issues in this repository — one issue per problem; this README for the rules.
