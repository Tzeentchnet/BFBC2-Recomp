# File formats

Last verified: 2026-12-29

This document describes the file formats of the Xbox 360 release of
Battlefield: Bad Company 2, as far as this project needs them: for the runtime,
the native renderer, and the offline tools. For importing assets into Blender,
use [BC2_Blender](https://github.com/Tzeentchnet/BC2_Blender).

Unless stated otherwise, a statement was checked on every resource of its type
on the disc, and numbers are big-endian.

Related documents:

- [Architecture](./Architecture.md)
- [Networking](./Networking.md)
- [Rendering](./Rendering.md)

## Evidence labels

- **Verified locally**: checked on the supported Xbox 360 extraction.
- **Reported**: described by one of the [sources](#sources), usually for the PC
  version, and not checked on Xbox files.
- **Unknown**: insufficient evidence. Preserve the bytes and do not guess.

## Sources

| Source | Covers | License |
| --- | --- | --- |
| [bfbc2-tool-suite](https://github.com/mathewsbinny/bfbc2-tool-suite/tree/1dbf2fc7e0a6fc7a345bdb6a106fda2a00bff8aa/spec) at `1dbf2fc` | A specification with numbered rules such as `DBX-HDR-1`, for almost every file type. Each rule names the platforms it covers and how well it is proven. Its engine chapters describe the PC executable | MIT |
| [BC2_Blender](https://github.com/Tzeentchnet/BC2_Blender/tree/9f56766c4c015013c20fc73f8a5638e1d915e25e/docs) 0.10.0 at `9f56766` | Meshes, textures, terrain, weather, shaders, and animation of the PC version and Battlefield 1943, and part of the Xbox 360 version | GPL-3.0-or-later |
| [Powback's map editor](https://github.com/Powback/Bad-Company-2-Map-Editor/tree/9dd166eecd937392c43a1f9ef88e959438129ab7) at `9dd166e` | Early PC work on FbRB, DBX, and MeshData | None stated |
| [FBOneTools](https://github.com/AnirohDev/FBOneTools) | FbRB and DBX editing, and some console conversion | GPL-3.0 |

Rule names in this document refer to the tool suite. Facts may be taken from all
of these, but code only from the MIT-licensed tool suite, with its
[notice](../THIRD_PARTY_NOTICES.txt).

Both main sources were compared with the Xbox files on 2026-12-29. Where they
disagreed with each other, the text below follows the files.

## Extracted Xbox 360 corpus

The supported disc extraction contains 693 files:

| Outer file type | Count | Purpose |
| --- | ---: | --- |
| `.fbrb` | 630 | Frostbite resource bundle archive |
| `.res` | 28 | 27 movies and one height map; see [loose files](#loose-files) |
| `.hpd` | 25 | AI navigation data |
| `.xex` | 3 | Default, Splash, and Game executables |
| `.manifest` | 1 | Xbox system update manifest |
| `.mft` | 1 | Game package/bundle mapping |
| `.zz` | 1 | ZIP archive with the game's configuration |
| Extensionless | 4 | Bundle list, and signed Xbox packages |

The 630 archives contain 384,241 entries. 251,251 are active and 132,990 are
tombstones. 619 payload sections are gzip-compressed and 11 are stored.

Active entries by original extension:

| Extension | Entries |
| --- | ---: |
| `.res` | 181,538 |
| `.dbx` | 69,687 |
| `.bin` | 25 |
| `.dbmanifest` | 1 |

A path has the same content in every archive that holds it, apart from the
[`RES` header](#res-header), and always the same type. A path is therefore a
safe cache key across archives. Streamed sounds were not compared.

## FbRB archives

Status: **Verified locally**, all 630 archives.

### Archive header

| Offset | Size | Field |
| ---: | ---: | --- |
| `0x00` | 4 | ASCII magic `FbRB` |
| `0x04` | 4 | Stored size of the metadata |
| `0x08` | variable | Gzip-compressed metadata, optionally zero-padded |
| after metadata | variable | Payload, optionally gzip-compressed |

Two archives, `ondemand_awards-00.fbrb` and `ondemand_sounds-00.fbrb`, pad the
metadata so that the payload starts at a multiple of 4,096 bytes.

### Decompressed metadata

| Field | Size | Meaning |
| --- | ---: | --- |
| Version | 4 | Always `2` |
| String-table size | 4 | Byte length of the string table |
| String table | variable | NUL-terminated ASCII paths and resource type names |
| File count | 4 | Number of 24-byte entries |
| File entries | `count * 24` | Six `u32` values per entry |
| Payload-compressed flag | 1 | `1` for gzip, `0` for stored |
| Payload size | 4 | Offset of the last active entry plus its unwrapped size |

Each 24-byte file entry contains:

1. Path offset relative to the string table.
2. Active flag: `0x00010000`, or `0` for a tombstone.
3. Offset into the uncompressed payload.
4. Size in the payload.
5. Unwrapped size: the size without the [`RES` header](#res-header).
6. Resource-type offset relative to the string table.

A tombstone has the type `*deleted*` and both sizes 0.

Sizes 4 and 5 differ only in the 1,130 entries that start with a `RES` header,
and then by 64. Earlier versions of this document called the payload size of two
archives a retail error of 64 bytes. It is not an error: their last entry has a
`RES` header, and the payload size counts the unwrapped size.

Active ranges ascend and never overlap. They are contiguous except in three
stored archives, which fill the gaps with `0xBF`: `ondemand_awards`,
`ondemand_sounds`, and `build_overlay`. Entries have no checksum of their own.

### `RES` header

Some resources start with a 64-byte header that names their type: 888 award
textures in `ondemand_awards`, 205 sounds in `ondemand_sounds`, 37 font textures
in `build_overlay`, and the loose movies. Skip it before decoding.

| Offset | Size | Meaning |
| ---: | ---: | --- |
| 0 | 3 | ASCII `RES` |
| 3 | 1 | `2` |
| 4 | 52 | Resource type, zero-padded |
| 56 | 4 | Size without this header, **little-endian**; 0 in loose movies |
| 60 | 4 | The same size again, **little-endian** |

### Extraction names

The `.res` extension does not identify the schema. The type name in the metadata
does. A lossless extractor should therefore map:

```text
Objects/.../Model_Mesh_lod0_data.res + type MeshData
    -> Objects/.../Model_Mesh_lod0_data.meshdata
```

The type `<non-resource>` is common. It marks every DBX file, 34,994 streamed
sounds, the text tables, and the database manifest.

### Reader requirements

- Index archives without decompressing every payload, and decompress lazily.
- Validate every path and type offset against the string table.
- Validate `payload_offset + payload_size`. Allow for the last entry's `RES`
  header, which the payload size leaves out.
- Preserve tombstones. No archive lists a path twice, but handle it anyway.
- Do not trust the unwrapped size as an allocation bound.
- Support archives larger than 2 GiB in APIs, even though the largest is about
  656 MB.

Metadata decompression accepts zero bytes after the complete gzip member.
Payload decompression is otherwise strict about CRC, stream termination, and
expected output size. The project's own
[package overlays](#package-manifest-and-loose-files) concatenate complete gzip
members from several files, so the payload reader supports that too.

## DBX object graphs

Status: **Verified locally**. The grammar below reads all 40,162 different DBX
files to their last byte.

DBX stores Frostbite partitions: instances, fields, arrays, and references. It is
the scene and object graph above the resource payloads.

### Container

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 8 | ASCII `{binary}` |
| 8 | 4 | Body offset: 24 plus the size of the string area |
| 12 | 4 | Always 0 |
| 16 | 4 | Size of the string area: offset table plus strings |
| 20 | 4 | String count |
| 24 | `count * 4` | String offsets, relative to the end of this table |
| after table | variable | NUL-terminated UTF-8 strings |
| body offset | variable | One `partition` element, up to the end of the file |

String 0 is empty. A string may be stored twice, so compare text, not indices.

### Elements

```text
element   = tag:varint head:u8 attribute* value
head      = kind (high 4 bits), attribute count (low 4 bits)
attribute = name:varint value:varint
varint    = unsigned LEB128
```

Tags, attribute names, and attribute values are string indices. A tag of 0 in
place of an element closes the open container.

| Kind | Value | Used for |
| --- | --- | --- |
| `0xA` | One byte, always 0, then child elements up to a tag of 0 | Partitions, instances, structures, arrays with items |
| `0x2` | String index | Text, enum names, references, empty arrays |
| `0x7` | Count (varint), width (varint), then the values | Numbers of 2, 4, or 8 bytes |
| `0x6` | A byte that is always 1, then the value byte | Booleans, and a few small numbers |

| Tag | Attributes | Notes |
| --- | --- | --- |
| `partition` | `guid`, `primaryInstance`, `exportMode` | `exportMode` is always `All` |
| `instance` | `guid`, `type`; the primary instance also `id` | `type` is `Namespace.Class` |
| `field` | `name`, sometimes `ref` | |
| `complex` | `name`, except inside arrays | A structure, or a vector or matrix as numbers |
| `array` | `name` | Items, numbers, or an empty string for an empty array |
| `item` | `ref`, except for strings | |

- **References** are `ref` attributes. The value is `null`, the GUID of an
  instance in the same file, or `<lower-case path without .dbx>/<guid>`. Compare
  GUIDs without case, because `guid` attributes are upper case.
- **Four-byte numbers** can be integers or floats, and the file does not say
  which. The class table in `Game.xex` has the member types; see
  [Architecture](./Architecture.md#engine-and-middleware).
- **Transforms** are 16 floats: right, up, forward, and position rows. The fourth
  word of each row is padding and can hold `0xCDCDCDCD`. Do not read it as a
  number.

Keep unresolved references while parsing. Scene assembly follows chains such as:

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

Active entries, and how many different contents they have. A type name is not a
schema: decoders should key off both type and platform.

| Resource type | Entries | Different | Content |
| --- | ---: | ---: | --- |
| `MeshData` | 5,720 | 3,060 | Vertices and indices of one level of detail |
| `RigidMeshSet` | 2,013 | 1,295 | Mesh asset metadata |
| `SkinnedMeshSet` | 601 | 246 | The same, for skinned meshes |
| `CompositeMeshSet` | 526 | 275 | The same, for multi-part, destructible models |
| `TreeMeshSet` | 123 | 57 | The same, for vegetation |
| `XenonTexture` | 4,671 | 2,971 | Textures |
| `Dx9ShaderDatabase` | 35 | 35 | Materials and compiled Xbox shaders; one for each of 33 levels, and two for the interface |
| `XenonPixelShader`, `XenonVertexShader` | 99 | 98 | Single compiled shaders |
| `TerrainHeightfield` | 321 | 203 | Terrain heights |
| `VisualTerrain` | 33 | 23 | Terrain layers and render data |
| `TerrainMaterialMap` | 33 | 23 | Terrain material assignment |
| `Terrain` | 33 | 1 | Always empty; the data is in DBX |
| `WaterMesh`, `VisualWater` | 33 each | 22, 23 | Water geometry and render data |
| `HavokPhysicsData` | 1,971 | 1,200 | Collision; see [physics](#physics) |
| `RagdollResource` | 2 | 1 | Bare Havok file |
| `OccluderMesh` | 539 | 254 | Simple geometry for visibility tests |
| `SootMesh` | 80 | 40 | Scorch marks of destroyed objects |
| `IrradianceVolume` | 53 | 24 | Box, voxel counts, then one byte per voxel |
| `WeatherSystem` | 29 | 1 | Always the number 72; the data is in DBX |
| `GrannyModel` | 111 | 66 | Skeletons; see [animation](#animation) |
| `GrannyAnimation` | 8,245 | 4,150 | Animation clips |
| `DeltaAnimation` | 1,089 | 256 | Clips that are added to a base pose |
| `AimAnimation` | 288 | 180 | Aim poses |
| `AnimTreeInfo` | 2,014 | 1,654 | Compiled animation trees |
| `Wave` | 117,730 | 20,102 | Sound, or a reference to streamed sound; see [sound](#sound) |
| `ImpulseResponse` | 9 | 5 | Reverb |
| `BinkMemory` | 48 | 48 | Bink 1 videos without sound: loading screens and menu transitions |
| `SwfMovie` | 62 | 25 | Interface animations: EA APT files in a `BIGF` archive |
| `<non-resource>` `.dbx` | 69,687 | 40,162 | [DBX](#dbx-object-graphs) |
| `<non-resource>` `.res` | 34,994 | not counted | Streamed sound |
| `<non-resource>` `.bin` | 25 | 25 | Text of 8 languages, **little-endian** |
| `<non-resource>` `.dbmanifest` | 1 | 1 | DICE's editor settings, not needed |

## MeshData

Status: **Verified locally**. The layout below reads all 3,060 different
resources to their last byte.

A `MeshData` resource holds one level of detail, `<mesh>_lod<N>_data.res`.

| Field | Type | Meaning |
| --- | --- | --- |
| Mesh type | `u32` | 0 rigid, 1 skinned, 2 composite, 4 tree |
| Wide indices | `u8` | 1 if indices are 32-bit |
| Zero | `u8` | 0 |
| Part count | `u8` | |
| Parts | variable | See below |
| Four draw lists | each `u32` count, then `u8` part indices | See below |
| Vertex bytes | `u32` | |
| Index bytes | `u32` | |
| Wide indices | `u32` | The same value as above |
| Vertices, indices | | The resource ends here, without padding |

Each part has a header:

| Field | Type |
| --- | --- |
| Name | NUL-terminated string |
| Primitive count | `u32` |
| Vertex count | `u32` |
| First index | `u32`, counted in indices |
| Vertex offset | `u32`, in bytes |
| Vertex stride | `u8` |
| Primitive type | `u8`: 3 triangle list, 5 triangle strip |
| Bones per vertex | `u8` |
| Bone count | `u8`, then the same count as `u16` |
| Bones | `bone_count * u16` |

- **Draw lists.** List 3 holds the depth-only parts. It contains all 2,956
  `_ZOnly` parts, which appear in no other list. The part names suggest that
  list 0 holds opaque parts, list 1 transparent parts, and list 2 decals.
- **Indices.** 101 resources have 32-bit indices, mostly undergrowth and
  `Edge_Models`. Only tree meshes use strips (244 parts).
- **Vertex address** is always the vertex offset plus index times stride. In 121
  parts the indices exceed the part's vertex count, because the offset is 0 and
  the part uses a later range of the buffer.
- **Bones.** In skinned meshes these are skeleton bones, and a vertex holds a
  position in this list. In composite meshes and trees they are part indices of
  the mesh set, and a vertex holds the part index itself.

Earlier versions of this document described the draw lists as extra bytes per
subset and a 28-byte unknown block.

Part names encode the level of detail, the node, and a surface name, for example:

```text
lod0|BarrierSandbag_1_Sandbags_Top
export|lod0|Log_t01v01_Br_Dy_LogBark
```

Material matching uses the longest `_<SurfaceShaders.Name>` suffix.

### Vertex layouts

The mesh does not contain its vertex layout, and the stride alone does not
determine it. The level's [shader database](#materials-and-shaders) declares it:
its part table maps `<path without _data.res>/<part name>/standard`, or
`/StreamInstancingHalf` for instanced models, to a layout record. Compare the
names without case. All 10,234 parts have a record, and its stride agrees with
the mesh.

A layout record is `0x59` bytes long:

| Offset | Type | Meaning |
| --- | --- | --- |
| `0x00` | GUID | Layout |
| `0x10` | 16 x 4 `u8` | Elements: format, usage, offset, stream; unused ones are 0 |
| `0x50` | `u8` | Element count |
| `0x51` | 4 x `u8` | Kind of each stream: 0 vertices, 1 instances, 2 instance index, `0xFF` unused |
| `0x55` | 4 x `u8` | Stride of each stream |

| Format | Type |
| ---: | --- |
| 1 to 4 | 1 to 4 `float32` |
| 5 to 8 | 1 to 4 `float16` |
| 12, 13 | 4 `u8`, plain and normalized |
| 15, 21 | 2 and 4 signed 16-bit numbers (terrain) |
| 32 | `u32` instance index |
| 39 | Signed 10:10:10:2 (water) |
| 43 | Signed 11:11:10: x in bits 0-10, y in 11-21, z in 22-31 |

| Usage | Meaning |
| ---: | --- |
| 0 | UV sets and other values |
| 1 | Position |
| 2, 3 | Bone or part index, bone weight |
| 4, 5, 6 | Normal, tangent, binormal |
| 7 | Binormal sign, stored as the fourth half after the position |
| 8, 9, 10 | Rows of the instance matrix |

Common element orders, where P is a position of three halves plus the sign:

| Mesh | Order | Strides |
| --- | --- | --- |
| Rigid | P, sometimes 4 halves, normal, tangent, 1 to 7 UV sets | 20 to 44, mostly 32 |
| Skinned | P, bone indices, weights, sometimes 4 halves, normal, tangent, UV sets | 28 to 60 |
| Composite | P, normal, tangent, UV sets with the part index at a varying offset | 24 to 48 |
| Tree | P, sometimes 4 halves, normal, tangent, UV sets, wind and part data | 56 to 72 |
| Depth only | Position, then bones and weights or the part index if needed | 8 to 32 |

- Some parts store the position as three `float32` and the binormal instead of its
  sign. In rigid meshes these are 57 parts with strides 12, 36, 40, and 44, which
  half-float layouts use too.
- The binormal is `cross(tangent, normal) * sign`.
- With 1 or 4 bones per vertex, the weights are bytes that add up to 255.

### Current rigid-static decoder

The runtime's decoder serves only the optional native renderer, and accepts rigid,
unskinned triangle lists. It takes the vertex layout of each part from the shader
databases instead of guessing it, so it reads both index sizes, both position
formats, and the right texture coordinates. A part without a declared layout is
reported as unsupported.

All 1,832 rigid resources decode. Until 2026-12-29 the decoder assumed 16-bit
indices, half-float positions, and texture coordinates in the last four bytes. It
rejected resources with 32-bit indices, `Radio_Mesh_lod0`, and `Radio_Mesh_lod1`,
and read wrong positions or texture coordinates in 32 others.

### Mesh sets

Status: **Verified locally**, all 1,873 different resources.

The four mesh set types share one layout: `u32` 42, `u8` 0, the name of the detail
settings, and the `u32` level count. Each level then has:

| Field | Type | In |
| --- | --- | --- |
| Zero | `u8` | All |
| Part count `n`, shader set count `s` | `u8`, `u8` | All |
| `s` sets: a name, then `n` shader names in the order of the `MeshData` parts | strings | All |
| Bounds | 6 x `f32` | All |
| Vertex bytes plus index bytes plus 12 | `u32` | All |
| Zero | `u32` | All |
| Unknown flag | `u8` | All but skinned |
| Count, then per part: `u32` name hash, name, 6 x `f32` bounds, 12 x `f32` matrix | | Composite, tree |
| Per `MeshData` part: 3 x `u64` mask of the parts it uses | | Composite, tree |
| Billboard shader name, `u32` | | Tree |
| `u32` count, the skeleton bones, the hashes of their names | | Skinned |

The hashes are the ones described under [physics](#physics). For a part, hash the
text after the last `|` of its name.

The parts of a composite mesh are stored around their own origin. Apply the part
matrix, three axis rows and then the translation, to place them. The direction of
rotation is assumed to be that of a placement matrix.

### Coordinates

Status: **Verified locally**.

- The world is right-handed with Y up.
- Front faces are counter-clockwise: `cross(p1 - p0, p2 - p0)` points along the
  stored normal in 6,846 of 6,899 parts.
- V starts at the top of the texture.
- A placement matrix is 16 floats: the X, Y, and Z axes of the object in words
  0-2, 4-6, and 8-10, and the translation in words 12-14. Ignore words 3, 7, 11,
  and 15, which can hold `0xCDCDCDCD`.

BC2_Blender converts to Blender with `(x, y, z) -> (x, -z, y)`.

## Textures

Status: **Verified locally**, all 2,971 different textures.

| Offset | Type | Meaning |
| ---: | --- | --- |
| 0 | `u32` | Version, 3 |
| 4 | `u32` | 0 for 2D, 1 for a cube map |
| 8 | `u32` | Format |
| 12 | `u32` | Flags; bit 0 marks sRGB color (**Reported**; no normal map on the disc has it) |
| 16, 20 | `u32` | Width, height |
| 24 | `u32` | Depth, always 0 |
| 28 | `u32` | Mip count |
| 32 | `u32` | Payload size, all levels and faces |
| 36 | 14 x `u32` | 0 |
| 92 | | Payload |

The PC version uses the same fields in little-endian order and stores one size
for each level from offset 32 (**Reported**).

| Format | Entries | Content | Used for |
| ---: | ---: | --- | --- |
| 0 | 1,924 | BC1 | Color, masks |
| 1 | 35 | BC2 | Color with cutouts |
| 2 | 1,494 | BC3 | Color with alpha |
| 3 | 234 | BC4: the alpha half of BC3 alone | Occlusion, specular, terrain masks |
| 5 | 70 | RGB565, red in the high bits | Packed masks, and some color such as `SP02_CliffFace_01_C` |
| 9 | 27 | 32-bit A, R, G, B | Interface |
| 10 | 276 | 8-bit, one channel | Fonts, noise |
| 13 | 3 | Four half floats | Sky cube map |
| 18 | 482 | BC1 normal map, X, Y, Z in red, green, blue | Normal maps |
| 19, 20 | 87, 39 | BC3 normal map, X in alpha and Y in green | Normal maps |

Formats 19 and 20 are BC3, not BC5 as this document stated before. Read as BC3,
the normals of format 19 stay within unit length; read as BC5, about 4% of the
texels do not. The runtime decoder also labeled them BC5 until 2026-12-29.

Storage is the same for every format, counted in blocks or texels:

- Surfaces are tiled in 32 x 32 units, and each level is padded to 4,096 bytes.
- Level 0 of all faces comes first, then level 1 of all faces, and so on.
- From the first level whose shorter side is 16 texels or less, all remaining
  levels share one packed storage. This also applies to a small texture with only
  one level.
- Block-compressed and 16-bit data has its bytes swapped within each 16-bit pair.

The runtime decoder supports formats 0, 1, 2, 18, 19, and 20, 2D and cube. The
native opaque renderer binds only 2D BC1, BC2, and BC3 textures as color. The
other formats, and textures with a [`RES` header](#res-header), are not supported.

## Terrain

Status: **Verified locally**. Every resource of these types was read to its last
byte. Our runtime does not decode them.

### Height fields

Each level with terrain has a main field, and most have outer fields around it.

| Offset | Type | Meaning |
| --- | --- | --- |
| `0x00` | 6 x `f32` | World bounds: minimum x, y, z, then maximum x, y, z |
| `0x18` | `u32` | Samples per side `n`: 1,024 or 2,048, and 128 for outer fields |
| `0x1C` | `u32` | log2(n) - 3 |
| `0x20` | `u32` | log2(n) - 2, or 0 for outer fields |
| `0x24` | `u8` | Unknown, 0 in all files but one |
| `0x25` | `u32` | Side of the depth map: `n`, or 0 for outer fields |
| `0x29` | `u32` | 0 |
| `0x2D` | `u32` | Size of the depth map, or 0 |
| `0x31` | `n * n * u16` | Heights, rows along z, columns along x |

- Height is `min y + value * (max y - min y) / 65535`.
- The sample spacing is `(max x - min x) / n`: 1 m in main fields, and 4 to 32 m in
  outer ones. The last row and column of an outer field repeat the first ones of
  its neighbor.
- After the heights, main fields have a run-length encoded depth map of unknown
  purpose. Then follows a tree of minimum and maximum heights, root first. Main
  fields end with coarse grids of a surface below the terrain.
- Heights are in world coordinates. Do not add the position of the terrain entity.

### Materials and layers

`TerrainMaterialMap` assigns a ground material to each cell of the main field. It
holds a `u32` width, a `u16` block count, the blocks, and a `u32` size with the
NUL-terminated material names. A block is a `u32` size, the data, and 256 `u16` row
sizes. It covers 512 x 256 cells, two per byte with the low four bits first. In a
row, two equal bytes are followed by a count of further repeats.

`VisualTerrain` holds, in this order: road meshes in high and low detail, the
patch shaders with their layers and undergrowth, and one patch map per height
field. The patch map assigns shaders to squares of the terrain and points to the
mask atlas, a texture in format 3. The field-by-field layout is in BC2_Blender's
[`terrain-and-dbx.md`](https://github.com/Tzeentchnet/BC2_Blender/blob/9f56766c4c015013c20fc73f8a5638e1d915e25e/docs/formats/terrain-and-dbx.md#visualterrain).
It holds for the Xbox files.

### Water

`WaterMesh` is a `u32` body count, then for each body a vertex count, positions of
3 floats, an index count, and 32-bit indices, all in world coordinates.

`VisualWater` starts with the words 10 and 28, then the vertices and the 32-bit
indices, each after its size in bytes. A vertex has 28 bytes: a position of 4
halves, a normal and a tangent as signed 10:10:10:2, and 6 halves that start with
the UV. The word 4, four pairs of shader names, the index ranges that use them (4
words each), and a float follow.

### Occluders and soot

`OccluderMesh` starts with a box of 6 floats and a `u32` size. Offsets count from
byte 28, where the vertex and index counts (`u16`) and three offsets follow.
Vertices are 4 floats and indices `u16`. Three `u64` for each triangle can name the
building parts whose loss removes it.

`SootMesh` has 4 header words, the second being the vertex stride of 12 or 16 bytes.
A `u32` count and boxes of 6 floats follow, then the words 1, vertex bytes, index
bytes, and 0, the vertices, `u16` indices, and 64 words. Each vertex ends with a
`u32` that holds its box in the high half and a slot in the low half. The slot
selects one of the last 60 words, which hold part indices.

## Materials and shaders

Status: **Verified locally** for all 35 shader databases, except where noted.

DBX mesh partitions contain `Render.MeshShaderSetAsset` instances and
`SurfaceShaders` arrays, which lead to a shader database and its textures.

### Shader database

A `Dx9ShaderDatabase` is the big-endian Xbox variant of the version-120 database
of the PC version. After a `u32` version (120) and a zero byte come ten tables,
each with a `u32` count first:

1. Parameter blocks, each starting with its own size.
2. Binding tables: `u16` count, `u16` first free register, then 4-byte records.
3. Register tables: `u32` count, then 4-byte records.
4. Vertex shaders: GUID, code size, code, three table references, element count,
   declaration of 12 bytes per element, and 16 bytes with the stride of each stream.
5. Pixel shaders: the same without the declaration and strides.
6. Programs, `0x30` bytes each.
7. Program keys, `0x58` bytes each.
8. [Vertex layouts](#vertex-layouts), `0x59` bytes each.
9. Entries, fragments, and parts: three tables of a NUL-terminated name and a GUID.
10. Groups: GUID, `u32` count, and `u16` program indices.

An entry is one material of one mesh, `<mesh>/<shader>`. Its GUID leads to a group,
the group to programs. Pick the program whose key has the layout GUID of the mesh
part and the wanted pass.

`bfbc2_shader_database_test <Single.res>` checks counts, sizes, references, names,
and the exact end of a file. The SP_02 database has 7,675,794 bytes, 1,363 entries,
5,598 programs, and 1,864 parameter blocks.

### Programs and render states

| Offset | Type | Meaning |
| --- | --- | --- |
| `0x00` | GUID | Program |
| `0x10` | `u32` | Render state |
| `0x14` | `u32` | Alpha test reference, 0 to 255 |
| `0x18` | `u32` | Unknown |
| `0x20`, `0x24` | `u32` | Vertex shader, pixel shader |
| `0x28`, `0x2C` | `u32` | Parameter blocks. The first is always empty |

| Render state bit | Meaning |
| --- | --- |
| `0x1` | Transparent: no depth write unless `0x4` is set |
| `0x2` | Decal or overlay (**Reported**) |
| `0x4` | Write depth although transparent |
| `0x10` | Alpha test |
| `0x20` | Alpha to coverage (**Reported**) |
| `0x40` | Two-sided; otherwise back faces are culled |
| `0x80` | Depth test |
| `0x100` | Depth write |
| `0x400` and up | Color blend: `0x400` premultiplied alpha, `0x800` add, `0x4000` multiply |
| `0x20000` and up | Alpha blend, with the same three modes at `0x20000`, `0x40000`, `0x200000` |

- The bits were compared with 1,624 pipelines that the emulator recorded in SP_01
  to SP_04. They describe the main pass.
- The most common values are `0x180` (opaque), `0x1D0` (two-sided with alpha test),
  and `0x190` (alpha test).
- The main pass uses reversed depth, `GREATER_EQUAL`. The shadow pass uses
  `LESS_EQUAL`.
- Alpha test is a render state. No pixel shader of such a program discards pixels
  itself.

Program key, the fields with a known meaning:

| Offset | Meaning |
| --- | --- |
| `0x00` | Entry GUID |
| `0x10` | Fragment GUID, or 0 |
| `0x20` | Vertex layout GUID |
| `0x30` | Pass: 0 main, 5 depth only |
| `0x33` | Mesh kind: 0 rigid, 1 placed by bones, 4 skinned, 8 skin decal, 9 composite |
| `0x34` | 2 if instanced |
| `0x37` | Variant |
| `0x38`, `0x3E` | 1 with a point light |

### Parameter blocks

| Offset | Type | Meaning |
| --- | --- | --- |
| `0x00` | `u32` | Size, a multiple of 16 |
| `0x04`, `0x08` | `u32` | `0x20`, start of the textures |
| `0x0C` | `u32` | Start of the constants |
| `0x10` | `u32` | Start of the engine textures |
| `0x14` | `u32` | Start of the sampler states |
| `0x18`, `0x19` | `u8` | End of the shader's constant registers, and first register of the material's own constants |
| `0x1B` to `0x1E` | 4 x `u8` | Counts of textures, constants, engine textures, sampler states |

| Record | Size | Fields |
| --- | ---: | --- |
| Texture | 140 | `u8` sampler register, `u8` 1 for a cube map, 2 zero bytes, 128-byte path, 8 zero bytes |
| Constant | 56 | 32-byte name, name checksum, `u8` register, `u8` components, `u8` unknown flag, 0, 4 x `f32` default |
| Engine texture | 40 | 32-byte name, name checksum, `u16` sampler register, 2 zero bytes |
| Sampler state | 8 | `u8` register, three `u8` filters, three `u8` address modes, 0 |

- Material textures are only in the program's second block. The sampler states are
  in the pixel shader's own block.
- The sampler register is also the index of the texture fetch constant. In SP_02,
  12,650 of 12,739 texture records name a sampler of the program's pixel shader.
  The others are not sampled by that variant.
- The checksum is the Adler-32 of the lower-case name.
- Filters are 0 point, 1 linear, 2 none, and 4 anisotropic. Address modes are 0
  wrap, 1 mirror, and 2 clamp.
- A default of 0 often means that the engine writes the constant.

### Engine constants

The registers of engine values such as the camera differ from shader to shader. A
binding record names them: `u8` value, `u8` first register, `u8` light or cascade
index, and `u8` array size. The array size is 1 even for a matrix, and 60 or 180
for bones.

| Value | Name |
| ---: | --- |
| 0 | `viewMatrix` |
| 2 | `viewProjMatrix` |
| 4 | `worldViewProjMatrix` |
| 6 | `worldMatrix` |
| 21 | `boneMatrices` (60 of 3 registers) or `boneVectors` (180) |
| 22 | `cameraPos` |
| 23 | `time` |
| 25, 26, 27 | `pointLightPos`, `pointLightColor`, `pointLightRadius` |
| 28, 29 | `outdoorLightDir`, `outdoorLightHemisphereDir` |
| 30, 31 | `outdoorLightKeyColor`, `outdoorLightKeySpecularColorAndHemisphereVisibility` |
| 32, 33 | `outdoorLightTopColor`, `outdoorLightBottomColor` |
| 34 | `outdoorLightShadowTransform`, for cascades 0 to 2 |
| 43 | `transparentStartAndEndAndClamp` |
| 51 | `colorScale` |
| 53 | `xenonInstancingIndexCountAndStart` |

These numbers differ from the PC version's. Five vertex register layouts cover 99%
of all programs:

| Vertex registers | Used by |
| --- | --- |
| `viewProj` c0-c3, `cameraPos` c4, then shadow transforms and bones | Weapons, characters, vehicles, terrain, particles |
| `worldViewProj` c0-c3, `world` c4-c6, `cameraPos` c8 | Static objects, buildings, sky |
| `world` c0-c3, `worldViewProj` c4-c7, `view` c8-c11, `cameraPos` c12 | Vegetation, rigid parts |
| `world` c0-c3, `view` c4-c7, `viewProj` c8-c11, `cameraPos` c12 | Vegetation, bent parts |
| `world` c0-c3, `viewProj` c4-c7, `cameraPos` c9 | Instanced objects, undergrowth |

Particle shaders also use c188-c191 for the view-projection of their parent and
c192-c195 for the inverse view.

### Shader code

- **Container.** The code is an Xbox 360 shader container: magic `0x102A1100`
  (pixel) or `0x102A1101` (vertex), then header words 1 (data offset), 2 (data
  size, to the end of the code), 3 (debug block with a file path, or 0), 4 (offset
  of the size of the D3DX constant table, which follows it), 5 (offset of the
  literal table), and 6 (shader info). The info starts with the sizes of the
  literal block and the microcode. The data section holds both in this order.
- **Literals** are the compiler's float constants. They end at `c251` in pixel
  shaders and at `c255` in vertex shaders.
- **Vertex declaration.** The element count includes the terminating element
  (stream `0xFF`). Elements are D3DVERTEXELEMENT9 records: `u16` stream, `u16`
  offset, `u32` type, method, usage, usage index, and padding. All have the usage
  `TEXCOORD` and count up in the order of the vertex layout.
- **Input table.** The info block of a vertex shader lists its inputs: the count is
  at `+0x1C`, the words start at `+0x28`. A word holds the vertex fetch slot (bits
  0-11), the usage (12-15), the usage index (16-19), and the start (20) and end
  (21) of a group; see [vertex fetch binding](#vertex-fetch-binding).

`XenonPixelShader` and `XenonVertexShader` resources are bare containers, all in
`async/startup-00.fbrb`. They are the engine's own passes, such as tone mapping,
downsampling, and video.

### Shadow maps

Read from the commands and memory of captured frames at the start of SP_02
(2026-12-30). The sun has three shadow maps, one for each cascade, drawn one after
another in every frame.

| Property | Value |
| --- | --- |
| Texture | One stacked 2D texture with three layers of 1024x1024, `k_24_8`, 4 MiB each |
| Sampler | Point filter, clamped |
| Read by | `tfetch2D` in the pixel shader, with the layer in the third coordinate: 1/6, 1/2 or 5/6, the centres of the three layers |
| Coordinates | From `outdoorLightShadowTransform` in the vertex shader |

In the opening scene, the cascades covered about 1.4 m, 4 m and 39 m.

### Mesh material resolution

The native renderer resolves materials as follows:

- Resolves local and external mesh shader-set DBX partitions.
- Chooses external variants by how many of their entries the shader database has,
  instead of a level-specific hard-coded name.
- Finds the longest surface-name suffix in each part name.
- Classifies each texture as a color layer, a layer mask, or another map.
  Layer masks are `Msk_` textures, the `_MASK` directory, names containing
  `mask` or `decal`, and the `_OcRGB`, `_Oc_RGB`, and `_Oc` suffixes.
  Normal, specular, occlusion, height, and alpha maps are other maps.
- Ranks color layers by suffix (`_C`, `_D`, `_Color`, `_Diffuse`,
  `_Albedo`, `_RGB`) and by whether they sit beside the mesh. Shared `Dt_`
  library layers rank below a mesh color map, and `_TRASH` overlays rank
  last.
- Marks a material `layered` when it has a layer mask or more than one color
  layer. The selected texture is then only its base layer.
- Keeps exact-score ties as explicit ambiguity and resolves the selected
  texture through the effective package overlay without arbitrary
  first-match behavior.

BFBC2 prop materials are layered. An `OcRGB` texture holds occlusion and
layer weights rather than color (`BuildingBlocks_OcRGB` averages
(155, 0, 53); the decoded BuildingBlocks shaders read only its red channel). It
blends several tiled `Dt_` color layers, often with a
`_TRASH/Snow/Snow_Trash_01_C` overlay gated by `Snow_TrashMask_01`. `Dt_`
textures are real color; `Dt_RazorWire` is the razor wire's only texture.

Across the 45 unique subset definitions currently reached in SP_02, 23 have a
selected color texture (15 of them layered), 15 are `_ZOnly` depth
duplicates, one has no shader database entry, and six are ambiguous (all
layered). All 23 selected textures map to present, unambiguous
`XenonTexture` resources.

The decoded BFBC2 prop materials are in the native rendering plan's
[layered material decode](./Implementation/NativeRenderingPlan.md#layered-material-decode).
The renderer recognizes them by `HashXenonShaderCode` (FNV-1a over the
microcode dwords and literal float bits), so database indices need not be
stable.

### Vertex fetch binding

Pixel shader microcode reaches the GPU exactly as it is in the file. In vertex
shaders the file leaves the format, stride, and offset of each vertex fetch
empty, and the game's Direct3D runtime fills them in from the vertex
declaration. `BindVertexFetches` does the same. Its output was equal, dword for
dword, for all 666 vertex shaders in the local ReXGlue storage that have a
counterpart in the level packages:

- **Order.** Inside each group of the input table, the fetches are sorted by
  stream, then offset, and written to the group's slots in ascending order. A
  fetch that overwrites the vertex index is a group of its own, so it stays
  behind the others.
- **Dword 0.** The fetch constant is 95 minus the stream. The first fetch of a
  stream is a full fetch; the following ones are mini fetches (dword 1 bit 30)
  while they end within 8 dwords of its start. The full fetch's prefetch count
  is the last dword that these need, relative to its start, or 0 if it has no
  mini fetches.
- **Dword 1.** The format is the low 6 bits of the declaration type, the signed
  flag its bit 8, and the integer flag its bit 9. Destination selectors 0-3 are
  read through the type's own swizzle (bits 10-21). Formats with an 8-in-16
  endian swap (bits 6-7 equal to 1) then exchange x with y and z with w.
- **Dword 2.** The stride is the size of the whole stream vertex and the offset
  that of the element, both in dwords.

The shared vertex shaders in `async/startup-00.fbrb` have no declaration in the
package. They use one packed stream of ordinary types in input order.

## Weather and light

Status: **Verified locally** for the references of all 33 levels.

Weather data is in DBX. The level partition leads to a
`Weather.WeatherSystemEntityData`, sometimes through a blueprint in `Weather/`. Its
weather system lists states, and each state refers to its sky, sun, clouds,
outdoor light, fog, post-processing, and lens flare. SP_02 starts with the state
that `ActiveState` names, and scripts change it later.

- The sun's direction comes from `Theta` and `Phi` in degrees. The stored
  `Direction` is the same in every state, so ignore it.
- Light color is color times intensity, for example `KeyColor * KeyColorIntensity`.
- Fog and haze are drawn in one pass over the depth buffer. Object shaders have no
  fog constants.
- `IrradianceVolume` holds a box (6 floats), three voxel counts (`u32`), and one
  byte per voxel, x first, then y, then z. The values are **Reported** to be sky
  visibility for the lighting of moving objects.

BC2_Blender's
[`weather.md`](https://github.com/Tzeentchnet/BC2_Blender/blob/9f56766c4c015013c20fc73f8a5638e1d915e25e/docs/formats/weather.md)
describes the fields for the PC version. Its reader finds the weather of all 33
Xbox levels too.

## Sound

Status: **Verified locally** for the layout. No sound was decoded.

A `Wave` starts with six words: flags and id, total samples, intro samples,
channels, outro samples, and an unknown value. Intro, loop, and outro segments
follow, each made of:

1. `u32` size. If it is 0, the segment is absent and nothing else follows.
2. The data.
3. `u32` size of the stream information, then the stream information, padded to
   4 bytes except after the last one. Its layout is unknown.

If the data is 4 bytes long, it is only a sample count and the sound is streamed.
That is the case for the loop segment of 18,096 of the 20,102 waves. The audio is
then the entry `<path without _Wave>_waveDataSns_<n>.res`, where `n` is 0 for the
intro, 1 for the loop, and 2 for the outro. It is in `streaming_sounds` or, for
speech, in `streaming_vo_<language>`.

The audio itself is EA-XMA, in blocks of a `u8` kind, a `u24` size that includes
these 4 bytes, and the content:

| Kind | Content |
| --- | --- |
| `0x48` | Header: codec, channel count, sample rate, and sample count |
| `0x44` | `u32` sample count, then one shortened XMA2 packet per channel pair |
| `0x45` | End, 4 to 7 bytes long |

Bit fields are in rules `WAVE-*` of the tool suite's
[audio chapter](https://github.com/mathewsbinny/bfbc2-tool-suite/blob/1dbf2fc7e0a6fc7a345bdb6a106fda2a00bff8aa/spec/formats/audio.md).

## Animation

Status: **Verified locally** for the wrapper, except where noted.

`GrannyModel`, `GrannyAnimation`, and `DeltaAnimation` hold a RAD Granny 2 file
behind a wrapper by DICE:

| Field | Type | Present in |
| --- | --- | --- |
| Version, `10` | `u32` | All |
| Bone count, then the bone indices | `u32`, `u32[]` | `DeltaAnimation` |
| Record count, then the records (purpose unknown) | `u32`, variable | Both animation types |
| String count, then a `u16` length and the bytes of each string | `u32`, variable | All |
| Size of the Granny file | `u32` | All |
| Granny file, up to the end | | All |

The Granny file is big-endian with eight uncompressed sections. Its names are
indices into the wrapper's string table. The layout equals that of Battlefield
1943: BC2_Blender's reader, set to `xbox360`, decodes 66 of 66 skeletons, 4,144
of 4,150 clips, and 235 of 256 delta clips. Most of the others use curve types
that it does not support. No decoded clip was compared with the game.

`AimAnimation` holds 25 poses (9 in two files) as positions and quaternions for
each affected bone. `AnimTreeInfo` holds three blocks with absolute addresses;
subtract the base address in its second word. Its node types are **Reported** in
the tool suite's
[`animtree.md`](https://github.com/mathewsbinny/bfbc2-tool-suite/blob/1dbf2fc7e0a6fc7a345bdb6a106fda2a00bff8aa/spec/formats/animtree.md).

## Physics

Status: **Verified locally** for the wrapper.

`HavokPhysicsData` holds, in this order:

1. The part count, twice, then one word per part.
2. A `u16` count and that many vectors of 3 floats.
3. A `u16` count and that many boxes of 6 floats.
4. Bytes that assign parts to materials, then the material hashes.
5. A Havok 5.5.0 packfile, not aligned to any boundary.

In the 1,052 `_Havok.res` files, the part words and the material hashes are hashes
of names in the DBX file of the same name. The hash starts at 5381 and does
`h = h * 33 ^ byte` for each byte of the lower-case name. The 148
`_HavokAsset.res` files, which hold merged level groups, start with another table
(rules `HAVOK-RUN-2` and `HAVOK-RUN-3`).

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
tombstones remove inherited paths. The SP_01 level delta has 6,099 tombstones
that all remove an active `sp_common` entry. Opening the delta by itself
therefore omits required resources such as
`Weather/Default/States/NoLighting.dbx`.

On the console `Splash.xex` reads the manifest, and the game then opens all targets
of a source and combines them itself. The runtime leaves this to the game after a
normal start: a merged archive has no tombstones, so the game would add everything
from the common target again. When Splash is skipped, the game does not know the
manifest. The runtime then merges the composites of every level at startup, because
any level can follow another one. It builds merged metadata while retaining each target's
original gzip payload as a concatenated gzip member, so no resource payload
needs to be decoded or re-encoded. The merged archives exist only in memory, as
metadata plus a list of payload ranges in the game's own files; the supported
revision has 99 of them. The archives of one level are also written to the
cache, for the tools and the native renderer that need them as files.
`--package_overlay_level` selects that level by its logical directory and
defaults to `levels/sp_01`.

A tool must apply the same alias, replacement, and tombstone rules rather than
assuming every logical path has one physical archive.

### Loose files

| File | Content |
| --- | --- |
| 27 movies in `Output/xenon/movies` | [`RES` header](#res-header), then a Bink 1 file. It starts at byte 64 for type `BinkMemory` and at byte 72 for `BinkTexture` |
| `levels/sp_006/aerialheightmap.res` | No `RES` header. Cell size, 512, 512, minimum x and z, height scale, height offset, then 512 x 512 `u16` heights |
| 25 `pathdata.hpd` | Kynapse navigation data for infantry (13) and vehicles (12), **little-endian** |
| `config.zz` | ZIP archive of 65 members: `Game.cfg`, `GameSettings.cfg`, and Lua scripts |
| `bundleManifest` | Text list of 840 archives, 241 of which do not exist under that name |
| `nxeart`, `454108A801100000` | Signed Xbox packages with dashboard pictures |
| `$SystemUpdate` | Console system update and its manifest |

An `.hpd` file starts with `Kynogon HPD` and 36 words. The third is the sector
count. From `0x9C`, each sector has a 48-byte record with its bounds, block size,
and block offset. The blocks hold nodes of 36 bytes, edges of 12 bytes, and a
navigation mesh. The fields inside are **Reported** in the tool suite's
[`hpd.md`](https://github.com/mathewsbinny/bfbc2-tool-suite/blob/1dbf2fc7e0a6fc7a345bdb6a106fda2a00bff8aa/spec/formats/hpd.md).

## Open questions

- **MeshData:** the names of draw lists 0 to 2, and the four halves before some
  normals.
- **Mesh sets:** the flag byte, and the last value of trees.
- **Height fields:** the byte at `0x24`, the use of the depth map, and the surface
  below the terrain.
- **Shader database:** the program word at `0x18`, some key bytes, and the constant
  flag.
- **DBX:** the meaning of the bytes and words that are always the same.
- **Sound:** the first and last header words, and the stream information.
- **Animation:** the records in the wrapper, and how decoded clips compare with the
  game.

## Validation strategy

- Use metadata-only fixtures created by the tests, not copied game assets.
- Let users point tests at their legally obtained local extraction.
- Check a layout on every resource of its type, up to the last byte, not on samples.
- Hash local samples and record paths and sizes, but do not commit payloads.
- Test bounds failures and malformed gzip, string, and entry data.
- Compare decoded meshes with emulated in-game captures.
- Keep byte order visible in every binary reader. A few Xbox files are
  little-endian: `.hpd`, the text tables, Bink videos, and the sizes in the `RES`
  header.

## Legal and repository rules

- Users must provide their own legally obtained game files.
- Do not commit extracted archives, decoded resources, generated guest code, or
  converted game assets.
- Do not copy third-party source without compatible licensing.
- Prefer independently written parsers backed by observable format behavior.
