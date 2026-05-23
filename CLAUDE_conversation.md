# project instructions
This project is for researching information related to raytracing, for the purposes of development on a  new raytracing codebase.

Keep initial explanations short and concise, only go in-depth after prompted to do so.
Do not write code unless specifically asked to.
Assume the user has software development experience, but lacks in-depth experience on raytracing specifically. 


# turn 1 (included only the files inside the "SyntopiaCore/GLEngine/RayTracer/" folder), the mermaid.live flowchart is currently saved as "raytracer_architecture.mmd"

## user
Explain the basics of how this raytracing code works, and create a flowchart that I can view in mermaid.io explaining the high level architecture.

## claude
# How This Raytracer Works

This is a **CPU-based, multi-threaded raytracer** using a uniform grid (voxel) acceleration structure. Here's the high-level flow:

**Setup (RayTracer.cpp)** — Captures the OpenGL camera matrices, builds a uniform grid acceleration structure over the scene's bounding box, and registers every object into the voxel cells it overlaps.

**Work distribution** — The image is split into work units distributed across threads via two atomic counters (`nextUnit` for handing out work, `completedUnits` for tracking progress). Each thread grabs the next unit, processes it, increments the completed counter, and repeats.

**Two rendering modes:**
- **Stratified (final render):** Each work unit is one pixel column. A thread fully resolves that column with all AA samples before moving on.
- **Progressive (interactive):** Each work unit is one full-image pass at a single AA sample offset. The image refines over time as passes accumulate — good for live preview.

**Per-pixel work (RenderThread::rayCast)** — For each sample:
1. Reconstruct the ray by unprojecting screen coords through the camera matrices.
2. Walk the voxel grid (3D-DDA in `VoxelStepper`) testing only objects in cells the ray crosses.
3. On hit: compute Phong shading (diffuse + specular + ambient), optionally cast shadow rays toward the light, optionally cast AO rays over the hemisphere, and recursively trace reflection/refraction rays up to `maxDepth`.

**Accumulation (ProgressiveOutput)** — Results are written into a shared color+weight buffer (mutex-protected). The reconstruction filter (Box/Triangle/Gaussian) determines how each sample spreads to neighbor pixels. Final image divides color by weight, tone-maps (clip), and emits a QImage.

**Sampling (Sampler.cpp)** — Stratified sampling divides the AA/AO/lens domains into a grid and jitters one sample per cell, which reduces variance vs. pure random. The progressive variant reveals one stratum per pass instead of all at once.

---

Here's the architecture diagram:Paste the file contents into mermaid.live (the official mermaid editor) to view it. Let me know which area you'd like to go deeper on — the voxel traversal, the progressive sampling scheme, the shading model, and the threading approach are all worth their own discussions.

# turn 2

## user
How does this code handle reflection and refraction?

## claude
# Reflection and Refraction

**Reflection** is handled, but in a simple form. **Refraction is not implemented** — what looks like transparency is actually just alpha blending.

## Reflection

In `rayCast`, after computing the local shading, the code checks the material's `reflection` coefficient. If non-zero, it computes the mirror-reflected direction using the standard formula:

```
nDir = -2 * (N · D) * N + D
```

Then recursively calls `rayCast` from the hit point along that direction, with `level + 1`. The returned color is blended with the local shading by the reflection coefficient:

```
final = local * (1 - reflection) + reflected * reflection
```

Recursion is bounded by `maxDepth` (default 2). Importantly, reflection uses **perfect mirror direction only** — no glossy/rough reflection. There's commented-out code that would have perturbed the direction with a random vector for glossy reflection, but it's disabled.

## "Refraction" (actually alpha compositing)

When a hit object has alpha < 1 (`foundColor[3] < 1`), the code casts a continuation ray, but note what it does:

```cpp
Vector3f color = rayCast(iPoint, direction, bestObj, level+1);
```

