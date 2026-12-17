# NPCF — Native Point Cloud Format

## Architecture and Core Specification

**Version:** 0.2.0  
**Status:** Architecture Baseline  
**Project:** Qoralis  
**Primary Language:** C++  
**Related Document:** [QORALIS_ARCHITECTURE.md](QORALIS_ARCHITECTURE.md)

---

# 1. Overview

## 1.1 What NPCF Is

NPCF is the native persistent point-cloud container used by Qoralis.

It provides a compact, precision-preserving, independently addressable representation of point-cloud data on storage. It is designed to support both:

1. **Rendering-oriented access**: fast root preview, hierarchical preview pages, independent attribute columns, and GPU-ready integer position data.
2. **Computation-oriented access**: complete authoritative point data, spatial block access, attribute projection, random point lookup, and bounded-memory streaming.

NPCF is a storage format and storage engine. It is not a scene format, not a renderer, not a computation framework, and not a LAS variant.

## 1.2 Why NPCF Exists

Qoralis uses C++ as its native computation and data-access runtime behind a modern Electron/WebGPU frontend.

Without an out-of-core container, a C++ runtime faces the same problem as traditional desktop point-cloud applications:

```text
Open file → load entire dataset into RAM → build in-memory structures → render or compute
```

This couples memory consumption to total dataset size. Large datasets exceed available RAM, opening becomes slow, and multiple point clouds quickly exhaust memory.

NPCF changes the cost model:

- **Open** reads the header, schema, root metadata, and directory information only.
- **Render** starts from the root preview and requests preview/leaf blocks on demand.
- **Compute** streams spatial blocks and projects only the attribute columns required by an operation.
- **Memory** depends on the working set, not on the total dataset size.

The C++ runtime still needs its own cache, I/O scheduler, memory budgets, and task system. NPCF supplies the persistent representation and format-level access primitives; Qoralis runtime supplies the policy and scheduling around them.

## 1.3 Scope

NPCF version 0.2 focuses exclusively on **pure point-cloud information**:

- integer-grid point positions with scale and offset;
- typed point attributes described by a self-describing schema;
- stable point identifiers;
- block-based, columnar point storage;
- spatial ordering, hierarchy metadata, and preview pages;
- a paged reverse index from point ID to storage position;
- explicit serialization, checksums, compression identifiers, and versioning;
- an optional extension mechanism for future source-specific payloads.

Multiple point clouds are represented by multiple NPCF files managed by the Qoralis runtime/scene. An NPCF file represents one point cloud.

## 1.4 Non-Goals

NPCF does not attempt to:

- represent complete scene graphs, object hierarchies, cameras, lights, or materials;
- define a desktop GUI, renderer, or GPU resource manager;
- implement spatial query scheduling, cache eviction policy, or compute algorithms;
- require a particular rendering backend;
- store E57 images, scanner metadata, camera calibration, or scan organization in the core model;
- force meshes, Gaussian splats, or other geometry types into the point-cloud layout;
- guarantee byte-for-byte reproduction of every source format;
- support full-dataset memory residency as a requirement.

## 1.5 Relationship to the Qoralis Architecture

Qoralis defines the overall runtime and its boundaries. The implementation of NPCF lives in the `qoralis/npcf` module, and its format-level API is consumed by the Qoralis runtime.

| Layer | Responsibility |
|---|---|
| NPCF format and storage engine | Container layout, schema serialization, block/column access, previews, hierarchy metadata, PointId reverse index, compression, integrity, versioning, extensions |
| Qoralis runtime | Working-set cache, memory budgets, I/O scheduling, spatial queries, LOD/visibility selection, compute engine, scene state, asynchronous tasks |
| Qoralis WebGPU renderer | GPU resources, pipelines, shaders, upload, draw submission |
| Format adapters | LAS/LAZ, PLY, later E57/COPC conversion into the generic point-cloud model |
| Validation tools | Format inspection, verification, optional native validation rendering |

NPCF must remain independent of Qoralis scene/runtime policy and of every rendering API.

---

# 2. Design Principles

