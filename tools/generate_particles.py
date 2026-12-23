"""Generate Water Gate's native X-Plane 12 particle artwork and definitions.

Outputs (under resources/particles):
  water_gate.png             1024x1024, 8x8 straight-alpha spray atlas
  water_gate.pss             one nozzle emitter with core/mist/breakup sub-emitters
  water_gate_emitter.obj     geometry-free nozzle emitter for a fire truck
  water_gate_rainbow.png     sunlit mist-bow sprite (soft partial upper arc)
  water_gate_rainbow.pss     attached billboard particle for the bow
  water_gate_rainbow.obj     geometry-free bow emitter

Atlas layout (cells are numbered left-to-right, then down):
  0..15   fibre/ribbon sprites for the dense, fast water jet
  16..31  clusters of droplets and short ligaments for post-apex breakup
  32..63  soft, irregular water-mist puffs

All textures are authored procedurally here, so the plug-in ships no
third-party art. The PSS files are deliberately kept simple and checked for
complete dataref domains: an out-of-range slot used to clamp emission rates.
"""

from __future__ import annotations

from pathlib import Path

import numpy as np
from PIL import Image


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "resources" / "particles"
CELL = 128
GRID = 8
SIZE = CELL * GRID

JET_START = 0
JET_COUNT = 16
BREAKUP_START = 16
BREAKUP_COUNT = 16
MIST_START = 32
MIST_COUNT = 32

# Coefficients shared with gate_math / plugin.cpp. Document them here because
# they are part of the physics look, not just generator constants.
JET_DRAG_PER_S = 0.16
JET_TTL_JITTER = 0.04
JET_LIFE_MULTIPLIER = 1.08
JET_LIFE_PADDING_S = 0.05
BREAKUP_LIFE_MULTIPLIER = 2.05
MIST_LIFE_MULTIPLIER = 2.25
MAX_RATE_KEY = 2400.0
MIST_RATE_KEY = 400.0
BREAKUP_RATE_KEY = 1600.0
MAX_SPEED_KEY = 100.0
MAX_ELEVATION_KEY = 100.0
MAX_JET_TTL_KEY = 10.0
MAX_BOW_SIZE_M = 200.0
# Must match kBowEmissiveTableMax in src/bow_math.h. The plugin's 100%
# calibration is 400 (kBowPeakEmissive); the 500-key table leaves headroom.
# Radiance is driven by the third bow dataref instead of being folded into
# the 0..1 initial-alpha channel, so the thin arc can use XP12's HDR headroom
# in daytime without changing its geometry.
BOW_EMISSIVE_KEY = 500.0


def smoothstep(x: np.ndarray | float) -> np.ndarray:
    x = np.clip(x, 0.0, 1.0)
    return x * x * (3.0 - 2.0 * x)


def edge_window(cell: int = CELL, margin: float = 16.0) -> np.ndarray:
    yy, xx = np.mgrid[0:cell, 0:cell].astype(np.float32)
    d = np.minimum.reduce([xx, yy, cell - 1 - xx, cell - 1 - yy])
    return smoothstep(d / margin)


def smooth_noise(
    rng: np.random.Generator,
    res_x: int,
    res_y: int,
    width: int = CELL,
    height: int = CELL,
) -> np.ndarray:
    """Smooth, deterministic value noise in roughly [-1, 1]."""
    grid = rng.uniform(-1.0, 1.0, (res_y + 1, res_x + 1)).astype(np.float32)
    gx = np.linspace(0.0, res_x, width, endpoint=False, dtype=np.float32)
    gy = np.linspace(0.0, res_y, height, endpoint=False, dtype=np.float32)
    ix = np.floor(gx).astype(np.int32)
    iy = np.floor(gy).astype(np.int32)
    tx = gx - ix
    ty = gy - iy
    sx = tx * tx * (3.0 - 2.0 * tx)
    sy = ty * ty * (3.0 - 2.0 * ty)
    a = grid[iy[:, None], ix[None, :]]
    b = grid[iy[:, None], ix[None, :] + 1]
    c = grid[iy[:, None] + 1, ix[None, :]]
    d = grid[iy[:, None] + 1, ix[None, :] + 1]
    top = a + (b - a) * sx[None, :]
    bottom = c + (d - c) * sx[None, :]
    return top + (bottom - top) * sy[:, None]


def fbm(rng: np.random.Generator, base_res: int, octaves: int, gain: float = 0.52) -> np.ndarray:
    total = np.zeros((CELL, CELL), dtype=np.float32)
    weight = 1.0
    norm = 0.0
    for octave in range(octaves):
        res = base_res * (2 ** octave)
        total += weight * smooth_noise(rng, res, res)
        norm += weight
        weight *= gain
    return total / norm


def grid_coords() -> tuple[np.ndarray, np.ndarray]:
    yy, xx = np.mgrid[0:CELL, 0:CELL].astype(np.float32)
    half = (CELL - 1) * 0.5
    return (xx - half) / half, (yy - half) / half


