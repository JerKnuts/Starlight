// 0.6.70: the sun pass's ray code, shared with RtProbe.hlsl so a probe traces exactly what the pass traces (the probe's
// own simpler ray said "reached the sun" inside a shadow the pass drew: New Atlantis spaceport planter wall).
// Needs: Scene, kSolidMask, PerSceneRows, AlphaFlags, SoftFlags, BiasBase, BiasPerUnit, DepthScale, MaxDistance and
// AlphaTest.hlsli.

// 0.1.22: start shadow rays from the TLAS surface, not the depth buffer. The two disagree by ~1% of the
// view distance (13 cm at 13 m), so a ray started at the depth point can begin just inside the
// surface and hit its own back face. Trace the camera ray first; if it hits near the depth distance,
// start just in front of that hit. Otherwise (surface not in the TLAS) fall back to the depth point.
// 0.5.179: the object the start point lies inside (a coarse distance shell the game doesn't draw up close, standing in
// front of the real wall), or 0xFFFFFFFF. Set by ShadowRayOrigin, read by TraceSun: a ray leaving it hits its back
// face, at any distance, and that never counts as a shadow. RT08: a 16 m shell 9-20 cm in front of a wall panel.
static uint g_shellInst = 0xFFFFFFFFu;
// 0.43.11: the drawn surface is not in the ray scene at all (the camera ray finds nothing within the depth tolerance:
// seabed seen through water, Abbas Seaweed Farm probes 20:32). The ray then starts at the depth point, and copies of
// scenery stacked on that spot (mesh 11025, 0.0-0.1 m in front of it) blocked the sun in blocky, flickering squares.
// Front faces closer than kMissingSurfaceGap to such a start are the stand-ins of the surface itself, not shadow casters.
static bool g_startMissing = false;
static const float kMissingSurfaceGap = 0.25f;
// 0.5.242: the pixel is a character (the camera ray hit a character copy, hit group 2, at the depth distance).
static bool g_pixelOnChar = false;
// 0.5.243: the object the camera ray hit at this pixel (the shaded surface itself), or 0xFFFFFFFF.
static uint g_pixelInst = 0xFFFFFFFFu;
// 0.6.24: the shaded object's placement (object-to-world). Objects are built from several parts (separate instances with
// the same placement): a crate's frame and its panels. Where two parts meet or overlap, the camera ray picked one or the
// other from frame to frame (DLSS jitter), and the contact shadow took the other part, 1 cm away, as a blocker: the seam
// shadow blinked (owner probes 02:36, instances 30877 / 30874, identical placement, sun ray "blocked 0.01 m from the
// surface"). The contact shadow now skips every part with the shaded object's placement.
static float3x4 g_pixelXf = (float3x4)0;
static bool g_pixelXfValid = false;
bool SamePlacement(float3x4 m)
{
    if (!g_pixelXfValid)
        return false;
    const float3x4 d = abs(m - g_pixelXf);
    return dot(d[0] + d[1] + d[2], 1.0f.xxxx) < 1e-3f;
}

// 0.5.242: contact shadow from characters. The sun ray starts BiasBase (0.1 m) toward the sun from the ground, and skips
// characters within kCharSelf 0.2 m of its start (so a character doesn't speckle its own body): together they cut the
// shadow away right at the feet, which then started a few inches from the shoe (owner's screenshot, 0.5.241). For a
// pixel that is NOT a character: a short ray from the ground point itself, against characters only.
bool CharContactShadow(float3 pw, float3 dir, float viewDist)
{
    RayDesc r;
    r.Origin = pw + dir * (0.01f + viewDist * 0.0005f);
    r.Direction = dir;
    r.TMin = 0.0f;
    r.TMax = 1.0f;
    RayQuery<RAY_FLAG_CULL_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, r);
    uint c = 0;
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE || q.CandidateInstanceContributionToHitGroupIndex() != 2u)
            continue;  // characters only
        if (++c > 16)
        {
            q.Abort();
            break;
        }
        if (AlphaPasses(q.CandidateInstanceID(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics()))
        {
            q.CommitNonOpaqueTriangleHit();
            q.Abort();
        }
    }
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// 0.6.71: what the contact ray hit (for the probe): instance or 0xFFFFFFFF, distance, hit group | front << 8 | alpha << 9.
static uint g_contactInst = 0xFFFFFFFFu;
static float g_contactT = -1.0f;
static uint g_contactBits = 0u;