1. **Storage is authoritative.** Persistent full-resolution point data is the authoritative representation. Previews, spatial hierarchies, GPU buffers, and working sets are derived resources.
2. **Logical identity is independent of physical layout.** File offsets, block indices, and memory addresses never define a point's identity.
3. **Out-of-core by construction.** Opening and accessing small portions of a dataset must not require reading the whole dataset.
4. **Columnar and attribute-independent.** Attributes are stored independently whenever this improves access efficiency. Operations should retrieve only the attributes they need.
5. **Small storage and GPU-friendly layout.** Positions use compact integer grid encoding; columns are block-local and suitable for GPU upload.
6. **No silent precision loss.** Quantization parameters and coordinate semantics are explicit. Source integer grids are preserved where possible.
7. **Explicit serialization.** On-disk byte layout is completely specified. C++ struct layout, compiler padding, ABI, endianness assumptions, and pointer values never define the file format.
8. **Explicit versioning and extensions.** Readers reject unsupported required features and handle optional extensions predictably.
9. **No silent source loss.** Adapters must report data that is unsupported, transformed, or discarded. Preservation guarantees must be stated explicitly.
10. **Benchmark-driven decisions.** Block sizes, compression codecs, preview density, and hierarchy parameters are validated with reproducible measurements.

---

# 3. Point Cloud Data Model

## 3.1 Logical Structure

An NPCF point cloud consists of:

```text
PointCloud
├── Coordinate Grid Encoding
├── Attribute Schema
├── Point Blocks (spatially ordered)
│   ├── Point IDs
│   ├── Position Column
│   └── Attribute Columns
├── Spatial Hierarchy / Preview Pages
└── Point ID Reverse Index
```

The persistent representation describes logical point-cloud data, not C++ memory layouts. Runtime objects such as point clouds, blocks, caches, and GPU resources are reconstructed when a dataset is opened.

## 3.2 Position Encoding

Point positions use an integer grid encoding:

```text
Position:
    int32 X
    int32 Y
    int32 Z

Coordinate Metadata:
    double Offset X
    double Offset Y
    double Offset Z

    double Scale X
    double Scale Y
    double Scale Z

World Position:
    world = offset + int32Position * scale
```

Properties and requirements:

- The coordinate grid is stored once per point cloud.
- `scale` must be finite and strictly positive on every axis.
- `offset` must be finite; decoding from the full int32 range must not overflow to infinity.
- Validation must check the source coordinate range, quantization precision, and integer overflow during import.
- For integer-grid sources such as LAS, the original integer coordinates and scale/offset parameters are preserved without conversion to lower-precision floating point.
- A general float64 position encoding is not part of the initial format. Future sources that cannot be represented safely by an integer grid require an explicit format version/encoding extension.
- Positions are stored in Structure-of-Arrays form (`X[]`, `Y[]`, `Z[]`).

The grid is chosen to satisfy both storage-size and GPU-operation goals: positions occupy 12 bytes per point in raw form and can be consumed directly by GPU integer vertex buffers.

### Precision Rules

- CPU decoding to world coordinates uses double precision.
- GPU rendering uses int32 positions plus camera-relative/local-origin float reconstruction. Absolute world coordinates must not be converted directly into float32 matrices.
- Geometry operations must not introduce avoidable intermediate float precision loss.
- Picking, measurement, and authoritative world-coordinate reporting are resolved on the CPU using double/integer arithmetic.

### GPU Handoff

For rendering, a local frame is derived from the grid encoding:

```text
reference: int32 grid point nearest the chosen world origin (optionally clamped to a block)
scale:     float32 scale per axis
base:      float32 residual = decode(reference) - worldOrigin

local = vec3(gridPosition - reference) * scale + base
```

The stored positions remain unchanged when the floating origin changes. NPCF does not bind this model to a specific rendering API.

## 3.3 Attribute Schema

Every point cloud exposes a self-describing attribute schema. Each attribute definition contains:

- stable attribute identity within the schema (for example, schema index);
- name;
- semantic meaning for standard attributes;
- scalar type;
- component count.

Supported scalar types:

```text
UInt8, UInt16, Int16, Int32, UInt32, UInt64, Float32, Float64
```

Standard semantics may include:

- color;
- normal;
- intensity;
- classification;
- return number and number of returns;
- scan angle;
- point source ID;
- user data;
- GPS time;
- NIR;
- custom attributes with explicit names.

Requirements:

- The schema is stored explicitly in the file.
- The schema is not inferred from a LAS point-format byte.
- Standard attributes and custom attributes are both supported.
- NPCF must not assume that all clouds contain RGB, intensity, or any other optional attribute.
- The schema is independent of the source format. A LAS adapter maps LAS point records and extra bytes into generic attributes.