def make_jet_cell(rng: np.random.Generator) -> np.ndarray:
    """A ragged, fibrous ribbon used by the dense axial-billboard water jet."""
    nx, ny = grid_coords()
    broad = smooth_noise(rng, 5, 5)
    phase = rng.uniform(0.0, 2.0 * np.pi)
    stretch = rng.uniform(2.0, 4.5)
    amplitude = rng.uniform(0.035, 0.10)
    axis = amplitude * np.sin(ny * stretch + phase) + 0.045 * broad
    # Axial billboards already stretch this cell along the velocity, so keep
    # the painted ribbon fairly wide; a needle-thin cell would turn the whole
    # jet into isolated wire-like threads after the length multiplier.
    width_base = rng.uniform(0.48, 0.63)
    along = np.clip(1.0 - np.abs(ny) / 0.94, 0.0, 1.0)
    width = width_base * (0.24 + 0.76 * np.sqrt(along)) * (0.86 + 0.14 * (1.0 - np.abs(ny)))
    body = np.exp(-np.power(np.abs((nx - axis) / np.maximum(width, 1.0e-4)), 1.65))
    coarse = smooth_noise(rng, 8, 4)
    fine = smooth_noise(rng, 20, 8)
    density = np.clip(0.64 + 0.46 * coarse + 0.23 * fine, 0.18, 1.25)
    alpha = body * density

    # Thin flowing fibres make the volume read as water, not smoke.
    for _ in range(int(rng.integers(3, 6))):
        offset = rng.uniform(-0.85, 0.85) * width_base
        bend = rng.uniform(0.20, 0.46) * np.cos(ny * rng.uniform(1.6, 3.8) + rng.uniform(0.0, 6.0))
        center = axis + offset * (0.72 + bend)
        thickness = rng.uniform(0.025, 0.060)
        variation = smooth_noise(rng, 6, 3)
        strand = np.exp(-0.5 * ((nx - center) / thickness) ** 2)
        alpha += rng.uniform(0.18, 0.42) * strand * np.clip(0.68 + 0.40 * variation, 0.15, 1.25)

    # Small satellite droplets peel off the outside of the main ribbon.
    for _ in range(int(rng.integers(2, 6))):
        side = -1.0 if rng.random() < 0.5 else 1.0
        px = side * rng.uniform(0.30, 0.72)
        py = rng.uniform(-0.75, 0.75)
        rx = rng.uniform(0.012, 0.035)
        ry = rx * rng.uniform(1.4, 2.8)
        alpha += rng.uniform(0.22, 0.45) * np.exp(
            -1.25 * (((nx - px) / rx) ** 2 + ((ny - py) / ry) ** 2)
        )

    alpha *= smoothstep((1.0 - np.abs(nx) - 0.05) / 0.10)
    alpha *= smoothstep((1.0 - np.abs(ny)) / 0.13)
    alpha = np.clip(alpha, 0.0, 1.0)
    peak = float(np.percentile(alpha, 99.6))
    if peak > 1.0e-4:
        alpha = np.clip(alpha / peak * rng.uniform(0.72, 0.88), 0.0, 1.0)
    return alpha.astype(np.float32)


def make_breakup_cell(rng: np.random.Generator) -> np.ndarray:
    """A loose cluster of droplets and short torn ligaments."""
    nx, ny = grid_coords()
    alpha = np.zeros((CELL, CELL), dtype=np.float32)

    # Torn, partly-broken strands: the transition between stream and spatter.
    for _ in range(int(rng.integers(1, 4))):
        cx = rng.uniform(-0.42, 0.42)
        slope = rng.uniform(-0.16, 0.16)
        cy0 = rng.uniform(-0.25, 0.25)
        length = rng.uniform(0.30, 0.62)
        sigma = rng.uniform(0.020, 0.045)
        cy = ny - cy0 - slope * (nx - cx)
        band = np.exp(-0.5 * ((nx - cx - 0.06 * np.sin(cy * 8.0)) / sigma) ** 2)
        band *= np.exp(-np.abs(cy / length) ** 2.4)
        gaps = smoothstep((smooth_noise(rng, 5, 8) + 0.15) / 0.55)
        alpha += rng.uniform(0.18, 0.34) * band * gaps

    # Droplets are deliberately varied in size and elongation. They become
    # sun-catching points of spray when stretched along each particle's velocity.
    count = int(rng.integers(14, 28))
    for _ in range(count):
        radius = np.sqrt(rng.random()) * rng.uniform(0.55, 0.93)
        angle = rng.uniform(0.0, 2.0 * np.pi)
        cx = np.cos(angle) * radius * 0.80
        cy = np.sin(angle) * radius
        rx = rng.uniform(0.011, 0.041)
        ry = rx * rng.uniform(1.35, 3.3)
        shear = rng.uniform(-0.28, 0.28)
        dx = (nx - cx) - shear * (ny - cy)
        d = (dx / rx) ** 2 + ((ny - cy) / ry) ** 2
        alpha += rng.uniform(0.34, 0.95) * np.exp(-1.20 * np.power(d, 1.08))

    alpha *= edge_window(CELL, 15.0)
    alpha = np.clip(alpha, 0.0, 1.0)
    peak = float(np.percentile(alpha, 99.5))
    if peak > 1.0e-4:
        alpha = np.clip(alpha / peak * rng.uniform(0.80, 0.96), 0.0, 1.0)
    return alpha.astype(np.float32)


