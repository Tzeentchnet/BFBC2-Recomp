# File formats

Last verified: 2026-10-31

This document records the current Frostbite 1.5 file-format findings for the
Xbox 360 release of Battlefield: Bad Company 2 and relates them to public PC
tooling. Its main purpose is to guide a future standalone format library and
Blender importer.

Related documents:

- [Architecture](./Architecture.md)
- [Networking](./Networking.md)
- [Rendering](./Rendering.md)

## Evidence labels

Statements in this document use the following confidence levels:

- **Verified locally**: observed directly in the supported Xbox 360 extraction.
- **Verified in public tooling**: implemented or documented by the referenced
  PC tools.
- **Candidate**: strongly suggested by matching layouts, but still needs
  broader corpus tests.
- **Unknown**: insufficient evidence; preserve bytes and avoid assumptions.

## Compatibility objective

The importer should share as much structure as possible with the PC version:

1. Use one `FbRB` archive reader and DBX object model.
2. Normalize platform differences through explicit endian and payload codecs.
3. Expose one platform-neutral scene and asset representation to Blender.
4. Keep Xbox-specific texture tiling, shader payloads, and other GPU details
   behind decoder interfaces.

This lets public PC projects remain useful without incorrectly assuming that a
PC GPU payload can be consumed unchanged on Xbox 360 data.

## Extracted Xbox 360 corpus

The supported disc extraction contains 693 files:

| Outer file type | Count | Purpose |
| --- | ---: | --- |
| `.fbrb` | 630 | Frostbite resource bundle archive |
| `.res` | 28 | Loose resource payloads, mostly movies plus one heightmap |
| `.hpd` | 25 | AI path data |
| `.xex` | 3 | Default, Splash, and Game executables |
| `.manifest` | 1 | Xbox system update manifest |
| `.mft` | 1 | Game package/bundle mapping |
| `.zz` | 1 | Compressed/configuration container |
| Extensionless | 4 | Package/update metadata |

The 630 Xbox archives contain 384,241 metadata entries:

- 251,251 entries have a nonzero not-deleted flag.
- 132,990 entries are tombstones/deleted records.
- All 630 metadata headers report version `2`.
- 619 payload sections are gzip-compressed.
- 11 payload sections are stored uncompressed.
- Every archive parsed with the format described below.

Embedded original extensions, including tombstones:

| Extension | Entries |
| --- | ---: |
| `.res` | 251,136 |
| `.dbx` | 133,079 |
| `.bin` | 25 |
| `.dbmanifest` | 1 |

## FbRB archives

Status: **Verified locally** and **verified in public PC tooling**.

Xbox archives use the same outer `FbRB` version 2 envelope documented by
Powback's PC extractor.

### Archive header

All integer fields in the archive metadata are big-endian.

| Offset | Size | Field |
| ---: | ---: | --- |
| `0x00` | 4 | ASCII magic `FbRB` |
| `0x04` | 4 | Compressed metadata size |
| `0x08` | variable | Gzip-compressed metadata |
| after metadata | variable | Payload, optionally gzip-compressed |

### Decompressed metadata

| Field | Size | Meaning |
| --- | ---: | --- |
| Version | 4 | `2` in every inspected Xbox archive |
| String-table size | 4 | Byte length of the string table |
| String table | variable | NUL-terminated paths and resource type names |
| File count | 4 | Number of 24-byte entries |
| File entries | `count * 24` | Six big-endian `u32` values per entry |
| Payload-compressed flag | 1 | `1` for gzip, `0` for stored |
| Uncompressed payload size | 4 | Expected payload size after decompression |

Each 24-byte file entry contains:

1. Path offset relative to the string table.
2. Not-deleted flag (`0x00000000` or normally `0x00010000`).
3. Offset into the uncompressed payload.
4. Payload size.
5. Alternate payload size.
6. Resource-type offset relative to the string table.

The alternate size normally matches the payload size. Tools must preserve it
because public tooling reports at least one exception.

### Extraction names