Missing or absent attributes are represented by omission from the schema. The initial core does not introduce a per-point missing-value encoding; a cloud has one schema shared by all of its points.

## 3.4 Attribute Columns

Attributes are stored independently as columns:

- a column contains all values for one attribute;
- components of a multi-component attribute are stored component-major (SoA), for example `X[]`, `Y[]`, `Z[]`;
- each leaf block contains its attribute columns;
- a column can be addressed, read, compressed, and verified independently;
- operations can project the attribute set they need instead of decoding full point records.

Examples:

- rendering RGB does not require decoding every scalar field;
- geometric computation may read positions without loading color;
- attribute visualization can request a missing attribute independently;
- classification visualization does not require CPU-side reconstruction of all point records.

## 3.5 Point Identity

Point identity must be independent of physical storage location.

A logical point reference contains:

- owning dataset identity (managed by the runtime);
- a stable 64-bit point ID (`PointId`).

In the initial format, `PointId` is the zero-based input ordinal assigned by the writer at import time.

Rules:

- Spatial sorting, block reorganization, compression changes, file relocation, index rebuilding, and cache eviction do not change `PointId`.
- Physical row numbers, block IDs, and file offsets are storage details.
- The writer assigns point IDs monotonically on input; conversion must preserve the mapping from source point order to `PointId`.
- The reverse index maps `PointId` to physical row/block position without requiring the complete index to reside in memory.
- Import, merge, filtering, reordering, and export must define their effect on point identity explicitly. Derived results must not silently reinterpret original IDs.
- For contiguous ranges, a future runtime API may represent a range without allocating one handle per point.

## 3.6 Point Blocks

Point data is organized into independently accessible blocks.

A leaf block:

- contains a bounded number of full-resolution points;
- stores point IDs, positions, and all schema attribute columns;
- has tight integer bounds;
- is spatially coherent because blocks are formed from contiguous Morton-sorted ranges;
- is the unit of caching, decoding, column projection, and asymmetric I/O.

Block-size candidates to benchmark:

- 64K points;
- 128K points;
- 256K points.

The final block size must be selected from measurements covering I/O amortization, random access, cache behavior, GPU upload size, and compression ratio. Block size may differ between attributes or dataset configurations only if benchmarks justify it.

## 3.7 Previews and LOD

LOD and preview pages are derived rendering representations.

- The root node always has a preview page available immediately after opening.
- Internal nodes may store bounded preview sample pages.
- A preview page contains sampled points and their original `PointId`s.
- Preview sampling must be deterministic and derived from full-resolution data, not from a previously decimated child.
- Previews may carry a small initial display payload (for example position and common display attributes such as reduced-precision color/classification); full precision attributes remain in leaf columns.
- Previews are never the authoritative representation. Dense computation must access full-resolution leaf blocks.
- LOD data may be stored persistently as an optional acceleration structure or regenerated; either way it must not replace the complete dataset.

Exact preview payload fields are part of the storage specification and may be refined as renderer requirements become concrete.

---

# 4. Spatial Organization

Spatial organization is built over integer grid positions.

The initial storage hierarchy is a **count-balanced Morton hierarchy**:

- points are ordered by a Morton key derived from integer grid coordinates;
- leaf blocks cover contiguous Morton ranges;
- internal nodes group a bounded number of children (initial fanout: 8);
- each node stores tight integer bounds and child metadata;
- the root is a single top-level node;
- node IDs and directory layout allow direct lookup.

This structure is not a strict spatial octree. It is balanced by point count rather than spatial cell subdivision, and sibling bounding boxes may overlap. Documentation and code must use terminology that reflects the actual structure.

The storage hierarchy supports:

- fast root preview and hierarchical refinement;
- bounding-box pruning for spatial scans;
- predictable block sizes for streaming and GPU upload.

The runtime may maintain additional derived spatial indexes (for example octree, BVH, KD-tree, grid, or clustering) for rendering or computation. The authoritative points remain unchanged.

---

# 5. File Format Architecture

## 5.1 Logical Regions

An NPCF file is organized into independently addressable regions:

