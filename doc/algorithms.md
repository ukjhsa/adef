# Supported Adaptive Differential Evolution Algorithms

This document lists the adaptive Differential Evolution (DE) algorithms supported by ADEF along with their example configurations and corresponding reference papers.

## Summary

| Algorithm | Full Name | Example Configuration | Reference(s) |
| --- | --- | --- | --- |
| **DEPD** | Differential Evolution with Pre-calculated Differentials | [DEPD.json](../example/DEPD.json) | [Ali & Törn (2004)](#depd) |
| **NSDE** | Differential Evolution with Neighborhood Search | [NSDE.json](../example/NSDE.json) | [Yang, Yao, & He (2008)](#nsde) |
| **SaDE_2005** | Self-adaptive Differential Evolution (fixed-period) | [SaDE_2005.json](../example/SaDE_2005.json) (alias: [SaDE.json](../example/SaDE.json)) | [Qin & Suganthan (2005)](#sade) |
| **SaDE_2009** | Self-adaptive Differential Evolution (sliding-window) | [SaDE_2009.json](../example/SaDE_2009.json) | [Qin, Huang, & Suganthan (2009)](#sade) |
| **SaNSDE** | Self-adaptive Differential Evolution with Neighborhood Search | [SaNSDE.json](../example/SaNSDE.json) | [Yang, Tang, & Yao (2008)](#sansde) |
| **jDE** | jDE | [jDE.json](../example/jDE.json) | [Brest et al. (2006)](#jde) |
| **ISADE** | Improved Self-Adaptive control parameter of Differential Evolution | [ISADE.json](../example/ISADE.json) | [Jia, Gong, & Wu (2009)](#isade) |
| **SDE** | Self-adaptive Differential Evolution | [SDE.json](../example/SDE.json) | [Omran, Salman, & Engelbrecht (2005)](#sde) |

## Algorithm References

### DEPD
**Differential Evolution with Pre-calculated Differentials**

- M. M. Ali and A. Törn, "Population set-based global optimization algorithms: some modifications and numerical studies," *Computers & Operations Research*, vol. 31, no. 10, pp. 1703–1725, 2004.

### NSDE
**Differential Evolution with Neighborhood Search**

- Z. Yang, X. Yao, and J. He, "Making a difference to differential evolution," *Advances in Metaheuristics for Hard Optimization*, pp. 397–414, 2008.
- Example configuration ([NSDE.json](../example/NSDE.json)): uses an unbounded finite `RealControlRange` $(-\infty, +\infty)$ for $F \sim \mathcal{N}(0.5, 0.5)$ / $\text{Cauchy}(0, 1)$.

### SaDE
**Self-adaptive Differential Evolution**

- A. K. Qin and P. N. Suganthan, "Self-adaptive differential evolution algorithm for numerical optimization," in *IEEE Congress on Evolutionary Computation*, IEEE, vol. 2, 2005, pp. 1785–1791.
- A. K. Qin, V. L. Huang, and P. N. Suganthan, "Differential evolution algorithm with strategy adaptation for global numerical optimization," *IEEE Transactions on Evolutionary Computation*, vol. 13, no. 2, pp. 398–417, 2009.
- Example configurations:
  - **SaDE_2005** ([SaDE_2005.json](../example/SaDE_2005.json)): uses `LearningPeriodFunction` in `"fixed_period"` mode ($LP = 50$) for `CR` median adaptation and half-open `RealControlRange` $(0.0, 2.0]$ for $F \sim \mathcal{N}(0.5, 0.3)$.
  - **SaDE_2009** ([SaDE_2009.json](../example/SaDE_2009.json)): uses `LearningPeriodFunction` in `"sliding_window"` mode ($LP = 50$) for `CR` median adaptation over the trailing $LP$ completed generations and half-open `RealControlRange` $(0.0, 2.0]$ for $F \sim \mathcal{N}(0.5, 0.3)$.
  - **Backward-compatible alias**: [SaDE.json](../example/SaDE.json) is retained for compatibility and maps to the `SaDE_2005` configuration (omitting `"mode"` to use the default `"fixed_period"` behavior, with $F \in (0.0, 2.0]$). Both `SaDE_2005` and `SaDE_2009` are included in [fully_exp.json](../example/fully_exp.json).

### SaNSDE
**Self-adaptive Differential Evolution with Neighborhood Search**

- Z. Yang, K. Tang, and X. Yao, "Self-adaptive differential evolution with neighborhood search," in *IEEE Congress on Evolutionary Computation*, IEEE, 2008, pp. 1110–1116.
- Example configuration ([SaNSDE.json](../example/SaNSDE.json)): uses an unbounded finite `RealControlRange` $(-\infty, +\infty)$ for $F \sim \mathcal{N}(0.5, 0.3)$ / $\text{Cauchy}(0, 1)$, keeps `"fixed_period"` learning-period updates ($LP = 50$), and keeps the default `"probability_floor": 0.0` in `RouletteWheelSelectionFunction`.

### jDE
**jDE**

- J. Brest, S. Greiner, B. Boskovic, M. Mernik, and V. Zumer, "Self-adapting control parameters in differential evolution: a comparative study on numerical benchmark problems," *IEEE Transactions on Evolutionary Computation*, vol. 10, no. 6, pp. 646–657, 2006.

### ISADE
**Improved Self-Adaptive control parameter of Differential Evolution**

- L. Jia, W. Gong, and H. Wu, "An improved self-adaptive control parameter of differential evolution for global optimization," *Computational Intelligence and Intelligent Systems*, pp. 215–224, 2009.

### SDE
**Self-adaptive Differential Evolution**

- M. G. Omran, A. Salman, and A. P. Engelbrecht, "Self-adaptive differential evolution," *Computational Intelligence and Security*, pp. 192–199, 2005.
- Example configuration ([SDE.json](../example/SDE.json)): configures `"repair_policy": "fractional"` on `RealControlRange` $[0.0, 1.0]$ for $F$ (also the default policy of `SdeFControlMechanism` when omitted) and uses `SdeFControlMechanism` for synchronous parent-generation $F$ snapshotting.