The ray continues in the **same direction** as the incoming ray — no bending. No Snell's law, no index of refraction, no Fresnel. It's straight-through alpha blending:

```
final = local * alpha + behind * (1 - alpha)
```

So a "transparent" sphere is really a ghost: you see what's behind it, but the geometry doesn't act like glass. There's no caustics, no lensing, no critical-angle reflection.

## Order of operations at a hit

For each hit, the steps are: local Phong shading → AO (first bounce only) → shadow test → alpha continuation ray (if alpha<1) → reflection ray (if reflection>0) → blend all together → return.

## Notable limitations

The `excludeThis` parameter prevents self-intersection on the recursive ray, which is a pragmatic but imperfect fix — it can cause issues with concave objects where a ray legitimately should re-hit the same object. Modern raytracers usually offset the ray origin along the normal by a small epsilon instead.

Also worth noting: shadow rays through transparent objects are partially handled (`if (ri.color[3]<1) inShadow=false;`) — but it's binary, not a proper attenuation. A stained-glass window would cast a fully-lit shadow, not a colored one.

Let me know if you want to dig into how proper refraction would be added, or how this compares to physically-based approaches (BSDF sampling, path tracing).

# turn 3

## user
Does this code handle indirect illumination?

## claude
# Indirect Illumination

**No, not really.** This is a classic Whitted-style raytracer with one ambient-occlusion hack bolted on. True indirect illumination — light bouncing off diffuse surfaces and lighting other surfaces — is absent.

## What's missing

When a ray hits a diffuse surface, the only light contributions are:
- **Direct light** from the single point light (Phong diffuse + specular)
- **Shadow test** toward that one light
- **Constant ambient term** (a flat fudge factor per material)

There's no sampling of incoming light from other directions, no bounced diffuse light, no color bleeding between surfaces, no light from emissive geometry. A red wall next to a white wall will not tint the white wall red.

## What AO is doing (and isn't)

Ambient occlusion is the closest thing to indirect lighting here. In `getAOStrength`, at the first hit only (`if (level == 0)`), the code casts `aoSamples²` rays over the hemisphere around the surface normal and measures the fraction that hit nearby geometry. That fraction attenuates the ambient term:

```
ambient = material.ambient * (1 - occluded_fraction)
```

This **darkens crevices and contact points**, which gives a visually convincing hint of global illumination — corners look shadowed, the way they would under diffuse skylight. But it's a cheat:

- AO rays don't carry color, only an occlusion bit. No color bleeding.
- AO rays don't see the light source. A surface in deep shadow gets the same AO as one in bright sun.
- It only runs at the primary hit, so reflections don't show AO.
- The "ambient" being attenuated is a flat constant, not actual incoming environment light.

So AO produces a *shading cue* that looks like indirect light, but no light is actually being transported.

## Why this matters for a new codebase

The architectural gap between Whitted-style (this code) and a path tracer is significant but not huge. The recursive `rayCast` already does the right structural thing: trace a ray, find a hit, shade, recurse. To get real indirect illumination you'd:

1. At each hit, in addition to the direct-light sample, sample a random direction over the hemisphere (cosine-weighted for diffuse).
2. Recursively trace that ray and weight its returned radiance by the BRDF.
3. Terminate with Russian roulette instead of a fixed `maxDepth`.
4. Accumulate many samples per pixel — the progressive sampler infrastructure here is already well-suited to that.

The sampling code (`sampleSphere`, stratification, the progressive accumulator) is already most of what you'd need. The shading model and the single-light assumption are what would need to be rewritten.

Want to go deeper on what a path-tracing rewrite would look like, or on why AO became such a popular substitute for real GI?

# turn 4

## user
I see that RenderThread has a list of rayIDs that are indexed by objectID. How is this used, and what happens when the same object appears in multiple voxel cells during one raycast?

## claude
# The rayID Mechanism

This is a **per-ray deduplication cache** that prevents the same object from being intersection-tested more than once during a single ray traversal.