```text
NPCF File
├── Header
├── Attribute Schema
├── Root Metadata and Preview
├── Node Directory and Preview Pages
├── Leaf Column Blocks
├── Point ID Reverse Index
└── Optional Extensions
```

The exact byte layout is defined by the NPCF binary format specification. This document defines the architectural requirements and invariants that the byte layout must satisfy.

## 5.2 Header

The header identifies the file and describes the dataset at a coarse level. It must contain at least:

- file signature/magic and format version (major/minor);
- header size;
- file UUID;
- total file size;
- point count;
- block count;
- node count;
- block point capacity;
- coordinate grid encoding (offset and scale);
- global integer coordinate bounds;
- schema location;
- section offsets for root/directory, data blocks, reverse index, and extensions;
- integrity checksum of the header.

The core header must not contain LAS-specific fields such as LAS point-format codes or LAS extra-byte widths. Source-specific information belongs in an adapter and/or an optional extension payload.

## 5.3 Schema Section

The schema section serializes the attribute definitions:

- attribute count;
- per-attribute name, semantic, scalar type, component count, and any explicit encoding metadata.

The schema is validated on open. Attribute indices used by leaf column descriptors refer to this schema.

## 5.4 Node Directory and Previews

- The root metadata and root preview are located through fixed/header-referenced offsets for fast opening.
- Non-root nodes are stored in a node directory indexed by node ID.
- Internal nodes reference their first child and child count.
- Internal preview pages contain sampled points and corresponding point IDs.
- Leaf nodes reference their column block payload.
- Node records include shape/count metadata, integer bounds, and checksums so that corrupted or inconsistent structures are rejected.

## 5.5 Leaf Column Blocks

Each leaf block payload contains:

1. a column descriptor table;
2. the column payloads in schema order or explicitly referenced order.

A column descriptor identifies:

- attribute/column identity;
- payload offset;
- stored byte length;
- raw byte length;
- integrity checksum;
- codec identifier;
- reserved fields.

Column payloads store component-major data for all points in the block. A column can be decompressed and read without touching other columns.

## 5.6 Point ID Reverse Index

The reverse index maps `PointId` to physical storage position.

Requirements:

- paged storage with page-local integrity checks;
- locating one point reads only the relevant page;
- fixed-size entries or an equivalent bounded-latency format;
- missing, duplicate, or out-of-range mappings are detected during verification;
- no requirement to keep the full index resident.

## 5.7 Optional Extensions

Extensions carry optional payloads outside the critical point-data path:

```text
Extension Record
├── type identifier
├── extension version
├── flags (required/optional, opaque/known)
├── byte length
├── payload hash
└── payload bytes
```

Potential uses:

- original source header/VLR prefixes;
- acquisition metadata;
- future E57 images, camera calibration, scanner metadata, or scan relationships;
- application-specific auxiliary data.

Rules:

- Unknown optional extensions may be skipped.
- Unknown required extensions must cause an explicit failure.
- Extensions must not complicate or change the core point-data access path.
- The core parser does not interpret source-specific extension payloads.
- Importers must report information they choose not to preserve.

## 5.8 Binary Serialization Rules

The format specification must define explicitly:

- byte order (little-endian);
- field sizes and field offsets;
- alignment and padding;
- reserved fields and their required zero values;
- versioning fields;
- checksums and checksum scope;
- compression identifiers;
- extension format;
- validation rules for offsets, lengths, counts, and ranges.

C++ native structure layout must never be used as the binary specification. Serialization and deserialization are explicit byte-level operations.

## 5.9 Random Access Requirements

A reader must be able to look up efficiently and independently:

- header and dataset metadata;
- attribute schema;
- root metadata and preview;
- node metadata;
- leaf blocks;
- individual attribute columns;
- preview pages;
- individual point IDs through a reverse-index page;
- extension records by scanning the extension directory.

Accessing a small portion of a large file must not require reading or indexing the entire file.

## 5.10 Versioning and Compatibility

The format defines:

- major version: incompatible structural changes;
- minor version: backward-compatible additions;
- compatibility requirements between reader and writer;
- behavior for unknown optional extensions;
- behavior for unknown required features;
- migration strategy;
- validation failures for corrupted files and unsupported versions.

A reader must never silently misinterpret a file using an unsupported major version or unsupported required features.

## 5.11 Integrity and Validation

At minimum the format validates:

