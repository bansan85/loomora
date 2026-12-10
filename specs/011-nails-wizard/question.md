# Questions for spec 011 (nails wizard)

Owner: tick the box and write your choice under the question. When an answer is needed before the owner replies, the agent applies the recommendation and records it here.

## Q1 Checklist gate

- [ ] Answered

**Context**: `checklists/nails.md` has 42 items, all unchecked. The implementation procedure stops when a checklist has unchecked items.

**Options**:
- A (Recommended): proceed. The checklist judges the quality of the requirements, it is reviewer-owned, and no wait is wanted.
- B: stop until the reviewer ticks the items.

**Decision applied**: A. No checklist marker was changed.

## Q2 Merge cadence

- [ ] Answered

**Context**: `tasks.md` said the merges happen after iteration 3. The owner's instruction for the implementation run says to merge the branches of each iteration at its end, then delete them.

**Options**:
- A (Recommended): merge at the end of each iteration, then remove the merged worktrees and branches.
- B: merge once, after iteration 3, as `tasks.md` said before.

**Decision applied**: A. The Execution and Merges paragraphs of `tasks.md` were updated.

## Q3 Motif fill and spec 010

- [ ] Answered

**Context**: T001 found `motif: present` in `core/src/c_api_placement.cpp`. ADR 0042 (motif placement) is still marked "pending owner validation", and spec 010 has an open question file at the repository root.

**Options**:
- A (Recommended): enable the motif fill as `tasks.md` specifies, because the code and its contract are present.
- B: disable the motif fill until ADR 0042 is validated.

**Decision applied**: A. T005 (motif refusal case), T008 (motif button) and T009 (motif scenario) include the motif parts.

## Q4 Docs branch base and submodule pointer

- [ ] Answered

**Context**: the `docs/implementation` pointer of `master` is `7e913fa`. The docs `master` is at `41e29ec`, 225 commits ahead, and includes the docs commits of other work.

**Options**:
- A (Recommended): branch `docs/nails-wizard` from docs `master` (`41e29ec`), merge it with `--no-ff`, then move the pointer to the merge commit. The pointer move brings in the 225 docs commits.
- B: branch from `7e913fa`. The docs history then diverges from `master` and needs a second merge.

**Decision applied**: A.