def make_mist_cell(rng: np.random.Generator) -> np.ndarray:
    """A warped, multi-scale cloud with soft edges and ragged inner wisps."""
    nx, ny = grid_coords()
    warp_x = smooth_noise(rng, 4, 4)
    warp_y = smooth_noise(rng, 4, 4)
    px = nx + 0.20 * warp_x
    py = ny + 0.22 * warp_y
    overall_angle = rng.uniform(0.0, np.pi)
    overall_stretch = rng.uniform(0.72, 1.18)
    ax = np.cos(overall_angle) * px + np.sin(overall_angle) * py
    ay = (-np.sin(overall_angle) * px + np.cos(overall_angle) * py) * overall_stretch
    field = np.zeros((CELL, CELL), dtype=np.float32)
    for _ in range(int(rng.integers(3, 6))):
        angle = rng.uniform(-0.7, 0.7)
        sx = rng.uniform(0.25, 0.46)
        sy = rng.uniform(0.20, 0.42)
        cx = rng.uniform(-0.30, 0.30)
        cy = rng.uniform(-0.26, 0.26)
        dx = ax - cx
        dy = ay - cy
        xr = np.cos(angle) * dx + np.sin(angle) * dy
        yr = -np.sin(angle) * dx + np.cos(angle) * dy
        field += rng.uniform(0.45, 0.95) * np.exp(
            -1.25 * ((xr / sx) ** 2 + (yr / sy) ** 2)
        )

    coarse = fbm(rng, 3, 4)
    medium = fbm(rng, 8, 3)
    fine = smooth_noise(rng, 28, 28)
    # Noise warps the density, not just the bright core: this tears the outline
    # into uneven wisps instead of leaving round, smoke-ball silhouettes.
    irregular = field * (0.84 + 0.58 * coarse + 0.27 * medium) + 0.08 * coarse
    density = 1.0 - np.exp(-2.05 * np.clip(irregular, 0.0, None))
    density *= np.clip(0.82 + 0.28 * medium + 0.12 * fine, 0.25, 1.12)
    radius = np.sqrt(nx * nx + ny * ny)
    density *= smoothstep((1.06 - radius) / 0.38)
    density *= edge_window(CELL, 12.0)
    density = np.clip(density - 0.025, 0.0, 1.0)

    peak = float(np.percentile(density, 99.5))
    if peak > 1.0e-4:
        density = np.clip(density / peak * rng.uniform(0.74, 0.92), 0.0, 1.0)
    return density.astype(np.float32)


def build_atlas() -> np.ndarray:
    rng = np.random.default_rng(20261222)
    alpha = np.zeros((SIZE, SIZE), dtype=np.float32)
    builders = [
        (JET_START, JET_COUNT, make_jet_cell),
        (BREAKUP_START, BREAKUP_COUNT, make_breakup_cell),
        (MIST_START, MIST_COUNT, make_mist_cell),
    ]
    seen: set[int] = set()
    for start, count, builder in builders:
        for index in range(start, start + count):
            assert index not in seen, f"atlas cell {index} would be overwritten"
            seen.add(index)
            cell = builder(rng)
            assert cell.shape == (CELL, CELL)
            assert float(cell.max()) > 0.5 and float(cell.mean()) > 0.01, (
                f"atlas cell {index} is unexpectedly empty"
            )
            row, col = divmod(index, GRID)
            alpha[row * CELL:(row + 1) * CELL, col * CELL:(col + 1) * CELL] = cell
    return alpha


def save_atlas(alpha: np.ndarray) -> None:
    # Straight alpha with bright RGB in transparent texels avoids dark halos
    # when mipmaps and bilinear filtering are used by the sim.
    rgba = np.empty((SIZE, SIZE, 4), dtype=np.uint8)
    rgba[:, :, 0] = 246
    rgba[:, :, 1] = 251
    rgba[:, :, 2] = 255
    rgba[:, :, 3] = np.round(np.clip(alpha, 0.0, 1.0) * 255.0).astype(np.uint8)
    Image.fromarray(rgba, "RGBA").save(OUT / "water_gate.png", optimize=True)


