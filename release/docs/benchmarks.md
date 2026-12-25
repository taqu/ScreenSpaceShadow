# Benchmarks

RTX 4060 Ti, driver 32.0.16.1088, Windows 11. Complete pass (mask clear, all dispatches, barriers),
R8_UNORM mask, hot cache, 100 warmups, 200 iterations x 5 runs, interleaved variants. Geometric mean of the
median time over four procedural scenes per resolution, in milliseconds. Not measured inside a game frame.

| Samples | Path | 720p | 1080p | 1440p | 4K |
| --- | --- | --- | --- | --- | --- |
| 16 | default | 0.044 | 0.100 | 0.175 | 0.385 |
| 16 | owned | 0.054 | 0.117 | 0.194 | 0.434 |
| 32 | default | 0.044 | 0.101 | 0.175 | 0.388 |
| 32 | owned | 0.059 | 0.129 | 0.214 | 0.485 |
| 60 | default | 0.058 | 0.120 | 0.211 | 0.474 |
| 60 | owned | 0.069 | 0.151 | 0.251 | 0.566 |
| 128 | original | 0.110 | 0.234 | 0.410 | 0.916 |
| 128 | original, owned | 0.110 | 0.249 | 0.410 | 0.912 |
| 128 | min/max 16 | 0.098 | 0.198 | 0.340 | 0.750 |
| 128 | min/max 16, owned | 0.109 | 0.243 | 0.390 | 0.866 |
| 256 | original | 0.208 | 0.438 | 0.761 | 1.721 |
| 256 | original, owned | 0.208 | 0.467 | 0.760 | 1.712 |
| 256 | min/max 16 | 0.167 | 0.335 | 0.578 | 1.268 |
| 256 | min/max 16, owned | 0.177 | 0.394 | 0.622 | 1.371 |

## Parallel rays (w == 0)
Time saved against the finite dispatch at the same light: 21 % (60), 28 % (128), 30 % (256); with min/max
40 % (128) and 47 % (256). Intel UHD 770: 25 %, 27 %, 28 %.

CPU dispatch-list generation is a few microseconds or less per light and is not included.