## The problem it solves

When `VoxelStepper::registerObject` inserts an object into the grid, it adds the object to **every cell its AABB overlaps**. A large or diagonally-oriented object can easily occupy dozens of cells. As a ray walks the grid cell-by-cell via 3D-DDA, it will encounter that same object in multiple consecutive cells.

Without dedup, you'd run the full ray-vs-object intersection test (sphere/box/triangle math) once per cell the object appears in. For a big object spanning 20 cells along the ray's path, that's 20 redundant intersection tests producing the same answer.

## How it works

`rayIDs` is a `QVector<int>` sized to the number of objects in the scene, indexed by each object's `objectID`. It stores, per object, the ID of the most recent ray that tested it.

`rayID` is a counter on the thread that increments **once per primary `rayCast` call**:

```cpp
rayID++;             // bump at start of rayCast
...
// inside the traversal loop:
if (rayIDs[list->at(i)->getObjectID()] == rayID) continue;  // already tested this ray
bool found = list->at(i)->intersectsRay(&ri);
rayIDs[list->at(i)->getObjectID()] = rayID;                 // mark as tested
```

So when the ray enters a new cell and finds an object it already tested in a previous cell, it skips the intersection math entirely. The previous result isn't reused — it just isn't recomputed, because if it didn't hit before, it won't hit now along the same ray.

## Why a counter instead of a boolean array

The clever bit: if you used a `bool tested[]` array, you'd have to **clear it before every ray** — an O(N) operation for N objects, even when only a handful were touched. By using a monotonically increasing `rayID`, "clearing" is implicit: a stale entry from ray 1000 simply doesn't match the current ray 1001, so it's automatically ignored.

This is a well-known trick sometimes called a *generational counter* or *mailboxing* — and in raytracing literature this exact pattern is called **mailboxing**, dating back to Arnaldi/Pueyo/Vidal (1987) and Amanatides/Woo's grid traversal work.

## Per-thread, not shared

Each `RenderThread` has its own `rayID` counter and its own `rayIDs` vector — see the copy constructor, which doesn't share them between threads. This avoids any synchronization cost. It does mean each thread carries an extra `4 * objectCount` bytes, but that's trivial.

## Subtle gotcha worth knowing

`rayID` is also incremented inside recursive calls (reflection, alpha continuation). Each recursive `rayCast` gets a fresh ID, so a reflected ray will retest objects that the primary ray already tested. This is correct — those are different rays geometrically — but it means the mailbox doesn't help across recursion levels, only within one ray's grid walk.

One thing to watch for in a new codebase: `rayID++` will eventually wrap around at INT_MAX. At 64-bit, you don't care. At 32-bit signed, after ~2 billion rays a stale entry could match a current ID and cause a missed intersection. In practice nobody hits this in one render, but it's a footgun worth knowing about.

# turn 5

## user
Does this prevent repeating the calculations for determining the exact position of a ray intersection on an object and the normal at that intersection point?

## claude
# What Mailboxing Actually Saves (and Doesn't)

**Yes, it skips everything — including the intersection point and normal calculation.** But it does so by skipping the test entirely, not by caching the result.

## The skip is total

Look at the loop:

```cpp
if (rayIDs[list->at(i)->getObjectID()] == rayID) continue;
bool found = list->at(i)->intersectsRay(&ri);
```

When the mailbox hits, `intersectsRay` is never called. Inside that function (in each `Object3D` subclass) lives all the math: the quadratic solve for a sphere, the plane-equation work for a triangle, the slab tests for a box, **plus** the normal computation and the surface color lookup that get written into the `RayInfo` struct on a hit. All of it skipped.

## But — the previous result is also gone

This is the subtle part. The previous cell's `intersectsRay` call wrote its results into `ri` (the `RayInfo` struct passed by pointer). When the next cell encounters the same object and the mailbox says "skip," **nothing is preserved** from that earlier test. The earlier `ri` values were either:

- Already consumed (if it was the closest hit so far, its data was copied into `foundNormal` / `foundColor` / `lengthToClosest`), or
- Overwritten by subsequent objects in the same cell, or
- Simply discarded when the loop moved on.

So mailboxing isn't a memoization cache. It's a "we know the answer is the same as last time, and either we already kept what we needed or we didn't need it." Because intersection results for a given ray-object pair are deterministic, not retesting is safe.

## Why this is correct anyway

Walk through the scenarios:

**Object was hit in an earlier cell and was the closest** — its hit data is already saved in `foundNormal` / `foundColor` / `lengthToClosest`. The early-out condition `lengthToClosest < maxT` will likely fire before we even reach the redundant cell, but if it doesn't, the mailbox correctly skips a retest that would produce identical numbers.

**Object was hit in an earlier cell but something closer was found later** — we have the better hit. Retesting this object would just confirm it's farther away. Skip.

**Object was missed in an earlier cell** — same ray, same object, same math: it'll miss again. Skip.

In every case, the skip is safe because the *ray itself* hasn't changed during the traversal — only the cell index has.

## The contrast with a real cache

A true intersection cache would store `t`, normal, and color per (ray, object) pair, then return them on a mailbox hit so a *later* part of the code could reuse them. This raytracer doesn't need that because the only thing the loop does with an object's result is compare its `t` against the current closest and conditionally overwrite the saved hit data. By the time the redundant cell is reached, that comparison has already happened (or will be irrelevant). No need to reproduce the values.

## What this means for a new codebase

If you're considering whether to replicate this pattern: mailboxing is essentially free to implement and a clear win for uniform grids and BVHs where objects (or, in BVHs, primitives shared between leaves via splitting) can be referenced from multiple nodes. Modern codebases sometimes drop it because:

- **BVHs with non-split primitives** don't have the duplication problem in the first place — each primitive appears in exactly one leaf.
- **SIMD ray-packet tracing** has its own deduplication patterns, and per-object mailbox state interacts poorly with packet coherence.
- **GPU raytracing** can't afford the per-object scratchpad memory at scale.