def make_bow_image() -> None:
    """A small, localized mist-bow fragment: a thin colored upper arc.

    This is deliberately not a sky-sized semicircle. X-Plane renders it as a
    low-opacity additive billboard tucked inside the falling water spray.
    """
    size = 1024
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
    half = (size - 1) * 0.5
    nx = (xx - half) / half
    ny = -((yy - half) / half)  # +1 is the top of the upper semicircle
    radius = np.sqrt(nx * nx + ny * ny)
    outer = 0.92
    inner = outer * 0.945
    u = np.clip((radius - inner) / (outer - inner), 0.0, 1.0)
    # Transparent at both rims, strongest in the middle of the spectral band.
    radial = smoothstep(u / 0.16) * smoothstep((1.0 - u) / 0.22)
    radial *= (u > 0.0) & (u < 1.0)

    stops_u = np.array([0.00, 0.13, 0.27, 0.41, 0.55, 0.68, 0.81, 0.92, 1.00], dtype=np.float32)
    stops_rgb = np.array(
        [
            [0.43, 0.20, 0.90],   # violet (inner edge)
            [0.27, 0.34, 1.00],
            [0.17, 0.66, 1.00],   # blue
            [0.16, 0.92, 0.80],   # cyan
            [0.42, 0.98, 0.38],   # green
            [0.97, 0.94, 0.27],   # yellow
            [1.00, 0.61, 0.17],   # orange
            [1.00, 0.30, 0.19],
            [0.94, 0.14, 0.22],   # red (outer edge)
        ],
        dtype=np.float32,
    )
    rgb = np.empty((size, size, 3), dtype=np.float32)
    for channel in range(3):
        rgb[:, :, channel] = np.interp(u, stops_u, stops_rgb[:, channel])

    # Only a short crown segment is present. Its two ends dissolve into the
    # spray instead of meeting the ground like a drawn arch.
    theta = np.arctan2(ny, nx)
    theta_min = np.deg2rad(46.0)
    theta_max = np.deg2rad(134.0)
    fade = np.deg2rad(9.0)
    angular = smoothstep((theta - theta_min) / fade) * smoothstep((theta_max - theta) / fade)
    alpha = radial * angular
    # Subtle uneven brightness keeps it from reading like a perfect vector arc.
    angle = np.arctan2(nx, ny)
    shimmer = 0.94 + 0.06 * np.sin(angle * 11.0 + 0.8) * np.sin(angle * 23.0 + 1.7)
    alpha *= shimmer

    rgba = np.empty((size, size, 4), dtype=np.uint8)
    rgba[:, :, :3] = np.round(np.clip(rgb, 0.0, 1.0) * 255.0).astype(np.uint8)
    rgba[:, :, 3] = np.round(np.clip(alpha * 0.76, 0.0, 1.0) * 255.0).astype(np.uint8)
    Image.fromarray(rgba, "RGBA").save(OUT / "water_gate_rainbow.png", optimize=True)


def table(points: list[tuple[float, ...]], slot: int | None = None, interp: str = "LINEAR") -> str:
    lines: list[str] = []
    if slot is not None:
        lines.append(f"SLOT {slot}")
    lines.append(f"INTERP_MODE {interp}")
    for row in points:
        lines.append("\t" + "\t".join(f"{value:.6f}" for value in row))
    lines.append("END_KEYFRAME_TABLE")
    return "\n".join(lines)


def particle_block(
    name: str,
    *,
    max_particles: int,
    billboard: str,
    cell_start: int,
    cell_count: int,
    cell_random: int,
    size: list[tuple[float, float]],
    alpha: list[tuple[float, float]],
    length: list[tuple[float, float]],
    diffuse: float,
    ambient: float,
    tint: tuple[float, float, float],
    gravity: list[tuple[float, float]],
    turbulence: list[tuple[float, float]],
    drag: list[tuple[float, float]],
    spin: list[tuple[float, float]],
    collision: str = "DIE",
    elasticity: list[tuple[float, float]] | None = None,
) -> str:
    elasticity_curve = elasticity or [(0.0, 0.0), (1.0, 0.0)]
    return f"""PARTICLE
 NAME {name}
 MAX_PARTICLES {max_particles}
 BILLBOARD_MODE {billboard}
 BLEND_MODE BLEND
 TEX_CELLS_X {GRID}
 TEX_CELLS_Y {GRID}
 ANIM_CELL_START {cell_start}
 ANIM_CELL_COUNT {cell_count}
 ANIM_CELL_REPEAT 1
 ANIM_CELL_RANDOM {cell_random}
ANIM_CELL_KF
{table([(0.0, 0.0), (1.0, 1.0)])}
SIZE_CURVE
{table(size)}
ALPHA_CURVE
{table(alpha)}
LENGTH_CURVE
{table(length)}
INTENSITY_CURVE
{table([(0.0, 1000.0), (1.0, 1000.0)], interp="CUBIC_AVG")}
 DIFFUSE {diffuse:.6f}
 AMBIENT {ambient:.6f}
EMISSIVE
{table([(0.0, 0.0), (1.0, 0.0)], interp="CUBIC_AVG")}
TINT
{table([(0.0, *tint), (1.0, *tint)], interp="CUBIC_AVG")}
GRAVITY_CURVE
{table(gravity)}
TURBULENCE
{table(turbulence)}
DRAG_CURVE
{table(drag)}
SPIN_CURVE
{table(spin)}
ELASTICITY
{table(elasticity_curve, interp="CUBIC_AVG")}
 COLLISION_MODE {collision}
END_PARTICLE"""


