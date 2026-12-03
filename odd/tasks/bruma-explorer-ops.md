# Bruma file explorer, Phase 2: operations
Objective: let the explorer change files (copy, move, delete to the Recycle Bin, rename, create, undo, drag and drop, context menu) with Filey's behavior, without ever losing data silently.
Branch: feat/explorer-ops (from feat/explorer; work-unit commits). Delivery: ask-on-risk. Runner: build/windows-x64/Release/bruma_tests.exe + live PowerShell checks on scratch folders only. Plan: C:\Users\David\.claude\plans\mighty-giggling-cocke.md (Phase 2). Engram mirror: pending (not written yet).

## Specs
S1. "Primero corrigue y enseguida pasas a la fase 2" (user, after Phase 1 closed with the review fixes).
S2. Phase 2 outline from the approved plan: IFileOperation wrapper with a conflict policy (ask, keep both, replace, skip, apply to all), delete goes to the Recycle Bin by default, inline rename (extension not selected, invalid characters rejected), new folder/file, copy/cut/paste through the file clipboard, an undo stack (rename, create, copy, move, trash), drag and drop (hover to open folders), shell context menu, Recycle Bin view.
S3. Copy Filey's behavior only, never its look: "no copiar el como se ve el file explorer de Filey" (memory explorer-own-look).
S4. Safety: nothing here may overwrite or delete without the user's choice; the planning logic is pure and tested; real file operations are tested only inside scratch directories under the system temp dir, never on the user's folders.
S5. Layers `core <- platform <- gfx <- ui <- shell <- app`; code, comments and UI copy in English; part of `Bruma.exe` (no new exe).

## Tasks
| ID | Spec | Route | Status | What |
|----|------|-------|--------|------|
| P1 | S2,S4 | inline | done | core/file_plan: name validation, stem length, unique names, transfer planning with conflict policy |
| P2 | S2,S4 | inline | done (verified: blocked, fixed in 4c41352, rechecked) | platform/file_ops: IFileOperation copy, move, trash, rename, create (scratch-dir tests) |
| P3 | S2 | inline | done | core undo stack |
| P4 | S2 | inline | done (8925e85, 3aa8309, 19b803f; verified, advisories fixed) | shell: commands, file clipboard, delete/rename/new, inline rename editor |
| P5 | S2 | inline | done (verified, advisories fixed) | drag and drop |
| P6 | S2 | inline | done | shell context menu |
| P7 | S2 | inline | done (verifier blockers fixed, 8f4a080) | Recycle Bin view, docs (ADR 0022), independent verifier |

Risk: items 1 and 6 from P2 on (existing user data can be changed or deleted). P1 is pure logic: Risk none. Each unit is its own commit; P2, P4 and P5 get the independent verifier.

## Log
L1 (2026-11-27) user: "Primero corrigue y enseguida pasas a la fase 2"