Original archive entries generally use `.res`, `.dbx`, `.bin`, or
`.dbmanifest`. The `.res` extension alone does not identify the resource
schema. The metadata's resource-type string does.

A lossless extractor should therefore map:

```text
Objects/.../Model_Mesh_lod0_data.res + type MeshData
    -> Objects/.../Model_Mesh_lod0_data.meshdata
```

Deleted entries and `<non-resource>` entries also need explicit representation
so repacking does not lose metadata.

### Reader requirements

- Index archives without decompressing every payload.
- Decompress payloads lazily.
- Validate every path/type offset against the string table.
- Validate `payload_offset + payload_size`.
- Preserve duplicate paths and tombstones.
- Do not trust the alternate size as an allocation bound.
- Support archives larger than 2 GiB in APIs even though the inspected largest
  archive is about 656 MB.

## DBX object graphs

Status: **Verified in public PC tooling**; the Xbox corpus contains 133,079 DBX
entries in the same archive namespace.

DBX stores Frostbite partitions, instances, fields, arrays, references, and
complex values. It is the primary scene/object graph above raw resource
payloads.

### Container

Powback's converter recognizes:

| Field | Encoding |
| --- | --- |
| Magic | 8 bytes, ASCII `{binary}` |
| Header | Four big-endian `u32` values |
| String offsets | `string_count` big-endian `u32` values |
| Strings | NUL-terminated |
| Payload | Token stream using LEB128 string indices |

The four header values are interpreted as total/payload offset information, a
zero field, a relative string/payload offset, and the number of strings.

### Token stream

The public converter treats the high nibble of the token descriptor as a value
kind and the low nibble as an attribute count:

| Kind | Public-tool interpretation |
| --- | --- |
| `0xA` | Container with nested elements |
| `0x2` | String/reference/empty value |
| `0x7` | Numeric array |
| `0x6` | Boolean or small byte value |
| Prefix `0` | End current container |

Element names, attribute names, and string values are references into the
string table. Numeric arrays store a count, element width, and big-endian
values. Observed widths include 2, 4, and 8 bytes.

### Importer object model

The first Blender-oriented object model should preserve:

- Partition GUID.
- Primary instance and export mode.
- Instance type, GUID, and ID.
- Fields with either scalar text or a GUID/path reference.
- Nested complex values.
- Arrays of items or complexes.
- Raw token/value bytes for unrecognized cases.

Do not flatten GUID references during parsing. Scene assembly needs to resolve
chains such as:

```text
Entity.ReferenceObjectData
  -> blueprint/object reference
  -> static model entity
  -> mesh asset partition
  -> MeshData resource
  -> material/shader-set references
  -> texture resources
```

## Resource inventory

Selected Xbox resource-type counts, including only the exact type named by the
archive metadata:

| Resource type | Entries | Blender/runtime relevance |
| --- | ---: | --- |
| `MeshData` | 5,720 | Vertex/index payloads |
| `RigidMeshSet` | 2,013 | Mesh asset metadata |
| `SkinnedMeshSet` | 601 | Skinned mesh metadata |
| `CompositeMeshSet` | 526 | Multi-part/destructible models |
| `TreeMeshSet` | 123 | Vegetation models |
| `XenonTexture` | 4,671 | Xbox texture payloads |
| `TerrainHeightfield` | 321 | Terrain elevation tiles |
| `Terrain` | 33 | Terrain metadata |
| `VisualTerrain` | 33 | Terrain render data |
| `TerrainMaterialMap` | 33 | Terrain material assignment |
| `WaterMesh` | 33 | Water geometry |
| `VisualWater` | 33 | Water render data |
| `HavokPhysicsData` | 1,971 | Collision/physics data |
| `OccluderMesh` | 539 | Visibility geometry |
| `SootMesh` | 80 | Destruction/scorch geometry |
| `IrradianceVolume` | 53 | Baked lighting |
| `WeatherSystem` | 29 | Weather configuration |
| `XenonPixelShader` | 87 | Xbox shader microcode |
| `XenonVertexShader` | 12 | Xbox shader microcode |
| `Wave` | 117,730 | Audio data |
| `BinkMemory` | 48 | Video data |