def sub_emitter(
    particle_type: int,
    *,
    rate: str,
    speed: str,
    rotation_speed: list[tuple[float, ...]],
    heading: list[tuple[float, ...]],
    pitch: str,
    dx: list[tuple[float, ...]],
    dy: list[tuple[float, ...]],
    dz: list[tuple[float, ...]],
    rotation: list[tuple[float, ...]],
    ttl: list[tuple[float, ...]] | str,
    randomize_roll: int = 1,
) -> str:
    zero_delta = [(0.0, 0.0), (1.0, 0.0)]
    ttl_table = ttl if isinstance(ttl, str) else table(ttl)
    return f"""SUB_EMITTER
 PARTICLE_TYPE {particle_type}
EMIT_RATE
{rate}
INITIAL_SPEED
{speed}
ROTATION_SPEED
{table(rotation_speed)}
INITIAL_HEADING
{table(heading)}
INITIAL_PITCH
{pitch}
DX
{table(dx)}
DY
{table(dy)}
DZ
{table(dz)}
DLON
{table(zero_delta)}
DLAT
{table(zero_delta)}
DRAD
{table(zero_delta)}
INITIAL_ROTATION
{table(rotation)}
INITIAL_SIZE
{table([(0.0, 1.0, 1.0), (1.0, 1.0, 1.0)])}
INITIAL_ALPHA
{table([(0.0, 1.0, 1.0), (1.0, 1.0, 1.0)])}
TIME_TO_LIVE
{ttl_table}
 HIDE_UNTIL_COLLIDE 0
 RANDOMIZE_ROLL {randomize_roll}
 THINNING 0.000000
END_SUB_EMITTER"""


def zero_delta_points() -> list[tuple[float, ...]]:
    return [(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)]


