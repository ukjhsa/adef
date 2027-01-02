## Summary

<!-- Link related issue(s), e.g., Closes #123 -->

<!-- Briefly describe what changed and why. -->

## Parity Verification

<!--
Declare built-in algorithm configs whose numerical or RNG outputs are intentionally changed by this PR:
- Keep `none` for refactors and non-behavioral changes (enforces bit-exact parity on all algorithms).
- For algorithm bug fixes or intentional behavior changes, replace `none` with the affected config IDs
  (e.g., `SaNSDE, SDE`) or `all` for framework-wide changes.
  All unlisted algorithms remain strictly enforced as BIT-EXACT.
-->
Parity-Allow-Changed: none

## Verification

- [ ] Ran unified local verification (`python3 scripts/verify_local.py`, or manual CTest + Python unit tests + `python3 scripts/verify_parity.py --working-tree`), adding unit/regression tests for any bug fix or behavior change.
- [ ] Confirmed numerical & RNG parity impact scope against `merge-base` matches `Parity-Allow-Changed` above.