// 0.5.243: contact shadow from any object, over the stretch the main sun ray skips (its start offset, BiasBase + per-km):
// a chair's foot cast its shadow a couple of inches away from it (owner's tfc probe). From the depth point itself; front
// faces only (a duplicate of the surface lying over it is seen from below = back face); not the shaded object itself, not
// the first-person body, not coarse stand-ins (hit group 3); alpha tested.
bool ContactShadow(float3 pw, float3 dir, float viewDist)
{
    RayDesc r;
    r.Origin = pw + dir * (0.005f + viewDist * 0.0005f);
    r.Direction = dir;
    r.TMin = 0.0f;
    r.TMax = BiasBase + viewDist * BiasPerUnit + 0.03f;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_BACK_FACING_TRIANGLES> q;
    q.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, r);
    uint c = 0;
    float alphaT = -1.0f;
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        const uint hg = q.CandidateInstanceContributionToHitGroupIndex();
        if (hg == 1u || hg == 3u || q.CandidateInstanceID() == g_pixelInst || SamePlacement(q.CandidateObjectToWorld3x4()))
            continue;
        if (++c > 16)
        {
            q.Abort();
            break;
        }
        if (AlphaPasses(q.CandidateInstanceID(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics()))
        {
            alphaT = q.CandidateTriangleRayT();
            q.CommitNonOpaqueTriangleHit();
        }
    }
    g_contactInst = 0xFFFFFFFFu;
    g_contactT = -1.0f;
    g_contactBits = 0u;
    // opaque hits commit automatically: reject the shaded object itself and stand-ins there too
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return false;
    const uint hg = q.CommittedInstanceContributionToHitGroupIndex();
    // 0.37.14: opaque back faces never count. RAY_FLAG_CULL_BACK_FACING_TRIANGLES does nothing here (every instance disables
    // culling), so the underside of a piece lying a few cm over the ground shadowed it: a dark V on a New Atlantis path
    // (probe 22:43:22, instance 25278 at 0.04 m, back face). Alpha-tested leaves keep both sides.
    const bool backOfSolid = !q.CommittedTriangleFrontFace() && q.CommittedRayT() != alphaT;
    const bool blocked = !backOfSolid && q.CommittedInstanceID() != g_pixelInst && hg != 1u && hg != 3u && !SamePlacement(q.CommittedObjectToWorld3x4());
    if (blocked)
    {
        g_contactInst = q.CommittedInstanceID();
        g_contactT = q.CommittedRayT();
        g_contactBits = hg | (q.CommittedTriangleFrontFace() ? 0x100u : 0u) | (q.CommittedRayT() == alphaT ? 0x200u : 0u);
    }
    return blocked;
}