def make_pss() -> str:
    # Every layer is born at the nozzle with the same launch velocity. The
    # breakup/mist layers share the core's drag until the crown, so their
    # trajectories are the same smooth parabola until they begin to show. Only
    # after the crown do their drag/turbulence curves diverge. This avoids a
    # second stream that visibly starts at a separate point at the apex.
    jet_particle = particle_block(
        "water_stream",
        max_particles=16384,
        billboard="AXIAL_BILLBOARD",
        cell_start=JET_START,
        cell_count=JET_COUNT,
        cell_random=1,
        size=[(0.0, 0.27), (0.20, 0.42), (0.60, 0.57), (0.82, 0.70), (0.93, 0.88), (1.0, 0.98)],
        alpha=[(0.0, 0.0), (0.03, 0.26), (0.20, 0.23), (0.58, 0.185), (0.72, 0.145),
               (0.82, 0.095), (0.89, 0.055), (0.94, 0.022), (0.98, 0.0), (1.0, 0.0)],
        length=[(0.0, 1.40), (0.22, 2.00), (0.60, 2.72), (0.82, 2.35), (0.94, 1.65), (1.0, 1.35)],
        diffuse=0.93,
        ambient=0.84,
        tint=(0.94, 0.98, 1.0),
        gravity=[(0.0, 1.0), (1.0, 1.0)],
        turbulence=[(0.0, 0.003), (0.50, 0.012), (0.85, 0.030), (1.0, 0.040)],
        drag=[(0.0, JET_DRAG_PER_S), (1.0, JET_DRAG_PER_S)],
        spin=[(0.0, 0.0), (1.0, 0.0)],
    )
    breakup_particle = particle_block(
        "water_breakup",
        max_particles=16384,
        billboard="AXIAL_BILLBOARD",
        cell_start=BREAKUP_START,
        cell_count=BREAKUP_COUNT,
        cell_random=1,
        size=[(0.0, 0.15), (0.30, 0.18), (0.40, 0.23), (0.46, 0.34), (0.55, 0.50),
              (0.70, 0.64), (0.88, 0.76), (1.0, 0.85)],
        alpha=[(0.0, 0.0), (0.30, 0.0), (0.36, 0.01), (0.42, 0.06), (0.46, 0.26),
               (0.52, 0.62), (0.62, 0.52), (0.78, 0.28), (0.90, 0.10), (0.98, 0.0), (1.0, 0.0)],
        length=[(0.0, 0.35), (0.30, 0.45), (0.40, 0.62), (0.46, 0.82), (0.55, 1.08),
                (0.70, 0.98), (0.88, 0.70), (1.0, 0.40)],
        diffuse=0.94,
        ambient=0.84,
        tint=(0.95, 0.985, 1.0),
        gravity=[(0.0, 1.0), (1.0, 1.0)],
        turbulence=[(0.0, 0.003), (0.44, 0.003), (0.56, 0.035), (0.80, 0.12), (1.0, 0.22)],
        drag=[(0.0, JET_DRAG_PER_S), (0.46, JET_DRAG_PER_S), (0.56, 0.24), (0.75, 0.34), (1.0, 0.55)],
        spin=[(0.0, 0.0), (1.0, 0.03)],
    )
    mist_particle = particle_block(
        "water_mist",
        max_particles=16384,
        billboard="BILLBOARD",
        cell_start=MIST_START,
        cell_count=MIST_COUNT,
        cell_random=1,
        size=[(0.0, 0.25), (0.30, 0.30), (0.35, 0.38), (0.40, 0.60), (0.45, 0.95),
              (0.52, 1.55), (0.60, 2.50), (0.72, 4.10), (0.86, 5.80), (1.0, 7.00)],
        alpha=[(0.0, 0.0), (0.30, 0.0), (0.32, 0.004), (0.36, 0.015), (0.40, 0.05),
               (0.43, 0.105), (0.46, 0.16), (0.50, 0.20), (0.58, 0.18), (0.68, 0.14),
               (0.80, 0.08), (0.90, 0.035), (0.97, 0.008), (1.0, 0.0)],
        length=[(0.0, 0.0), (1.0, 0.0)],
        diffuse=0.92,
        ambient=0.88,
        tint=(0.93, 0.97, 1.0),
        gravity=[(0.0, 1.0), (0.43, 1.0), (0.56, 0.86), (0.75, 0.78), (1.0, 0.90)],
        turbulence=[(0.0, 0.003), (0.42, 0.003), (0.52, 0.035), (0.70, 0.10), (1.0, 0.26)],
        drag=[(0.0, JET_DRAG_PER_S), (0.43, JET_DRAG_PER_S), (0.56, 0.22), (0.72, 0.42), (1.0, 0.74)],
        spin=[(0.0, 0.02), (1.0, 0.09)],
    )

    jet_rate = table([(0.0, 0.0, 0.0), (MAX_RATE_KEY, 0.95 * MAX_RATE_KEY, 1.05 * MAX_RATE_KEY)], slot=2)
    jet_speed = table([(0.0, 0.0, 0.0), (MAX_SPEED_KEY, 0.97 * MAX_SPEED_KEY, 1.03 * MAX_SPEED_KEY)], slot=0)
    jet_pitch = table(
        [(0.0, 0.0, 0.0), (MAX_ELEVATION_KEY, 0.985 * MAX_ELEVATION_KEY, 1.015 * MAX_ELEVATION_KEY)],
        slot=1,
    )
    jet_ttl = table(
        [(0.0, 0.0, 0.0),
         (MAX_JET_TTL_KEY, (1.0 - JET_TTL_JITTER) * MAX_JET_TTL_KEY,
          (1.0 + JET_TTL_JITTER) * MAX_JET_TTL_KEY)],
        slot=4,
    )
    jet_sub = sub_emitter(
        0,
        rate=jet_rate,
        speed=jet_speed,
        rotation_speed=[(0.0, -4.0, 4.0), (1.0, -4.0, 4.0)],
        heading=[(0.0, -1.2, 1.2), (1.0, -1.2, 1.2)],
        pitch=jet_pitch,
        dx=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)],
        dy=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)],
        dz=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)],
        rotation=[(0.0, 0.0, 360.0), (1.0, 0.0, 360.0)],
        ttl=jet_ttl,
    )

    mist_rate = table([(0.0, 0.0, 0.0), (MIST_RATE_KEY, 0.95 * MIST_RATE_KEY, 1.05 * MIST_RATE_KEY)], slot=3)
    mist_speed = table([(0.0, 0.0, 0.0), (MAX_SPEED_KEY, 96.0, 104.0)], slot=0)
    mist_pitch = table([(0.0, -3.0, 3.0), (MAX_ELEVATION_KEY, 97.0, 103.0)], slot=1)
    mist_ttl = table(
        [(0.0, 0.0, 0.0),
         (MAX_JET_TTL_KEY, MIST_LIFE_MULTIPLIER * MAX_JET_TTL_KEY * (1.0 - JET_TTL_JITTER),
          MIST_LIFE_MULTIPLIER * MAX_JET_TTL_KEY * (1.0 + JET_TTL_JITTER))],
        slot=4,
    )
    mist_sub = sub_emitter(
        2,
        rate=mist_rate,
        speed=mist_speed,
        rotation_speed=[(0.0, -8.0, 8.0), (1.0, -8.0, 8.0)],
        heading=[(0.0, -2.5, 2.5), (1.0, -2.5, 2.5)],
        pitch=mist_pitch,
        dx=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)],
        dy=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)],
        dz=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)],
        rotation=[(0.0, 0.0, 360.0), (1.0, 0.0, 360.0)],
        ttl=mist_ttl,
    )

    breakup_rate = table(
        [(0.0, 0.0, 0.0), (BREAKUP_RATE_KEY, 0.95 * BREAKUP_RATE_KEY, 1.05 * BREAKUP_RATE_KEY)],
        slot=5,
    )
    breakup_speed = table([(0.0, 0.0, 0.0), (MAX_SPEED_KEY, 97.0, 103.0)], slot=0)
    breakup_pitch = table([(0.0, -2.0, 2.0), (MAX_ELEVATION_KEY, 98.0, 102.0)], slot=1)
    breakup_ttl = table(
        [(0.0, 0.0, 0.0),
         (MAX_JET_TTL_KEY, BREAKUP_LIFE_MULTIPLIER * MAX_JET_TTL_KEY * (1.0 - JET_TTL_JITTER),
          BREAKUP_LIFE_MULTIPLIER * MAX_JET_TTL_KEY * (1.0 + JET_TTL_JITTER))],
        slot=4,
    )
    breakup_sub = sub_emitter(
        1,
        rate=breakup_rate,
        speed=breakup_speed,
        rotation_speed=[(0.0, -6.0, 6.0), (1.0, -6.0, 6.0)],
        heading=[(0.0, -1.8, 1.8), (1.0, -1.8, 1.8)],
        pitch=breakup_pitch,
        dx=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)],
        dy=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)],
        dz=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)],
        rotation=[(0.0, 0.0, 360.0), (1.0, 0.0, 360.0)],
        ttl=breakup_ttl,
    )

    return f"""A
1200
PARTICLE_SYSTEM

 TEXTURE water_gate.png
{jet_particle}
{breakup_particle}
{mist_particle}
EMITTER
 NAME water_gate_jet
 EMIT_MODE STREAM
{jet_sub}
{breakup_sub}
{mist_sub}
DATAREFS 6
DREF watergate/spray/speed_mps
DREF watergate/spray/elevation_deg
DREF watergate/spray/core_rate
DREF watergate/spray/mist_rate
DREF watergate/spray/jet_ttl_s
DREF watergate/spray/breakup_rate
END_EMITTER
 TEX_CELLS_X {GRID}
 TEX_CELLS_Y {GRID}
DATAREFS 0
END_PARTICLE_SYSTEM
"""