- header checksum;
- file size consistency;
- version and encoding validity;
- node shape and directory bounds;
- node bounds contained within global bounds;
- block/column descriptor offsets and sizes;
- checksums of preview, column, index, and extension payloads;
- reverse-index consistency with block point IDs;
- preview samples matching source points during full verification.

Verification is an explicit operation and may be expensive; opening a dataset performs lightweight structural validation only.

---

# 6. Compression and Storage Efficiency

## 6.1 Column-Level Compression

Compression is configurable per attribute column and per block.

Initial candidate codecs:

- uncompressed;
- LZ4.

Later benchmark candidates include Zstandard and integer-specific encodings such as byte-shuffle or delta coding.

Requirements:

- compression is recorded per column descriptor;
- decompression checks raw length and checksum;
- compression is only used when it actually reduces size;
- parallel decompression of independent columns is possible;
- random access to one column does not require decoding other columns.

## 6.2 Lossless and Lossy Policy

Lossless and lossy encodings must be explicitly distinguished in the format metadata.

The default preservation policy for source point data is lossless. Any lossy encoding must be opt-in, declared in the schema or encoding metadata, and accompanied by quantization/precision reporting.

## 6.3 Storage Efficiency Techniques

- Columnar layout avoids storing unused attributes in the hot path.
- Morton spatial ordering provides locality and improves compression.
- Leaf blocks bound the working set and compression unit size.
- Position columns are integer-valued and designed for further integer compression.
- Preview payloads are bounded and derived; auxiliary metadata stays outside the critical path.
- Block sizes and compression codecs are selected by benchmark, not by assumption.

---

# 7. Conversion and Writing

## 7.1 Writer Responsibilities

A writer must:

- accept a point-cloud schema and coordinate grid encoding;
- assign stable point IDs in input order unless an explicit ID policy is supplied;
- support memory-bounded conversion of datasets larger than RAM;
- spatially sort points using an external sort (bounded-memory runs and multi-way merge);
- write leaf column blocks and hierarchy/previews;
- build the paged PointId reverse index;
- compute checksums;
- write to a temporary workspace and publish atomically only after complete validation;
- report progress and support cancellation where required by the caller.

## 7.2 Coordinate and Attribute Mapping

Conversion adapters map source data into the generic NPCF model:

- source coordinates are mapped to the integer grid, preserving source integer coordinates and scale/offset where possible;
- source attributes are mapped to standard or custom attribute definitions;
- source-specific per-point data that has no standard semantic may become custom attributes or an opaque custom column;
- unsupported or transformed information must be reported;
- source metadata may be placed in an optional extension.

External formats must not dictate NPCF's internal storage architecture. Reading a format does not imply lossless writing back to that format.

## 7.3 Import Adapter Contract

Adapters should expose:

- format identification;
- capability discovery;
- import;
- optional export where supported;
- metadata mapping;
- attribute mapping;
- precision reporting;
- unsupported feature reporting;
- source-extension payload reporting.

Initial priority formats:

- LAS / LAZ;
- PLY;
- later E57 and COPC.

E57 auxiliary information is not part of the initial core storage; an adapter may preserve selected payloads through extensions once the extension mechanism is defined.

---

# 8. External Interfaces and Runtime Contract

## 8.1 Format-Level Access

The storage engine exposes logical access operations; Qoralis runtime layers caching and scheduling above them. A typical contract includes:

```cpp
auto dataset = npcf::open("cloud.npcf");

auto header = dataset.header();
auto schema = dataset.schema();
auto root = dataset.root();
auto preview = dataset.readDisplay(root.id);

auto block = dataset.readBlock(block_id, attribute_mask);
auto column = dataset.readColumn(block_id, attribute_id);

auto location = dataset.locate(point_id);
auto point = dataset.readPoint(point_id);

dataset.verify();
```

Illustrative API shape only. The final API must define:

- error handling;
- thread-safety guarantees for read-only handles;
- buffer ownership and lifetimes;
- asynchronous access where caching/I/O scheduling is involved;
- attribute projection;
- cancellation;
- validation behavior;
- version/feature reporting.

## 8.2 Separation from Runtime Policy

NPCF storage must not decide:

- cache size or eviction policy;
- request priorities or prefetch policy;
- GPU residency or GPU upload scheduling;
- scene transforms, visibility, or LOD selection policy;
- computation algorithms.

