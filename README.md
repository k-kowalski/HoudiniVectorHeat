# Houdini Vector Heat

Houdini Vector Heat is a small Houdini HDK SOP that transports sparse point
vectors across a triangulated surface mesh with geometry-central's vector heat
method.

The method is based on Sharp, Soliman, and Crane's
[The Vector Heat Method](https://dl.acm.org/doi/10.1145/3243651).

[geometry-central Vector Heat Method](https://geometry-central.net/surface/algorithms/vector_heat_method/)


![Houdini Vector Heat preview](assets/hvh.png)

## Algorithm Overview

- Copy the first input geometry to the SOP output.
- Read a point vector attribute such as `V`.
- Treat exact `{0, 0, 0}` vectors as unseeded points.
- Project seeded world-space vectors into each vertex tangent basis.
- Build a geometry-central manifold surface mesh from Houdini point positions
  and triangle indices.
- Transport the seeded tangent vectors across the surface with the vector heat
  method.
- Convert transported tangent vectors back to world space.
- Write to a point vector attribute such as `result`.

## Constraints

- one input mesh
- polygon triangles only
- manifold surface meshes only
- point vector source attribute
- point vector output attribute

## Parameters

- **Source Vector Attribute**: input point vector attribute, default `V`
- **Output Vector Attribute**: output point vector attribute, default `result`

## Build

Requirements:

- Houdini with HDK installed
- CMake
- Visual Studio on Windows
- a geometry-central checkout

This repository can use geometry-central either as a submodule at
`HoudiniVectorHeat/geometry-central` or as a sibling folder at
`../geometry-central`. You can also pass it explicitly with
`-DGEOMETRY_CENTRAL_DIR=/path/to/geometry-central`.

Windows example:

```bat
set HFS=C:\SideFX\Houdini
cmake -S . -B build -G "Visual Studio 17 2022" -T v142
cmake --build build --config RelWithDebInfo
```

`houdini_configure_target()` places the compiled DSO in Houdini's user DSO
directory.

Restart Houdini after building, then create the SOP named
**Vector Heat Transport**.

For a local verification build that does not overwrite Houdini's user DSO
directory, pass `-DHVH_DSO_OUTPUT_DIR=build/local_dso` during configure.

## Houdini Usage

1. Feed in a triangulated manifold mesh.
2. Create a point vector attribute named `V` on the points where the field is
   known. Leave other points at zero.
3. Append **Vector Heat Transport**.
4. Visualize the output point vector attribute `result`.

## Example Files

hvh.hip contains the example Houdini setup.

Make sure to build the SOP before opening it.

## Credits

Developed by Krzysztof Kowalski.

Shared under MIT license.
