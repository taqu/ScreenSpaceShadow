# Benchmarks

## RTX 4070 Ti SUPER (0.2.0-rc.2)
Driver 32.0.16.1088, Windows 11 (10.0.26300). Native D3D12 timestamps; complete pass (mask clear, all
dispatches, barriers), R8_UNORM mask, one depth resource (hot cache), 100 warmups, 200 iterations x 5 runs,
variants interleaved. Geometric mean over five procedural scenes per resolution of the median time, in
milliseconds. All groups met the 5 % run-to-run spread limit with an idle GPU; A/A ratios 0.998-1.000.
Alternating two depth/mask resources changes the variant ratios by at most 0.3 %. Not measured inside a game
frame. "upstream original" is the unmodified Bend kernel.

| Samples | Path | 720p | 1080p | 1440p | 4K |
| --- | --- | --- | --- | --- | --- |
| 16 | upstream original | 0.029 | 0.065 | 0.113 | 0.256 |
| 16 | default | 0.028 | 0.064 | 0.112 | 0.254 |
| 16 | owned (opt-in) | 0.034 | 0.073 | 0.121 | 0.271 |
| 32 | upstream original | 0.031 | 0.069 | 0.119 | 0.270 |
| 32 | default | 0.029 | 0.068 | 0.117 | 0.265 |
| 32 | owned (opt-in) | 0.037 | 0.082 | 0.135 | 0.305 |
| 60 | upstream original | 0.038 | 0.079 | 0.137 | 0.307 |
| 60 | default | 0.037 | 0.078 | 0.135 | 0.304 |
| 60 | owned (opt-in) | 0.044 | 0.097 | 0.161 | 0.363 |
| 63 | upstream original | 0.039 | 0.081 | 0.141 | 0.316 |
| 63 | default | 0.038 | 0.079 | 0.139 | 0.312 |
| 128 | upstream original | 0.073 | 0.154 | 0.268 | 0.601 |
| 128 | original (fallback) | 0.071 | 0.150 | 0.259 | 0.585 |
| 128 | original, owned | 0.071 | 0.159 | 0.260 | 0.584 |
| 128 | min/max 16 | 0.062 | 0.125 | 0.213 | 0.470 |
| 128 | min/max 16, owned | 0.070 | 0.154 | 0.246 | 0.543 |
| 256 | upstream original | 0.137 | 0.289 | 0.502 | 1.127 |
| 256 | original (fallback) | 0.133 | 0.282 | 0.491 | 1.107 |
| 256 | original, owned | 0.134 | 0.300 | 0.490 | 1.102 |
| 256 | min/max 16 | 0.106 | 0.210 | 0.356 | 0.786 |
| 256 | min/max 16, owned | 0.113 | 0.245 | 0.386 | 0.852 |

Min/max 16 against this package's original traversal at the same sample count: 16 % less time at 128 and
26 % at 256 (geometric mean over 20 scene/resolution cases; smallest gain in any case 7 % and 18 %). Owned mode costs
12-21 % on average (up to 29 %) at 16/32/60, 10-16 % over min/max (up to 25 %), and about 2 % (up to 7 %)
over the original traversal at 128/256. It is a correctness option, not a speed option.

### Parallel rays (w == 0)
The finite dispatch at the same light uses different ray geometry: it is a cost reference, not an
equal-quality comparison.

| Samples | Path | 720p | 1080p | 1440p | 4K |
| --- | --- | --- | --- | --- | --- |
| 60 | finite dispatch at w == 0 (cost reference) | 0.040 | 0.080 | 0.140 | 0.300 |
| 60 | parallel, original | 0.030 | 0.063 | 0.111 | 0.248 |
| 128 | finite dispatch at w == 0 (cost reference) | 0.077 | 0.155 | 0.271 | 0.582 |
| 128 | parallel, original | 0.053 | 0.114 | 0.201 | 0.448 |
| 128 | finite dispatch, min/max (cost reference) | 0.070 | 0.132 | 0.225 | 0.462 |
| 128 | parallel, min/max 16 | 0.038 | 0.079 | 0.138 | 0.307 |
| 256 | finite dispatch at w == 0 (cost reference) | 0.147 | 0.294 | 0.514 | 1.112 |
| 256 | parallel, original | 0.097 | 0.213 | 0.376 | 0.838 |
| 256 | finite dispatch, min/max (cost reference) | 0.123 | 0.225 | 0.382 | 0.774 |
| 256 | parallel, min/max 16 | 0.057 | 0.120 | 0.209 | 0.466 |

The upstream CPU dispatch-list builder takes under 1 microsecond per light and is not included; the host
library's wrapper and its parallel-ray list were not timed separately.
Memory: the mask only. Group-shared memory is 512 B (up to 63 samples), 768 B (128) and 1280 B (256), plus
96 B / 160 B of block bounds with min/max.

## Historical: RTX 4060 Ti (0.2.0-rc.1)
Not rerun for this candidate; do not compare across GPUs.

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

Parallel rays (w == 0):
Time saved against the finite dispatch at the same light: 21 % (60), 28 % (128), 30 % (256); with min/max
40 % (128) and 47 % (256). Intel UHD 770: 25 %, 27 %, 28 %.

CPU dispatch-list generation is a few microseconds or less per light and is not included.