The type list is not a schema. Every decoder should key off both resource type
and platform profile.

## MeshData

Status: **Shared layout verified on a representative Xbox resource; endian
difference verified**.

Powback's PC Blender importer reads the following logical structure:

### Mesh header

| Field | Type |
| --- | --- |
| Mesh type | `u32` |
| Unknown | `u16` |
| Subset count | `u8` |

### Per-subset header

| Field | Type |
| --- | --- |
| Name | NUL-terminated string |
| Primitive count | `u32` |
| Vertex count | `u32` |
| Index offset | `u32` |
| Vertex offset | `u32` |
| Vertex stride | `u8` |
| Primitive type | `u8` |
| Bones per vertex | `u8` |
| Bone count | `u8` |
| Secondary/unknown count | `u16` |
| Bone IDs | `bone_count * u16` |

The public importer then expects:

- One extra byte per subset, with a known unresolved optionality issue.
- A 28-byte unknown block.
- Vertex data.
- A 16-bit index-data region.

The PC importer assumes little-endian integers and reads positions as either
half floats or 32-bit floats. It assumes triangle-list indices and lets the
user or caller select UV and bone-weight offsets.

### Xbox validation sample

`AmmoBox_Mesh_lod0_data` begins with:

```text
00 00 00 01 00 00 02
```

Big-endian interpretation gives:

```text
mesh_type = 1
unknown = 0
subset_count = 2
```

The first subset decodes plausibly only as big-endian:

```text
primitive_count = 3130
vertex_count = 3380
index_offset = 0
vertex_offset = 0
vertex_stride = 32
primitive_type = 3
bones_per_vertex = 1
bone_count = 1
secondary_count = 1
```

This is strong evidence that the PC and Xbox logical structures match while
multi-byte Xbox fields are byte-swapped. It is not yet proof that every vertex
declaration, packed attribute, or mesh type is identical.

### Blender decoder strategy

- Parse the shared header using a platform endian policy.
- Derive vertex and index region bounds before reading attributes.
- Treat vertex declarations as data-driven records, not hard-coded UV
  offsets.
- Decode half and float positions only after validating bounds and scale.
- Preserve subset names and material slots.
- Convert coordinate systems in a dedicated scene layer.
- Retain original indices and packed attributes in custom data for debugging.
- Add skinned meshes only after bone-index and weight encodings are verified.

Powback's historical importer uses transforms such as `(x, -z, y)` in one
path, while its Unity loader contains different conversion workarounds.
Coordinate conversion must therefore be calibrated against known in-game
objects rather than copied blindly.

## Textures

Status: **PC header verified in public tooling; Xbox header ordering is a
candidate and big-endian encoding is verified**.

Powback's PC `.itexture` loader reads eight little-endian `u32` values:

```text
unknown_1
unknown_2
format
unknown_4
width
height
unknown_5
mip_count
```

It then reads `mip_count` 32-bit mip sizes, skips to byte offset 92, and treats
the remaining bytes as texture data.

The historical format mapping in that loader includes:

- `0` and `18`: DXT1/BC1.
- `1`: treated as DXT1, with a note that it should be DXT3/BC2.
- `2`, `19`, and `20`: DXT5/BC3.
- `9` and `10`: RGBA32.

This mapping is useful evidence, not a complete specification.

A representative Xbox `XenonTexture` begins with eight plausible big-endian
words:

```text
[3, 0, 10, 0, 256, 256, 0, 1]
```

The field order therefore appears related, but Xbox texture payloads also need:

- Xenon texture tiling/untile logic.
- Endian and channel-order conversion.
- Format verification beyond the PC tool's partial mapping.
- Cube, volume, array, and mip-layout validation.

The PC and Xbox texture codecs should share metadata and output APIs, not raw
payload assumptions.

