# A small BC7 writer for the preview pictures (Pillow reads BC7 but cannot write it). Opaque pictures only, and only
# BC7 mode 6 (one pair of 7+1 bit end colours per 4x4 block, 16 steps between them), which suits screenshots well.
# Writes a DDS with the DX10 header (BC7_UNORM), which OSF Settings accepts.
import struct
import numpy as np

WEIGHTS = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64], np.int32)


def _quantize(e):
    # alpha must decode to 255, so the shared low bit is 1: colour values are odd
    return np.clip(np.rint((e - 1.0) / 2.0), 0, 127).astype(np.int32)


def _assign(px, q0, q1):
    e0, e1 = q0 * 2 + 1, q1 * 2 + 1
    pal = ((64 - WEIGHTS)[None, :, None] * e0[:, None, :] + WEIGHTS[None, :, None] * e1[:, None, :] + 32) >> 6
    d = ((px[:, :, None, :] - pal[:, None, :, :]) ** 2).sum(-1)  # block, pixel, step
    idx = d.argmin(-1)
    return idx, d.min(-1).sum(-1)


def _blocks(px):
    # first guess: the ends of the block's main colour direction
    f = px.astype(np.float64)
    mean = f.mean(1)
    c = f - mean[:, None, :]
    cov = np.einsum("bpi,bpj->bij", c, c)
    axis = f.max(1) - f.min(1) + 1e-3
    for _ in range(8):
        axis = np.einsum("bij,bj->bi", cov, axis) + 1e-9 * axis
        axis /= np.linalg.norm(axis, axis=1, keepdims=True) + 1e-30
    t = np.einsum("bpi,bi->bp", c, axis)
    q0 = _quantize(mean + t.min(1)[:, None] * axis)
    q1 = _quantize(mean + t.max(1)[:, None] * axis)
    idx, err = _assign(px, q0, q1)
    # then fit the ends to the chosen steps (least squares), keeping whatever is better
    for _ in range(3):
        w = WEIGHTS[idx] / 64.0
        a, b = 1.0 - w, w
        aa, ab, bb = (a * a).sum(1), (a * b).sum(1), (b * b).sum(1)
        ax = np.einsum("bp,bpi->bi", a, f)
        bx = np.einsum("bp,bpi->bi", b, f)
        det = aa * bb - ab * ab
        ok = det > 1e-8
        det = np.where(ok, det, 1.0)
        n0 = np.where(ok[:, None], _quantize((bb[:, None] * ax - ab[:, None] * bx) / det[:, None]), q0)
        n1 = np.where(ok[:, None], _quantize((aa[:, None] * bx - ab[:, None] * ax) / det[:, None]), q1)
        nidx, nerr = _assign(px, n0, n1)
        better = nerr < err
        q0 = np.where(better[:, None], n0, q0)
        q1 = np.where(better[:, None], n1, q1)
        idx = np.where(better[:, None], nidx, idx)
        err = np.where(better, nerr, err)
    # the first pixel's step is stored in 3 bits: swap the ends where it needs the fourth
    swap = idx[:, 0] >= 8
    q0, q1 = np.where(swap[:, None], q1, q0), np.where(swap[:, None], q0, q1)
    idx = np.where(swap[:, None], 15 - idx, idx)
    return q0, q1, idx


def _pack(q0, q1, idx):
    n = len(q0)
    lo = np.full(n, 1 << 6, np.uint64)  # mode 6
    shift = 7
    for ch in range(3):
        for q in (q0, q1):
            lo |= q[:, ch].astype(np.uint64) << np.uint64(shift)
            shift += 7
    lo |= np.uint64(127) << np.uint64(49)  # alpha, both ends
    lo |= np.uint64(127) << np.uint64(56)
    lo |= np.uint64(1) << np.uint64(63)    # low bit of the first end
    hi = np.full(n, 1, np.uint64)          # low bit of the second end
    shift = 1
    for p in range(16):
        hi |= idx[:, p].astype(np.uint64) << np.uint64(shift)
        shift += 3 if p == 0 else 4
    return np.stack([lo, hi], 1).astype("<u8").tobytes()


def save(im, path):
    a = np.asarray(im.convert("RGB"), np.int32)
    h, w = a.shape[:2]
    assert w % 4 == 0 and h % 4 == 0
    px = a.reshape(h // 4, 4, w // 4, 4, 3).swapaxes(1, 2).reshape(-1, 16, 3)
    data = b"".join(_pack(*_blocks(px[i:i + 8192])) for i in range(0, len(px), 8192))
    header = struct.pack("<4s7I44x2I4s20x5I", b"DDS ", 124, 0x81007, h, w, len(data), 0, 1,
                         32, 0x4, b"DX10", 0x1000, 0, 0, 0, 0)
    header += struct.pack("<5I", 98, 3, 0, 1, 0)  # BC7_UNORM, 2D
    with open(path, "wb") as f:
        f.write(header + data)