def make_bow_pss() -> str:
    return f"""A
1200
PARTICLE_SYSTEM

 TEXTURE water_gate_rainbow.png
PARTICLE
 NAME rainbow_arc
 MAX_PARTICLES 2
 BILLBOARD_MODE BILLBOARD
 BLEND_MODE ADD
 TEX_CELLS_X 1
 TEX_CELLS_Y 1
 ANIM_CELL_START 0
 ANIM_CELL_COUNT 1
 ANIM_CELL_REPEAT 1
 ANIM_CELL_RANDOM 0
ANIM_CELL_KF
{table([(0.0, 0.0), (1.0, 0.0)])}
SIZE_CURVE
{table([(0.0, 1.0), (1.0, 1.0)])}
ALPHA_CURVE
{table([(0.0, 1.0), (1.0, 1.0)])}
LENGTH_CURVE
{table([(0.0, 0.0), (1.0, 0.0)])}
INTENSITY_CURVE
{table([(0.0, 1000.0), (1.0, 1000.0)], interp="CUBIC_AVG")}
 DIFFUSE 0.0
 AMBIENT 0.0
EMISSIVE
{table([(0.0, 0.0), (BOW_EMISSIVE_KEY, BOW_EMISSIVE_KEY)], slot=2)}
TINT
{table([(0.0, 1.0, 1.0, 1.0), (1.0, 1.0, 1.0, 1.0)], interp="CUBIC_AVG")}
GRAVITY_CURVE
{table([(0.0, 0.0), (1.0, 0.0)])}
TURBULENCE
{table([(0.0, 0.0), (1.0, 0.0)])}
DRAG_CURVE
{table([(0.0, 0.0), (1.0, 0.0)])}
SPIN_CURVE
{table([(0.0, 0.0), (1.0, 0.0)])}
ELASTICITY
{table([(0.0, 0.0), (1.0, 0.0)], interp="CUBIC_AVG")}
 COLLISION_MODE NONE
END_PARTICLE
EMITTER
 NAME water_gate_bow
 EMIT_MODE ATTACH
SUB_EMITTER
 PARTICLE_TYPE 0
EMIT_RATE
{table([(0.0, 1.0, 1.0), (1.0, 1.0, 1.0)])}
INITIAL_SPEED
{table([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)])}
ROTATION_SPEED
{table([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)])}
INITIAL_HEADING
{table([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)])}
INITIAL_PITCH
{table([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)])}
DX
{table([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)])}
DY
{table([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)])}
DZ
{table([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)])}
DLON
{table([(0.0, 0.0), (1.0, 0.0)])}
DLAT
{table([(0.0, 0.0), (1.0, 0.0)])}
DRAD
{table([(0.0, 0.0), (1.0, 0.0)])}
INITIAL_ROTATION
{table([(0.0, 0.0, 0.0), (1.0, 0.0, 0.0)])}
INITIAL_SIZE
{table([(0.0, 0.0, 0.0), (MAX_BOW_SIZE_M, MAX_BOW_SIZE_M, MAX_BOW_SIZE_M)], slot=1)}
INITIAL_ALPHA
{table([(0.0, 0.0, 0.0), (1.0, 1.0, 1.0)], slot=0)}
TIME_TO_LIVE
{table([(0.0, 3600.0, 3600.0), (1.0, 3600.0, 3600.0)])}
 HIDE_UNTIL_COLLIDE 0
 RANDOMIZE_ROLL 0
 THINNING 0.000000
END_SUB_EMITTER
DATAREFS 3
DREF watergate/bow/strength
DREF watergate/bow/size_m
DREF watergate/bow/radiance
END_EMITTER
 TEX_CELLS_X 1
 TEX_CELLS_Y 1
DATAREFS 0
END_PARTICLE_SYSTEM
"""