## Terrain

Status: **Archive/object references verified; binary resource schemas are
incomplete**.

Relevant types include:

- `TerrainHeightfield`.
- `Terrain`.
- `VisualTerrain`.
- `TerrainMaterialMap`.
- `WaterMesh`.
- `VisualWater`.

Powback's editor resolves `TerrainEntityData` and
`TerrainHeightfieldData` through DBX and builds Unity terrain from the extracted
resources. FBOneTools also advertises heightfield preview and experimental
console-to-PC conversion for terrain and water resources.

Recommended Blender order:

1. Parse terrain DBX metadata and extents.
2. Decode heightfield tiles to a neutral 16-bit height grid.
3. Validate tile orientation and scale against DBX bounds.
4. Build one mesh or Blender terrain tile per source tile.
5. Decode material maps and layer assignments.
6. Add water and vegetation after base terrain alignment is stable.

Do not infer terrain byte order from the first word alone. A representative
Xbox heightfield has a plausible big-endian floating-point header, but the full
schema still needs differential tests against PC output.

## Materials and shaders

DBX mesh partitions contain `Render.MeshShaderSetAsset` instances and
`SurfaceShaders` arrays. Public tooling follows those references into shader
databases and texture paths.

For a Blender importer:

- Resolve material and texture identity through DBX first.
- Map known semantic texture slots to Principled BSDF inputs.
- Preserve unknown shader parameters as custom properties.
- Do not attempt to execute or translate Xenon shader microcode.
- Use shader databases as material metadata, not as the first rendering
  implementation target.

Xbox `XenonVertexShader` and `XenonPixelShader` payloads are platform-specific.
PC DX9/DX10/DX11 shader records can still help identify parameter names and
material groupings, but they are not binary-compatible shaders.

## Package manifest and loose files

`package.mft` is readable text containing `BundleSource` and `BundleTarget`
records. Its supported revision contains 330 logical sources and 429 physical
targets.

A source with one target is a file alias. A source with multiple targets is a
logical composite, not a choice between equivalent files. For example:

```text
BundleSource game:levels/sp_01/level-00.fbrb
BundleTarget game:levels/sp_01/level-00.fbrb
BundleTarget game:levels/sp_common/level-00.fbrb
```

The final archive is formed by taking the last target as the common base, then
applying earlier targets in reverse order. Active entries add or replace paths;
zero-flag entries are tombstones that remove inherited paths. The SP_01 level
delta has 6,099 paths that overlap active `sp_common` entries with tombstones.
Opening the delta by itself therefore omits required resources such as
`Weather/Default/States/NoLighting.dbx`.

The runtime materializes the selected level's composites in its cache. It
builds merged metadata while retaining each target's original gzip payload as
a concatenated gzip member, so no resource payload needs to be decoded or
re-encoded. `--package_overlay_level` selects the logical level directory and
defaults to `levels/sp_01`.

A tooling VFS or Blender extractor must apply the same alias, replacement, and
tombstone rules rather than assuming every logical path has one physical
archive.

Loose `.res` files have no surrounding archive entry to supply a resource type.
Type must come from a DBX reference, path convention, or validated magic.

`.hpd` files are AI navigation/path data. They should remain opaque until
terrain and static scene import are stable.

## Proposed tooling architecture

Keep the core format code independent of Blender:

```text
bfbc2_formats
  archive/
    fbrb_index
    fbrb_payload
    package_manifest
  dbx/
    token_reader
    partition_model
    reference_resolver
  resources/
    meshdata
    texture
    terrain
    material
  platform/
    pc
    xenon
  scene/
    neutral_scene
    diagnostics

bfbc2_blender
  import_operator
  mesh_adapter
  material_adapter
  terrain_adapter
  scene_collection_adapter
```

The neutral layer should expose typed arrays and references, not Blender
objects. This enables unit tests, command-line conversion, runtime reuse, and
future exporters.

## Blender importer milestones

### Phase 0: archive browser