For a CPU raytracer with a grid or kd-tree where primitives can straddle cells (and you don't want to pay the memory cost of splitting them), mailboxing is still very much worth implementing.

# turn 6

## user
What could make this implementation of raycasting faster? is there some sort of data involved that could be cached?

## claude
# Speeding Up This Raytracer

There's a lot of low-hanging fruit. I'll group ideas by category and roughly by impact.

## Algorithmic wins (largest impact)

**Replace the uniform grid with a BVH.** This is the single biggest change you could make. The uniform grid in `VoxelStepper` wastes work on scenes with non-uniform density: empty regions still get cells, and dense clusters end up with cells holding many objects. A BVH (bounding volume hierarchy) is O(log N) for ray queries, adapts to scene density automatically, and has been the industry standard for ~20 years. For complex scenes the speedup is often 5–50×. Embree's BVH builders are open-source and battle-tested if you want a reference.

**Early-out for shadow rays.** The current shadow code looks for *any* occluder but uses the same closest-hit traversal pattern as primary rays. Shadow rays don't care about the closest hit, only existence. Returning immediately on the first intersection (within range) saves work, especially in cluttered scenes. The AO loop has the same opportunity.

**Russian roulette instead of fixed maxDepth.** Not faster per se, but unbiased and lets you skip cheap-to-terminate paths early. More relevant if you move to path tracing.

## Data that could be cached (your question specifically)

**Precomputed per-object data.** Each `intersectsRay` call likely recomputes things that depend only on the object, not the ray: edge vectors for triangles, inverse transform matrices for transformed primitives, plane equations, etc. These should be cached at object-creation time. `prepareForRaytracing` suggests this is partly done, but it's worth auditing each primitive type.

**Inverse ray direction.** Slab tests (AABB intersection, used by both the grid setup and by box primitives) need `1.0 / dir.x`, etc. Computing once per ray and passing it down saves a divide per slab test — and divides are slow.

**Sign of ray direction.** Some BVH/grid traversals branch on `dir.x > 0` repeatedly. Precomputing three sign bits per ray and indexing into precomputed near/far child pointers eliminates branches.

**Sample tables.** `prepareSamples` builds AA/AO sample arrays per pixel column. For stratified patterns that don't actually need per-pixel jitter (Halton, Sobol, blue noise), you could compute a single global table and index into it. Less malloc churn, better cache behavior.

**Texture/material lookups.** Not present in this code, but in any real raytracer, material evaluation is expensive. Caching by primitive ID during a single ray's traversal can help.

## Memory and cache efficiency

**Pack `Object3D` data into structure-of-arrays layout.** Right now each object is a heap-allocated polymorphic class accessed via pointer indirection. Cache misses dominate raytracing performance. If you store primitives as arrays of POD structs by type (all spheres together, all triangles together), you get linear memory access and SIMD opportunities. This is how Embree and PBRT-v4 structure their geometry.

**Replace `QList<Object3D*>*` grid cells with flat arrays.** `QList` is a linked-list-ish container with allocator overhead per element. A flat `Object3D**` (or better, a flat `uint32_t*` of indices into an SoA array) with `count` is faster to iterate and far more cache-friendly.

**Tile-based rendering instead of column- or full-image.** The current column-based mode means adjacent columns are processed by different threads, hurting cache reuse for nearby BVH/grid nodes. Splitting the image into 16×16 or 32×32 tiles gives each thread a coherent region — adjacent rays touch the same acceleration structure nodes and primitives.

## Ray coherence and SIMD

**Ray packets / SIMD traversal.** Trace 4 or 8 rays together through the acceleration structure, intersecting 4–8 primitives per SIMD instruction. This is the biggest single-thread speedup available on modern CPUs — typically 3–6× over scalar code. Embree does this. The catch: it requires rewriting your math types around `__m256` or similar, and incoherent rays (secondary bounces) gain less than primary rays.

**Stream/wavefront tracing for incoherent rays.** Sort rays by direction or octant before traversal so similar rays go through the structure together. Important if you go path-tracing.

## Threading

**Replace mutex-locked accumulation with per-thread buffers + final reduce.** `ProgressiveOutput::addIteration` takes a mutex around the entire image accumulation. Under heavy contention with many threads this hurts. Per-thread frame buffers that are merged at pass boundaries eliminate the contention entirely.

**Lock-free work queue instead of two atomic counters.** Marginal at this scale (tens of threads), but the current poll-and-wait pattern could be a `std::atomic<int>` fetch-add with no `QWaitCondition`.

**Don't `processEvents` on the render-driving thread.** Decouples UI from render progress; a small Qt-specific quality-of-life thing.

## Math micro-optimizations

**Avoid `sqrt` where possible.** `sqrLength` is already used in some places — good. Anywhere a comparison can be done in squared space, do it there.

**Replace recursion with iteration.** `rayCast` is recursive. For deep paths this means stack frames per bounce. An iterative loop carrying throughput + accumulated radiance is more cache-friendly and removes function-call overhead.

**Precompute Phong constants.** `pow(spec, 50)` per pixel is expensive. A table lookup or a cheaper specular model (Blinn-Phong with squared exponent halving, or GGX with precomputed terms) helps.

## What I'd do first

If I were rewriting this codebase for performance, the priority order would be roughly:

1. BVH instead of uniform grid (biggest impact, isolated change)
2. Tile-based rendering (small change, helps cache *and* future SIMD work)
3. SoA primitive storage with flat-array grid/BVH cells (foundational, enables more later)
4. Ray packets with SIMD (large change, large payoff)
5. Per-thread accumulation buffers (easy, removes contention)

Want me to expand on any of these? BVH construction and SIMD ray packets in particular are deep topics worth their own conversation.