// 0.6.72: the camera ray below skips plain glass (mask 0x02), so a solid object wrongly tagged glass was never "the
// pixel's object": the spaceport planter wall (materials 1481 / 1493, see-through flags 0x13, copies flipping between
// mask 0x02 and 0x03). The contact ray then took the wall's own copy, 1.5 cm off the depth point, as a blocker and drew
// dark patches, one per wall piece in glass state (0.6.71 probes 20:41:49-54: "contact ray blocker: instance 25637 at
// 0.014 m ... the pixel's own instance -1"). Real glass is not in the depth buffer, so a glass-tagged surface met right
// at the depth distance is what the game drew there. It names the pixel's object only; the ray start is unchanged.
// Also when the camera ray stopped on something clearly off the depth surface (a vine card hanging in front of the wall,
// 0.6.71 grid: contact blocker 25637 "on pixel instance 39985").
void PixelFromGlassTagged(float3 cam, float3 dir, float viewDist, float firstT)
{
    const float tolG = 0.05f + viewDist * 0.01f;
    if (g_pixelOnChar || (g_pixelInst != 0xFFFFFFFFu && abs(firstT - viewDist) < tolG))
        return;
    RayDesc r;
    r.Origin = cam;
    r.Direction = dir;
    r.TMin = max(viewDist - tolG, 0.0f);
    r.TMax = viewDist + tolG;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> gq;
    gq.TraceRayInline(Scene, (AlphaFlags & 1u) ? RAY_FLAG_NONE : RAY_FLAG_FORCE_OPAQUE, 0x02u, r);
    uint cands = 0;
    while (gq.Proceed())
    {
        if (gq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        if (++cands > 16)
        {
            gq.Abort();
            break;
        }
        if (AlphaPasses(gq.CandidateInstanceID(), gq.CandidatePrimitiveIndex(), gq.CandidateTriangleBarycentrics()))
            gq.CommitNonOpaqueTriangleHit();
    }
    if (gq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        g_pixelInst = gq.CommittedInstanceID();
        g_pixelXf = gq.CommittedObjectToWorld3x4();
        g_pixelXfValid = true;
    }
    if (g_pixelInst != 0xFFFFFFFFu)
        return;
    // 0.24.14: nothing found that close. A solid object whose copy sits further in front of the drawn surface than that
    // (a rock at another detail level: 8 cm at 2.5 m, 12 cm at 4.4 m) is filed as a decal, so it stays glass-tagged, and
    // its own copy shadowed it through the contact ray and the sun ray: flickering shadows (Abbas Seaweed Farm probes
    // 18:45:12 / 18:45:15, instance 41487, "pixel's own instance -1"). Look again as far forward as the decal rule reaches
    // (capped at 1 m); the depth point is inside such an object, so its back faces don't shadow it either.
    RayDesc w;
    w.Origin = cam;
    w.Direction = dir;
    w.TMin = max(viewDist - min(0.15f + viewDist * 0.03f, 1.0f), 0.0f);
    w.TMax = viewDist;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> wq;
    wq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x02u, w);
    wq.Proceed();
    if (wq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        g_pixelInst = wq.CommittedInstanceID();
        g_pixelXf = wq.CommittedObjectToWorld3x4();
        g_pixelXfValid = true;
        if (g_shellInst == 0xFFFFFFFFu)
            g_shellInst = g_pixelInst;
    }
}