def make_emitter_obj(emitter_name: str, particle_file: str, comment: str) -> str:
    return f"""A
800
OBJ

TEXTURE
PARTICLE_SYSTEM {particle_file}
POINT_COUNTS 0 0 0 0

EMITTER {emitter_name} 0 0 0 0 0 0 0

# {comment}
"""


def validate_pss_text(name: str, text: str) -> None:
    raw_lines = text.splitlines()
    lines = [line.strip() for line in raw_lines]
    assert lines.count("PARTICLE_SYSTEM") == lines.count("END_PARTICLE_SYSTEM") == 1
    assert lines.count("PARTICLE") == lines.count("END_PARTICLE")
    assert lines.count("EMITTER") == lines.count("END_EMITTER")
    assert lines.count("SUB_EMITTER") == lines.count("END_SUB_EMITTER")
    assert sum(line.startswith("SLOT ") for line in lines) <= lines.count("END_KEYFRAME_TABLE")
    section = ""
    widths: dict[str, set[int]] = {}
    for raw, line in zip(raw_lines, lines):
        if raw.startswith("\t"):
            widths.setdefault(section, set()).add(len(line.split()))
        elif line and line not in ("INTERP_MODE LINEAR", "INTERP_MODE CUBIC_AVG"):
            section = line
    assert widths.get("TINT") == {4}, (name, widths.get("TINT"))
    for curve, observed in widths.items():
        assert all(2 <= count <= 4 for count in observed), (name, curve, observed)
    assert name.endswith((".pss", ".png", ".obj"))


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    alpha = build_atlas()
    save_atlas(alpha)
    make_bow_image()

    pss = make_pss()
    bow_pss = make_bow_pss()
    for name, text in (("water_gate.pss", pss), ("water_gate_rainbow.pss", bow_pss)):
        validate_pss_text(name, text)
        (OUT / name).write_text(text, encoding="utf-8", newline="\n")

    objs = {
        "water_gate_emitter.obj": make_emitter_obj(
            "water_gate_jet", "water_gate.pss", "Water Gate nozzle jet emitter; positioned through XPLMInstance."
        ),
        "water_gate_rainbow.obj": make_emitter_obj(
            "water_gate_bow", "water_gate_rainbow.pss", "Water Gate attached mist-bow sprite emitter."
        ),
    }
    for name, text in objs.items():
        (OUT / name).write_text(text, encoding="utf-8", newline="\n")
    stale = OUT / "water_gate_crown.obj"
    if stale.exists():
        stale.unlink()

    print(f"Wrote {len(list(OUT.iterdir()))} particle resources to {OUT}")
    for start, count, label in (
        (JET_START, JET_COUNT, "jet"),
        (BREAKUP_START, BREAKUP_COUNT, "breakup"),
        (MIST_START, MIST_COUNT, "mist"),
    ):
        cells = []
        for index in range(start, start + count):
            row, col = divmod(index, GRID)
            cells.append(alpha[row * CELL:(row + 1) * CELL, col * CELL:(col + 1) * CELL])
        print(
            f"  {label:7s} cells {start}..{start + count - 1}: "
            f"max={max(float(c.max()) for c in cells):.2f}, "
            f"mean={np.mean(cells):.3f}, nonempty={sum(float(c.mean()) > 0.01 for c in cells)}/{count}"
        )


if __name__ == "__main__":
    main()
