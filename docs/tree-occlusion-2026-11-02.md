# Tree occlusion experiment

`FPS_TREE_OCCLUSION=1 ./build/game` enables offline-only asynchronous queries.
Default: off. No dependencies or collision changes.

Queries test conservative 32 m tree-group boxes against completed world depth.
At most 128 queries/frame, within 250 m. Two hidden results are required;
recently visible groups remain visible for three frames. Results expire after
eight frames. Camera motion, zoom, resize and map changes invalidate history.
Reflections, shadows and wireframe bypass culling. Unavailable results never wait.

## Measurements

Apple M1 Pro, Release, medium, 3456×2234, VSync off, GPU timing off.
600 measured frames/view or route stage. Route samples stayed focused and at
identical resolution. Single paired runs; small differences are noise.

| View/stage | Off ms | On ms | Change |
| --- | ---: | ---: | ---: |
| Woodland, fixed | 35.49 | 35.58 | +0.09 ms / +0.25% |
| Pond approach | 25.48 | 25.49 | +0.01 ms / +0.04% |
| Pond turns | 27.81 | 27.81 | 0.00 ms / 0.00% |
| Forest walk | 18.56 | 18.66 | +0.10 ms / +0.54% |
| Scope cycles | 17.53 | 17.48 | -0.05 ms / -0.29% |

No useful instance reduction: route tree counts matched. Broad boxes rarely
become fully hidden by foliage. Keep disabled pending a demonstrated benefit.
Raw logs and route CSVs: `build/occlusion-*`.