These belong to the Qoralis runtime and renderer. NPCF supplies the persistent layout and the format-level primitives required by those systems.

## 8.3 Stability and ABI

- Internal C++ headers may use C++ types.
- Any public C ABI must expose opaque handles, explicit ownership, error codes, and versioned interfaces.
- C++ exceptions and STL/Eigen types must not cross the public C ABI.
- Read-only dataset handles may be copied and shared across threads subject to documented rules.
- Writers own exclusive output access.

---

# 9. Auxiliary Information and Source Preservation

NPCF distinguishes clearly between:

1. **Semantic preservation**: imported information can be meaningfully reconstructed.
2. **Byte-for-byte source preservation**: the original file can be reproduced exactly.

NPCF must not claim the second guarantee merely because it provides the first.

Rules:

- Auxiliary data is stored independently from the critical point-data path.
- Optional extension payloads may retain source-specific information.
- Adapters must report unsupported, transformed, or discarded source information.
- The core does not parse source-specific extension semantics.
- Future E57 metadata and similar payloads may be added through extensions without changing the core point-cloud model.

---

# 10. Current Prototype and Path to Baseline

The `build-out/` directory contains an initial 0.1 prototype that validates the core storage approach:

- single-file, single-point-cloud layout;
- Morton spatial ordering and count-balanced hierarchy;
- root and internal preview pages with point IDs;
- leaf blocks with column descriptor tables and per-column LZ4 compression;
- checksums for headers, nodes, columns, previews, and index pages;
- paged PointId reverse index;
- bounded-memory external sorting;
- atomic output publication and full verification;
- LAS/LAZ adapter with source metadata preservation.

The prototype is LAS-oriented in several places and is the reference implementation for behavior, not the final format definition. The target baseline changes include:

- replace LAS point-format/extra-byte/header-driven attribute layout with a generic serialized attribute schema;
- move LAS header/VLR source data into an optional extension payload;
- represent LAS-specific per-point data as standard/custom attributes through the adapter;
- remove source-format assumptions from header, node, and column descriptors;
- define the byte-level specification independently of C++ structures;
- add explicit extension records and versioning behavior;
- separate storage engine code from the Qoralis runtime and from LAS adapters.

The initial Qoralis core model (`qoralis/model`) already follows this document's coordinate, schema, block, identity, and floating-origin principles.

---

# 11. Validation and Benchmarks

NPCF performance and capacity claims must be supported by reproducible benchmarks.

## 11.1 Storage Benchmarks

- sequential read throughput;
- random block read latency;
- single-column read throughput;
- attribute projection vs full-record decode cost;
- compression/decompression throughput;
- file open time and bytes read on open;
- preview page read latency;
- PointId reverse-lookup latency;
- verification time.

## 11.2 Memory Benchmarks

- peak CPU memory during conversion;
- peak CPU memory during open/streaming;
- working-set memory versus dataset size;
- cache hit and eviction behavior at the runtime layer;
- memory use with multiple concurrent datasets/requests.

## 11.3 Precision and Integrity Benchmarks

- exact round-trip of integer grid coordinates;
- reconstruction error and overflow checks for grid selection;
- large-coordinate floating-origin rendering accuracy;
- corruption detection and malformed-file rejection.

## 11.4 Scale Validation

The validation suite should include datasets larger than RAM and datasets with large coordinate ranges, multiple clouds managed by the runtime, and attribute-heavy clouds.

Representative scenario: multiple point clouds whose combined storage substantially exceeds available RAM, while runtime working-set memory remains within its configured budget.

All benchmarks must record hardware, storage type, software version, compiler, build configuration, dataset characteristics, and compression settings.

---

# 12. Deferred Decisions

The following are intentionally deferred:

- float64 or other alternative position encodings for non-grid sources;
- generic preview attribute payloads;
- source-specific extension type definitions (including E57 metadata, images, cameras);
- additional compression codecs and integer-specific column encodings;
- multiple attribute schemas or heterogeneous point sets within one cloud;
- mesh, Gaussian-splat, or other geometry layouts (future geometry types must not be forced into the point-cloud record layout);
- additional spatial indexes stored persistently in the file;
- lossy compression policies beyond explicit opt-in metadata.

---

*NPCF is the persistent point-cloud foundation of Qoralis: complete data on storage, bounded working sets at runtime.*