float3 ShadowRayOrigin(float3 posRel, float viewDist, float3 toSun, out bool fromTlas)
{
    g_shellInst = 0xFFFFFFFFu;
    g_startMissing = false;
    g_pixelOnChar = false;
    g_pixelInst = 0xFFFFFFFFu;
    g_pixelXfValid = false;
    const float3 cam = PerSceneRows[0].xyz;
    const float3 dir = posRel / viewDist;
    // 0.5.176: search only around the depth distance, and skip plain glass (mask 0x02: the game doesn't write it to depth).
    // RT08: the glass along an arch stands in front of a wall panel. The camera ray stopped on it, the start point fell
    // back to the depth point (about 1% deeper than our copy of the panel: 12 cm at 18 m), and the lattice shadow on the
    // panel was taken as if the panel were set back. As the camera moved, the glass edge slid across the panel and the
    // shadow lines jumped there. Anything clearly in front of what the game shows is not the surface we want anyway.
    const float tol = max(0.15f, viewDist * 0.05f);
    // 0.5.177: SoftFlags bit 28 (Alt+Numpad 3) = start at the depth point (the surface the game drew). RT08: our copy of a
    // wall panel switched between a 320- and a 626-triangle mesh as the game swapped its detail level, its surface 19 or
    // 9 cm in front of the drawn one, and the lattice shadow sampled on it jumped. A start inside our copy leaves
    // through a back face, which TraceSun passes within the self-gap.
    RayDesc primary;
    primary.Origin = cam;
    primary.Direction = dir;
    primary.TMin = max(viewDist - tol, 0.0f);
    primary.TMax = viewDist * 1.1f + 1.0f;
    // 0.5.56: the camera ray runs the alpha test too. Forced opaque, it stopped on the see-through parts of leaf and
    // vine cards hanging in front of a wall (up to 5% of the view distance in front of it), and the sun ray then
    // started from the card: tree shadows on walls swelled and shrank as the camera moved, since which pixels hit a
    // card changed every frame. Characters' own copies and the first-person body are skipped here as well.
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> pq;
    pq.TraceRayInline(Scene, (AlphaFlags & 1u) ? RAY_FLAG_NONE : RAY_FLAG_FORCE_OPAQUE, 0x01u, primary);  // 0.5.176: no plain glass
    uint cands = 0;
    while (pq.Proceed())
    {
        if (pq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        if (pq.CandidateInstanceContributionToHitGroupIndex() == 1u)
            continue;
        if (++cands > 64)
        {
            pq.Abort();
            break;
        }
        if (AlphaPasses(pq.CandidateInstanceID(), pq.CandidatePrimitiveIndex(), pq.CandidateTriangleBarycentrics()))
            pq.CommitNonOpaqueTriangleHit();
    }
    if (pq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        const float t = pq.CommittedRayT();
        g_pixelOnChar = pq.CommittedInstanceContributionToHitGroupIndex() == 2u;  // 0.5.242
        if (abs(t - viewDist) < tol)
        {
            g_pixelInst = pq.CommittedInstanceID();  // 0.5.243
            g_pixelXf = pq.CommittedObjectToWorld3x4();  // 0.6.24
            g_pixelXfValid = true;
        }
        // 0.5.179: hit clearly in front of the depth point: the depth point is inside this object.
        if (t < viewDist - (0.02f + viewDist * 0.002f))
            g_shellInst = pq.CommittedInstanceID();
        PixelFromGlassTagged(cam, dir, viewDist, t);  // 0.6.72
        if (SoftFlags & (1u << 28))
        {
            fromTlas = false;  // 0.5.177: start at the depth point (default since 0.5.178)
            g_startMissing = abs(t - viewDist) >= tol;  // 0.43.11
            return cam + posRel * DepthScale + toSun * (BiasBase + viewDist * BiasPerUnit);  // 0.6.19: x DepthScale
        }
        if (abs(t - viewDist) < tol)
        {
            fromTlas = true;
            return cam + dir * (t - 0.01f - t * 0.0005f) + toSun * 0.02f;
        }
    }
    if (pq.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        PixelFromGlassTagged(cam, dir, viewDist, -1.0f);  // 0.6.72
    fromTlas = false;
    g_startMissing = true;  // 0.43.11
    return cam + posRel * DepthScale + toSun * (BiasBase + viewDist * BiasPerUnit);  // 0.6.19: x DepthScale
}

// ---- 0.1.30 soft shadows ----
float InterleavedGradientNoise(float2 p)
{
    return frac(52.9829189f * frac(dot(p, float2(0.06711056f, 0.00583715f))));
}

// 0.6.71: set by TraceSunOnce / TraceSunNearest for their committed hit: an alpha-tested surface (committed through the
// cutout test), and whether it belongs to the shaded object (same instance or same placement).
static bool g_hitAlpha = false;
static bool g_hitOwn = false;
// 0.42.5: the coarse ground tiles (hit group 3 under 80 m across; giant blocks are far larger). The game never draws them
// and they float up to 3 m over the drawn ground, where their top side threw big shadows with nothing above (mine exterior,
// probes 20:57: tile 2354, 2 m over the floor). A hit less than kTileHeight above the ray's start doesn't block.
static bool g_hitTile = false;
static const float kTileHeight = 3.0f;
bool IsGroundTile(float3x4 o2w) { return dot(float3(o2w[0][0], o2w[1][0], o2w[2][0]), float3(o2w[0][0], o2w[1][0], o2w[2][0])) < 40.0f * 40.0f; }

// Traces one shadow ray toward `dir`; returns true if blocked, with the blocker distance in `hitT`.
bool TraceSunOnce(RayDesc ray, out float hitT, out bool frontFace, out bool giant, out uint inst);
bool TraceSunNearest(RayDesc ray, out float hitT, out bool frontFace, out bool giant, out uint inst);

// 0.5.55: a back-face hit within selfGap of the start is passed through (up to twice), as reflections (0.5.33), GI
// (0.5.46) and lamp shadows (0.5.45) do. Far buildings are drawn with a simpler level-of-detail mesh than our RT copy
// (metres apart at a few hundred metres), so the ray could start inside our copy and hit its inner face: whole distant
// buildings went fully shadowed, and flipped back as the game switched detail levels while the player moved.
bool TraceSun(float3 origin, float3 dir, float selfGap, out float hitT)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0f;
    ray.TMax = MaxDistance;
    bool front, giant;
    uint inst;
    // 0.5.173: the first trace accepts ANY hit, not the nearest. When that hit is one to pass (a giant block's back
    // face, or a self-hit), restarting past it skipped whatever lay between: RT03, under the spaceport roof (24 m up),
    // the first hit was sometimes a distant-detail block's back face far beyond it, so the roof was skipped and the
    // floor went lit. Which hit comes first depends on the TLAS layout, which changes every frame (instances are
    // packed in GPU order), so the shadow flipped for seconds at a time. After the first pass-through hit, trace
    // again from the start for the nearest hit, and step through hits in order from there.
    bool nearest = false;
    [loop] for (uint tries = 0; tries < 6; ++tries)  // 0.42.5: 6 (was 4), tiles can be passed too
    {
        const bool hit = nearest ? TraceSunNearest(ray, hitT, front, giant, inst) : TraceSunOnce(ray, hitT, front, giant, inst);
        if (!hit)
            return false;
        // 0.5.132: a back face of a giant object (hit group 3: distant-detail blocks) never blocks, wherever it is.
        // 0.5.179: nor does a back face of the shell the ray starts inside.
        // 0.6.71: an alpha-tested card (leaves, vines) is single-sided: its back face is as real as its front, and the
        // ray cannot have started inside it. Only the shaded object's own cards (a leaf pixel on its own tree) and the
        // first 0.1 m still pass. The self-gap grows 6 cm per metre of view distance, so a vine hanging 0.27 m in front
        // of the spaceport planter wall shadowed it up close and lost its shadow from ~3 m back (0.6.70 probes 20:34:54
        // and 20:34:58: same wall point, same vine instance, pass "shadowed" at 1.9 m and "lit" at 6.5 m).
        const bool pass = (!front && (giant ||
            (g_hitAlpha ? (hitT < 0.1f || (g_hitOwn && hitT < selfGap)) : (hitT < selfGap || inst == g_shellInst)))) ||
            (g_hitTile && hitT * dir.z < kTileHeight) ||  // 0.42.5
            (g_startMissing && front && !g_hitAlpha && hitT < kMissingSurfaceGap) ||  // 0.43.11
            // 0.43.16: anything within 1 m of the camera is held or worn (gun, hands, helmet) and not always tagged as the player
            // (Seaweed Farm probe 21:11: untagged parts at 0.4 m). The game casts no first-person shadows: a black copy of the gun
            // followed the crosshair over the water. Pass it.
            (length(ray.Origin + ray.Direction * hitT - PerSceneRows[0].xyz) < 1.0f);
        if (!pass || tries == 5)
            return true;
        if (!nearest)
        {
            nearest = true;  // same ray again, nearest hit first
            continue;
        }
        ray.TMin = hitT + 0.01f;
    }
    return true;
}

// 0.5.173: TraceSunOnce, but the committed hit is the nearest one (no ACCEPT_FIRST_HIT).
bool TraceSunNearest(RayDesc ray, out float hitT, out bool frontFace, out bool giant, out uint inst)
{
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(Scene, (AlphaFlags & 1u) ? RAY_FLAG_NONE : RAY_FLAG_FORCE_OPAQUE, kSolidMask, ray);
    uint candidates = 0;
    float alphaT = -1.0f;  // 0.6.71
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        if (q.CandidateInstanceContributionToHitGroupIndex() == 1u)
            continue;
        if (q.CandidateInstanceContributionToHitGroupIndex() == 2u && q.CandidateTriangleRayT() <= 0.2f)
            continue;
        if (++candidates > 64)
        {
            alphaT = q.CandidateTriangleRayT();
            q.CommitNonOpaqueTriangleHit();  // over the cap: counts as blocked here
            q.Abort();
        }
        else if (AlphaPasses(q.CandidateInstanceID(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics()))
        {
            alphaT = q.CandidateTriangleRayT();
            q.CommitNonOpaqueTriangleHit();
        }
    }
    const bool hit = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    hitT = hit ? q.CommittedRayT() : 0.0f;
    frontFace = hit && q.CommittedTriangleFrontFace();
    giant = hit && q.CommittedInstanceContributionToHitGroupIndex() == 3u;
    inst = hit ? q.CommittedInstanceID() : 0xFFFFFFFFu;
    g_hitAlpha = hit && q.CommittedRayT() == alphaT;  // 0.6.71
    g_hitOwn = hit && (inst == g_pixelInst || SamePlacement(q.CommittedObjectToWorld3x4()));
    g_hitTile = giant && IsGroundTile(q.CommittedObjectToWorld3x4());  // 0.42.5
    return hit;
}

bool TraceSunOnce(RayDesc ray, out float hitT, out bool frontFace, out bool giant, out uint inst)
{
    // 0.1.23: opaque geometry commits automatically; alpha-tested instances (FORCE_NON_OPAQUE in the TLAS)
    // come back as candidates and are committed only where their opacity texture is solid.
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(Scene, (AlphaFlags & 1u) ? RAY_FLAG_NONE : RAY_FLAG_FORCE_OPAQUE, kSolidMask, ray);
    // 0.2.12: at most 64 alpha-tested candidates per ray. Mid-load, the scene can briefly hold huge or misplaced
    // shapes, and one ray crossing thousands of leaf triangles (a texture fetch each) across millions of rays made
    // a frame take seconds: a GPU hang (TDR). Past the cap the ray counts as blocked.
    uint candidates = 0;
    float alphaT = -1.0f;  // 0.6.71
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        // 0.5.49: the first-person player's body (hit group 1) casts no shadow. The game doesn't animate it in first
        // person, so our copy cast a T-pose shadow (on counters with RT lamps). In third person it isn't tagged.
        if (q.CandidateInstanceContributionToHitGroupIndex() == 1u)
            continue;
        // 0.5.12: characters don't shadow themselves through their slightly-off skinned copy (splotchy faces).
        if (q.CandidateInstanceContributionToHitGroupIndex() == 2u && q.CandidateTriangleRayT() <= 0.2f)
            continue;
        if (++candidates > 64 ||
            AlphaPasses(q.CandidateInstanceID(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics()))
        {
            alphaT = q.CandidateTriangleRayT();  // 0.6.71
            q.CommitNonOpaqueTriangleHit();
            q.Abort();
        }
    }
    const bool hit = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    hitT = hit ? q.CommittedRayT() : 0.0f;
    frontFace = hit && q.CommittedTriangleFrontFace();
    giant = hit && q.CommittedInstanceContributionToHitGroupIndex() == 3u;  // 0.5.132
    inst = hit ? q.CommittedInstanceID() : 0xFFFFFFFFu;
    g_hitAlpha = hit && q.CommittedRayT() == alphaT;  // 0.6.71
    g_hitOwn = hit && (inst == g_pixelInst || SamePlacement(q.CommittedObjectToWorld3x4()));
    g_hitTile = giant && IsGroundTile(q.CommittedObjectToWorld3x4());  // 0.42.5
    return hit;
}