- Open one or more FbRB archives.
- Apply package mappings.
- List paths, resource types, sizes, and tombstones.
- Extract selected entries without loading whole archives into memory.

### Phase 1: DBX explorer

- Decode partitions and instances.
- Navigate GUID/path references.
- Export diagnostic JSON without changing numeric representations.

### Phase 2: static meshes

- Import rigid `MeshData`.
- Create subsets/material slots.
- Support half and float positions.
- Validate normals, UVs, winding, and bounds.

### Phase 3: textures and materials

- Decode PC `.itexture`.
- Decode/untile Xbox `.xenontexture`.
- Resolve shader-set texture references.
- Build approximate Blender materials.

### Phase 4: level assembly

- Resolve map partitions.
- Place static objects using DBX transforms.
- Preserve source GUIDs as custom properties.
- Organize collections by Frostbite type and source partition.

### Phase 5: terrain and water

- Heightfield tiles.
- Material maps.
- Water meshes and planes.
- Vegetation placement.

### Phase 6: advanced assets

- Skinned/composite meshes.
- Skeletons and Granny animation resources.
- Destruction parts.
- Collision visualization.
- Irradiance/weather metadata.

Writing archives or game-ready maps should remain out of scope until the
reader is corpus-tested and round-trip metadata preservation is proven.

## Validation strategy

- Use metadata-only fixtures created by the tests, not copied game assets.
- Let users point tests at their legally obtained local extraction.
- Hash local samples and record paths/sizes, but do not commit payloads.
- Test bounds failures and malformed gzip/string/entry data.
- Compare PC and Xbox decoded neutral objects rather than raw bytes.
- Render known meshes in Blender and compare against emulated in-game captures.
- Track unsupported resource types explicitly.
- Keep endian policy visible in every binary reader.

## Public-tool interoperability

### Powback map editor

Inspected revision:
`9dd166eecd937392c43a1f9ef88e959438129ab7` (2020-09-28).

Useful concepts:

- FbRB archive structure and lossless type-to-extension mapping.
- DBX token and object hierarchy.
- MeshData subset layout.
- Historical Blender mesh importer.
- Unity scene traversal and GUID resolution.
- PC texture and shader-database observations.

Limitations:

- Python 2.7 and an old Blender API.
- Several hard-coded UV/float/winding workarounds.
- Incomplete format detection.
- No license file was present in the inspected revision. Treat the source as
  research/reference material unless reuse permission or licensing is
  clarified.

### FBOneTools

FBOneTools is a GPLv3 Frostbite 1 tool suite that advertises FbRB and DBX
editing, PC texture/heightfield preview, partial Xenon texture preview, and
experimental console-to-PC conversion for selected terrain/water resources.
Its platform-porting model supports the same shared-structure/separate-codec
approach proposed here.

## Legal and repository rules

- Users must provide their own legally obtained game files.
- Do not commit extracted archives, decoded resources, generated guest code, or
  converted game assets.
- Do not copy third-party source without compatible licensing.
- Prefer independently written parsers backed by observable format behavior.
- Export only user-authored or user-owned content.

## References

- [Powback/Bad-Company-2-Map-Editor](https://github.com/Powback/Bad-Company-2-Map-Editor)
- [Powback archive.py at the inspected revision](https://github.com/Powback/Bad-Company-2-Map-Editor/blob/9dd166eecd937392c43a1f9ef88e959438129ab7/Extractor/Python%20Extractor/archive.py)
- [Powback DBX converter](https://github.com/Powback/Bad-Company-2-Map-Editor/blob/9dd166eecd937392c43a1f9ef88e959438129ab7/Extractor/Python%20Extractor/dbx.py)
- [Powback Blender MeshData importer](https://github.com/Powback/Bad-Company-2-Map-Editor/tree/9dd166eecd937392c43a1f9ef88e959438129ab7/Extractor/Blender%20plugin/meshdata)
- [AnirohDev/FBOneTools](https://github.com/AnirohDev/FBOneTools)
