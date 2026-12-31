// 0.108.0: which side of the live RT off / on comparison a point of the screen is on. Shared by every pass that needs it.
// 0.109.2: one upright line only. u = 0 left .. 1 right; side.x = where the line is, side.y = +1 ray tracing right of it, -1 left
// (src/Compare.cpp). Below 0 = the "off" side.
float CompareSide(float u, float2 side)
{
    return (u - side.x) * side.y;
}
