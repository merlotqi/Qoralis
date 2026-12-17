# Qoralis — Architecture

**Project:** Qoralis  
**Document:** QORALIS_ARCHITECTURE.md  
**Version:** 0.2.0  
**Status:** Architecture Baseline

---

# 1. Overview

## 1.1 What Qoralis Is

Qoralis is a native-first 3D scene runtime for modern web and Electron applications.

It combines two capabilities that existing tools usually force users to choose between:

1. **Native C++ computation**: dense geometric operations, spatial queries, point-cloud processing, memory control, and asynchronous data access.
2. **Modern web presentation**: UI, interaction, and rendering in Electron through WebGPU, with TypeScript/JavaScript application code.

Qoralis is not a desktop 3D application, not a CloudCompare clone, and not a browser-only point-cloud viewer. It is the native runtime behind an Electron application: C++ owns data access, working-set management, spatial organization, scene state, and computation; the Electron renderer owns the user interface and WebGPU rendering.

## 1.2 Problem Statement

Two existing categories of tools leave a gap:

### WebPotree-class viewers

Potree demonstrated that large point clouds can be rendered efficiently in the browser using a hierarchical, LOD-oriented representation. Its strengths are rendering and interactive visualization.

The limitations are on the computation side:

- The data hierarchy is optimized for display, not as an authoritative full-resolution dataset for dense computation.
- Browser/WASM/JavaScript execution is a poor environment for large-scale geometric algorithms, multithreading, and tight memory control.
- Loading and retaining large datasets in a browser process is constrained by per-process memory limits and garbage collection.
- The architecture dates from the mid-2010s web stack and does not assume WebGPU, native addons, or an out-of-core native runtime.

Result: fast rendering, unreliable or impractical dense computation.

### CloudCompare-class desktop applications

CloudCompare has strong point-cloud processing capabilities, but it is a traditional desktop application:

- It is architecturally tied to its own application framework and desktop UI.
- Large datasets are generally loaded into process memory before processing or rendering begins.
- Memory usage scales with total dataset size.
- It is not designed as an embeddable runtime for modern web/Electron frontends.
- Rendering and interaction are not built around WebGPU or current web technology.

Result: strong computation, heavy application architecture, and full-memory residency.

## 1.3 The Gap Qoralis Fills

Qoralis separates three concerns that are usually coupled:

1. **Persistent storage**: NPCF holds the authoritative point-cloud data on disk and supports independent block and attribute access.
2. **Native runtime**: C++ loads only the working set, streams data asynchronously, runs spatial queries and dense computation, and maintains scene state.
3. **Presentation**: Electron renders with WebGPU and communicates with the native runtime through Node-API.

The core observation is:

> The complete dataset belongs to persistent storage. The runtime manages a bounded working set. The renderer consumes derived display data and uploads only what is visible.

NPCF exists to remove the assumption that the C++ side must load an entire point cloud into memory. Without an out-of-core container, a C++ runtime would behave like a traditional desktop application: open file, allocate full dataset, build in-memory structures, then render or compute. NPCF changes the cost model to:

- open = header, metadata, and directory access;
- render = root preview followed by on-demand node pages and blocks;
- compute = spatial/block streaming with attribute-column projection;
- memory = working-set size, independent of total dataset size.

## 1.4 Production Rendering Decision

Production rendering in Qoralis uses **Electron + WebGPU**.

C++ does not implement the production renderer and does not own WebGPU or Vulkan resources. C++ solves the upstream half of large-data rendering:

- deciding which blocks and attributes are needed;
- decoding and packing data into GPU-ready buffers;
- managing CPU caches, memory budgets, prefetching, and cancellation;
- providing floating-origin uniforms and block metadata.

The Electron/WebGPU layer performs the actual GPU calls: device and pipeline management, vertex/attribute buffer upload, GPU resource caching, draw submission, and rendering.

A C++ native renderer (Vulkan/OpenGL) exists only as an optional **validation tool**. It is used to verify format layout, coordinate reconstruction, floating-origin precision, and data interpretation. It is not part of the production runtime and must not create dependencies from core modules to any GPU API.

## 1.5 Scope of Version 0.2

The first implementation targets **pure point-cloud data management**:

- point positions with integer grid encoding;
- typed, self-describing point attributes;
- stable point identity;
- block-based columnar storage;
- spatial hierarchy and preview pages;
- out-of-core access and streaming;
- dense computation on authoritative full-resolution data;
- WebGPU rendering of the loaded working set.

Not in scope for the initial core:

- E57 auxiliary semantics such as images, camera calibration, scanner metadata, and scan organization;
- mesh and Gaussian-splat geometry;
- full scene/editor features and desktop GUI;
- a C++ production renderer;
- full CloudCompare algorithm coverage.

Auxiliary source information such as E57 metadata is deferred behind an optional extension mechanism. The core format remains centered on point-cloud information and can carry source-specific payloads later without changing the critical data path.

---

# 2. Design Principles

1. **Native-first computation.** Dense and memory-sensitive work belongs in C++.
2. **Storage is authoritative.** The persistent dataset is complete. LOD previews, GPU buffers, spatial indexes, and working sets are derived resources and must never replace or mutate the meaning of the original data.
3. **Out-of-core by construction.** Total dataset size and active memory size are independent. Opening a dataset does not imply loading it.
4. **Production rendering is WebGPU in Electron.** Core C++ modules do not depend on WebGPU, Vulkan, OpenGL, Chromium, Node.js, or Electron.
5. **One native boundary.** All JavaScript access goes through a narrow C API and Node-API binding. Internal C++ types, Eigen types, STL containers, and raw pointers do not cross the public ABI.
6. **Precision is explicit.** Storage, CPU computation, and GPU rendering have separate precision contracts.
7. **Identity is independent of physical layout.** Point identity does not depend on file offset, block position, or memory address.
8. **Memory is a first-class subsystem.** Ownership, allocation, budgets, cache eviction, and cross-language lifetimes are explicit.
9. **Serialization is explicit.** On-disk byte layout is specified independently of C++ structure layout, endianness, or compiler ABI.
10. **No premature abstraction.** Allocator backends, arena pools, GPU compute, and additional geometry types are added only when requirements and benchmarks justify them.

---

# 3. System Architecture

## 3.1 Layered View

```text
Electron Renderer (TypeScript)
│
├── Application / UI
├── WebGPU Renderer
│   ├── GPU Device / Pipeline / Shader
│   ├── GPU Resource Cache
│   ├── Buffer Upload (writeBuffer / staging)
│   └── Draw Submission
└── Bridge Client
        │
        │ Node-API: opaque handles, async requests, typed buffer leases
        ▼
Qoralis Native Runtime (C++)
│
├── Scene Runtime
│   ├── Scene Nodes / Transforms / Coordinate Frames
│   ├── Camera & Visibility Selection
│   └── LOD / Upload Requests
│
├── Runtime Core
│   ├── Dataset Handles
│   ├── Block Manager & CPU Cache
│   ├── Memory Manager
│   ├── I/O Scheduler
│   ├── Spatial Query & Selection
│   ├── Task System / Cancellation
│   └── Compute Engine
│
├── Core Point-Cloud Model
│   ├── GridEncoding
│   ├── AttributeSchema / AttributeColumns
│   ├── PositionColumn / PointBlock / PointCloud
│   └── LocalFrame (floating origin)
│
├── NPCF Storage Engine
│   ├── Containers / Schema / Directory
│   ├── Leaf Column Blocks
│   ├── Preview Pages
│   ├── Point ID Reverse Index
│   ├── Compression / Checksums / Versioning
│   └── Optional Extensions
│
└── Foundation
    ├── Core Types / Errors / IDs / Version
    ├── Memory (Allocator, Buffer, ref_ptr)
    └── Math (Eigen-based transforms, bounds, frames)

Format Adapters: LAS/LAZ, PLY, later E57/COPC ──► Core Model / NPCF

Native Validation Tools (optional, isolated):
NPCF ──► C++ Validation Renderer (Vulkan/OpenGL) / CLI tools
```

## 3.2 Component Responsibilities

| Component | Owns | Does not own |
|---|---|---|
| NPCF storage engine | Container format, explicit byte layout, schema serialization, block/column access, previews, hierarchy metadata, PointId reverse index, compression, integrity checks, versioning | Scene graph, camera, render pipeline, compute algorithms, cache policy, GPU resources |
| Qoralis core runtime | Dataset handles, working-set management, block cache, memory budgets, I/O scheduling, spatial queries, scene state, computation, tasks, cancellation | WebGPU/Vulkan objects, Electron UI, format-specific parsing |
| Node-API bridge | Stable handle lifecycle, asynchronous calls, errors, typed buffer transfer, thread rules | Internal data model, rendering |
| WebGPU renderer (TypeScript) | WebGPU device, pipelines, shaders, GPU cache, upload, draw submission, UI rendering | Full dataset loading, dense computation, storage layout |
| Electron application | UI, interaction, application logic | Native memory ownership, direct C++ object management |
| Format adapters | Parsing external formats, mapping attributes into Qoralis/NPCF, reporting loss or transformations | Scene state, rendering, GPU resources |
| Validation renderer (tool) | Verifying coordinate reconstruction, layout, and rendering assumptions | Production rendering, core dependencies |

## 3.3 Core and Renderer Boundary

The boundary is intentionally one-directional:

- C++ never knows how the renderer draws.
- The renderer never parses NPCF and never performs dense computation.
- C++ produces **draw/upload requests** and **GPU-ready buffer descriptors**.
- WebGPU renders, maintains GPU resources, and reports GPU residency/cache state back to C++.

C++ core libraries must build and run without Electron, Node.js, WebGPU, Vulkan, OpenGL, or Qt. The optional validation tool may depend on a graphics API, but only inside its own isolated target.

---

# 4. Core Point-Cloud Data Model

## 4.1 Scope

The core model manages pure point-cloud information:

- positions;
- typed attributes;
- point identity;
- blocks and point-cloud containers;
- local coordinate reconstruction.

It does not include scene hierarchy, object transforms, images, cameras, or scan organization. Those belong to Qoralis scene logic or future extensions.

## 4.2 Position Encoding

Positions are stored as an integer grid:

```text
position: int32 X, int32 Y, int32 Z
encoding: double offset[3], double scale[3]

world = offset + int32Position * scale
```

Properties:

- exact preservation of integer-grid sources such as LAS;
- 12 bytes per point for positions;
- no silent conversion of high-precision coordinates to float32;
- per-axis scale and offset, stored once per dataset;
- no general float64 position encoding in the initial format. If a future source cannot be safely represented by a grid, a new encoding will be introduced through explicit format versioning.

The core position storage is Structure-of-Arrays (`X[]`, `Y[]`, `Z[]`). Integer coordinates are directly suitable for GPU vertex buffers and shader-side reconstruction.

## 4.3 Attribute Schema

Every point cloud has a self-describing attribute schema. An attribute definition includes:

- name;
- semantic identifier for standard attributes;
- scalar type (`UInt8`, `UInt16`, `Int16`, `Int32`, `UInt32`, `UInt64`, `Float32`, `Float64`);
- component count.

Standard semantics include color, normal, intensity, classification, return information, scan angle, point source ID, user data, GPS time, and NIR. Custom attributes are allowed with explicit names.

The schema is not derived from a LAS point format. LAS-specific concepts belong to the LAS adapter, which maps them into this generic model.

Attribute columns are stored component-major in SoA form:

```text
attribute component c: [point 0, point 1, ...]
all components of one attribute form one independently addressable column
```

The runtime can request only the attributes required by an operation or visualization mode.

## 4.4 Point Identity

`PointId` is a stable 64-bit identifier. In the initial implementation it is the zero-based input ordinal assigned by the writer.

Rules:

- Spatial sorting, compression, block reordering, and cache eviction do not change `PointId`.
- Physical row numbers and block positions are storage details.
- The reverse mapping from `PointId` to storage position lives in the NPCF storage layer and is paged so it does not require full residency.
- Filtering, merging, and computation results must define their effect on identity explicitly. Derived results are not allowed to silently reinterpret original point IDs.

## 4.5 Blocks and Residency

- A **PointBlock** is an immutable, self-contained set of points with stable IDs, positions, and attribute columns. It is the unit of caching, streaming, and upload.
- A **PointCloud** is the in-memory geometry object: encoding, schema, and blocks.
- A **Dataset handle** is a lightweight reference to a stored NPCF file. It does not own all points in memory.
- The runtime's working set holds referenced blocks loaded from storage.

This distinction is essential: a 300 GB dataset is not a single in-memory `PointCloud`. It is a `Dataset` handle plus a bounded set of resident `PointBlock`s.

## 4.6 Floating-Origin Local Frame

World coordinates are computed on the CPU in double precision. GPU rendering uses float coordinates relative to a floating origin.

A `LocalFrame` is defined by:

```text
reference: int32 grid point nearest the chosen world origin (clamped to block bounds when provided)
scale:     float32 per-axis scale
base:      float32 residual = decode(reference) - worldOrigin
```

The shader reconstructs local positions with:

```glsl
vec3 local = vec3(gridPosition - reference) * scale + base;
```

This formula:

- keeps large world coordinates out of float32;
- preserves integer-grid precision by subtracting in the integer domain first;
- works directly with int32 vertex attributes;
- lets the CPU change the floating origin without rewriting stored data.

---

# 5. NPCF Storage Layer

The byte-level NPCF specification is maintained separately. This section defines its architectural role and scope.

## 5.1 File Scope

- One NPCF file represents **one point cloud**.
- Multiple point clouds are managed by the Qoralis scene/runtime as multiple dataset objects with their own transforms.
- The format is not a LAS variant. LAS/LAZ are adapters that produce generic point-cloud schemas.
- Auxiliary source information (for example E57 images, cameras, and scan metadata) is not part of the initial core. It may be stored later in optional extension payloads.

## 5.2 Logical Layout

An NPCF file is organized around independently addressable regions:

```text
Header
Attribute schema
Spatial hierarchy / node directory
Preview pages
Leaf column blocks
Point ID reverse index
Optional extension payloads
```

The exact byte layout is defined by the NPCF format specification and uses explicit little-endian serialization. C++ structure layout, padding, ABI, and pointer values are never part of the on-disk specification.

## 5.3 Blocks and Attributes

- Leaf blocks contain a bounded number of spatially ordered points.
- Each leaf block stores attribute columns independently.
- Each column carries its own encoding, byte length, checksum, and optional compression.
- Block size is a benchmarked parameter; initial candidates are 64K, 128K, and 256K points.
- Operations can read a single column without decoding the full point record.
- Compression is per-column. Uncompressed, LZ4, and later Zstandard are candidate codecs. Lossless preservation is the default policy.

## 5.4 Spatial Organization and Previews

The initial spatial structure is a count-balanced hierarchy over Morton-sorted points:

- points are ordered by Morton key derived from grid coordinates;
- leaf blocks are contiguous spatial ranges;
- internal nodes group children and store tight integer bounds;
- internal nodes store preview pages (bounded sample count plus original `PointId`s);
- the root has an immediately available preview.

This structure is a derived acceleration representation, not a replacement for full-resolution data. The implementation must not describe it as a strict spatial octree; sibling bounding boxes may overlap.

Previews serve rendering LOD and fast initial access. Dense computation always accesses full leaf data.

## 5.5 Point ID Reverse Index

The reverse index maps `PointId` to physical storage position. It is paged so that locating one point reads only the relevant index page. The index is part of the storage layer's ability to preserve stable identity through spatial reordering.

## 5.6 Integrity and Compatibility

The format defines:

- byte order and field layout explicitly;
- checksums for headers, nodes, columns, and payloads;
- format major/minor versioning;
- explicit rejection of unsupported versions and malformed offsets;
- optional extension records with type, version, size, and hash.

Unsupported extensions are ignored only when the format explicitly allows it; unknown required features must fail clearly.

## 5.7 Source Information Policy

Adapters must report unsupported, transformed, or discarded source information. The core may choose not to retain E57-specific auxiliary data in early versions, but it must not silently claim to preserve it.

Byte-for-byte source reproduction and semantic preservation are distinct guarantees. Neither is implied by the other.

---

# 6. Runtime

## 6.1 Dataset Opening

Opening an NPCF dataset is lightweight:

- read and validate the header;
- load root metadata and root preview location;
- keep directory and index pages available for on-demand reads;
- do not scan or decode all leaf blocks.

The returned dataset handle is copyable and safe to share across read-only operations.

## 6.2 Working Set, Block Cache, and Memory Budget

The runtime maintains a bounded cache of:

- directory/index metadata;
- preview pages;
- decoded point blocks and attribute columns;
- I/O staging buffers;
- compute working sets;
- transfer buffers exposed to the WebGPU renderer.

Memory categories are configured with explicit budgets. The cache supports:

- accounting per category;
- eviction;
- pinning through ownership references;
- prefetching;
- asynchronous loading;
- cache-hit and eviction metrics.

Evicting a cache entry does not invalidate in-flight computation or upload: active consumers hold their own references to blocks or buffers.

## 6.3 I/O Scheduler

The I/O scheduler provides asynchronous block and column retrieval with:

- concurrent requests;
- request prioritization (interactive rendering, user interaction, computation, prefetch, import/export);
- cancellation;
- prefetching;
- read coalescing where beneficial;
- backpressure;
- cache-aware scheduling.

Platform-specific implementations are hidden behind a common interface. The architecture must not depend on a single OS I/O API.

## 6.4 Spatial Queries and Selection

The spatial layer supports:

- range and visibility queries;
- LOD/selection for rendering;
- neighborhood queries for computation;
- spatial filtering and query planning.

Spatial indexing is independent of physical block layout. Different derived indexes may exist for rendering and computation, while the original points remain authoritative.

## 6.5 Task System

Asynchronous work is executed by a native worker pool so that:

- the Electron/JavaScript thread is never blocked by I/O or computation;
- jobs support progress, cancellation, and priority;
- results are returned through the bridge on the JS thread;
- lifetimes of input datasets, blocks, and buffers are explicit.

## 6.6 Compute Engine

Rendering and dense computation have different access patterns. The compute engine provides:

- streaming operations over independent blocks;
- block-local operations with local working sets;
- halo operations that request neighboring boundary data;
- global operations that declare multi-pass or global-memory requirements.

Operations declare their data and memory requirements. Attribute projection is a core capability: geometric computations request positions without decoding unrelated attributes.

Computation always uses authoritative full-resolution data, never rendering-only previews. CPU execution is the default and primary path; GPU compute is a possible future optimization.

Computed results are classified explicitly as:

- returned to the caller;
- runtime overlays;
- new derived attributes or datasets;
- persisted changes through an export/write policy.

## 6.7 Scene Runtime

The scene runtime owns:

- scene nodes and parent-child relationships;
- transforms and coordinate frames;
- camera and view state;
- visibility and LOD selection;
- mapping between scene objects, datasets, and active working sets.

It produces rendering requests such as "these blocks and attribute columns are needed at these priorities, with these local-frame parameters." It does not create GPU resources.

The WebGPU renderer maintains its own GPU cache and reports residency, eviction, and memory pressure back to the runtime.

---

# 7. Coordinate Systems and Precision

Qoralis distinguishes the following frames:

1. **Source coordinate frame** — the original file's coordinate system and quantization parameters.
2. **Dataset frame** — the NPCF integer grid plus scale/offset.
3. **World frame** — double-precision scene coordinates after transforms.
4. **Render / camera-relative frame** — float coordinates relative to the current floating origin.

Precision contracts:

- **Persistent storage**: int32 grid plus per-axis double scale/offset.
- **CPU computation**: decode to double only when required; retain integer coordinates where possible; geometric operations must not introduce avoidable float error.
- **GPU rendering**: int32 position buffers plus floating-origin float uniforms. Absolute world coordinates are never passed directly to float matrices.
- **Interaction and picking**: selection, measurement, and world-coordinate reporting are resolved in C++ using double/integer arithmetic. GPU data is not the source of truth for measurement.

The render origin may change per frame or per visible block. The stored data does not change when the origin changes.

---

# 8. Rendering Architecture

## 8.1 Production Renderer

Production rendering lives in a TypeScript package and uses Electron's WebGPU implementation.

Renderer responsibilities:

- create and own `GPUDevice`, pipelines, shaders, and bind layouts;
- manage GPU buffers and textures;
- maintain a GPU resource cache with an explicit memory budget;
- receive GPU-ready buffer leases and upload them;
- apply floating-origin uniforms;
- perform draw submission and frame scheduling;
- render UI and interaction overlays;
- report GPU residency and eviction back to the native runtime.

The renderer is allowed to depend on WebGPU and application UI concerns. It is not allowed to parse NPCF files or perform dense point-cloud computation.

## 8.2 C++ Responsibilities for Large-Data GPU Upload

The C++ runtime owns the data-selection and preparation half of the upload path:

```text
visibility / LOD / attribute selection
        │
        ▼
NPCF block and column read (cache-aware, prioritized)
        │
        ▼
column decode + GPU-ready packing
(positions as int32, attributes in their storage layout)
        │
        ▼
typed buffer lease exposed through Node-API
        │
        ▼
renderer TypedArray → WebGPU upload → GPUBuffer
```

C++ decides:

- which blocks and attributes are needed;
- when to load and prefetch them;
- in which order and priority;
- how to pack them for direct upload;
- when data can be released.

WebGPU still performs the actual GPU upload. The architecture does not claim true zero-copy from storage to GPU; it minimizes intermediate copies and avoids CPU-side per-point transformation or reconstruction.

## 8.3 Transfer Contract

The bridge transfers **buffer leases**, not raw pointers:

- a lease contains a typed view of native memory, length, and an ownership token;
- the native side keeps the underlying buffer alive through a reference-counted owner;
- the JS side uploads the data and releases the lease;
- external `ArrayBuffer` finalizers release native ownership if the JS side drops it;
- transfer units are blocks/attribute columns, not individual points;
- metadata (attribute descriptors, block bounds, `LocalFrame` uniforms) travels alongside buffers.

If the native runtime is co-located in the renderer process, buffers can be handed to JS without IPC serialization. If it is hosted out-of-process, the same contract is served by shared memory or transferable buffers; no renderer code should depend on process placement.

## 8.4 GPU Cache and Backpressure

The WebGPU renderer manages GPU residency independently from CPU cache residency:

- GPU buffers are allocated per block/attribute;
- an attribute that is already resident can be rendered by changing shader bindings or pipeline state;
- missing attributes are requested independently;
- the renderer enforces a GPU memory budget and evicts least-needed resources;
- eviction and memory-pressure feedback are reported to the native runtime;
- the runtime stops prefetching or lowers priority under backpressure.

CPU and GPU residency have independent lifetimes. A block may be resident on the GPU while no longer in the CPU cache, or vice versa.

## 8.5 Attribute-Based Rendering and LOD

Visualization modes consume attributes as independent columns (color, classification, elevation, intensity, custom scalars, and so on). Switching visualization mode should not force a full point-cloud rebuild.

LOD is derived:

- root preview appears first;
- internal preview pages refine the visible hierarchy;
- full leaf blocks supply authoritative geometry and attributes;
- rendering LOD never becomes the input to exact computation.

## 8.6 Validation Renderer

An optional native renderer under `tools/` (Vulkan or OpenGL) may be used to validate:

- NPCF format and block decoding;
- int32 position buffers and floating-origin reconstruction;
- attribute column layout;
- GPU upload assumptions.

It is a development and verification tool, not a production path and not a dependency of Qoralis libraries.

---

# 9. Native/JavaScript Integration

## 9.1 API Layers

```text
C++ internal API
    ↓
Stable C API (opaque handles, error codes, buffer views)
    ↓
Node-API binding (object wrapping, async work, TypedArray / ArrayBuffer)
    ↓
TypeScript bridge package
    ↓
WebGPU renderer and Electron application
```

Rules:

- The C ABI does not expose Eigen types, STL containers, C++ templates, exceptions, or unstable internal structs.
- C++ exceptions never cross the C ABI or Node-API boundary; they are converted to status codes.
- Node-API wrappers own a reference to the native object and release it in finalizers.
- Functions that can block or perform heavy work are asynchronous.
- Public APIs expose logical objects, attributes, handles, and views rather than internal storage structures.

## 9.2 Process Model

Electron separates the main process, renderer process, and optional utility processes. The architecture treats process placement as a bridge deployment choice:

- **Co-located mode (initial vertical slice)**: the native runtime is loaded through a narrowly scoped Node-API addon accessible to the renderer (for example through a controlled preload boundary). This gives the shortest path for buffer delivery to WebGPU.
- **Service mode (future/optional)**: the native runtime runs in the main or a utility process. Small control messages use normal IPC; large block transfers use shared memory or transferable buffers.

Regardless of mode:

- renderer application code never includes native headers;
- native code never depends on Electron APIs;
- transfer contracts and lifetimes are identical;
- the bridge is the only place that knows the process layout.

Security-sensitive deployment must keep the exposed native surface small, avoid exposing generic Node capabilities to the page, and prefer structured handle APIs.

## 9.3 Threading and Lifetime Rules

- JS callbacks and promise resolution happen on the JS thread.
- I/O, decoding, and computation run on native worker threads.
- Dataset handles are read-only and shareable; operations that can race on mutable state are synchronized or isolated.
- Inputs to an asynchronous job are retained until completion or cancellation.
- Cancellation is cooperative and idempotent.
- No raw native pointer is ever exposed to JavaScript.

---

# 10. Memory Model

## 10.1 Goals

- Keep active memory bounded and independent of total dataset size.
- Make ownership deterministic across C++, C API, Node-API, and asynchronous jobs.
- Minimize unnecessary copies between storage, CPU working set, and JS buffer transfer.
- Support explicit memory categories and eviction policies.
- Avoid allocator coupling across module/CRT boundaries.

## 10.2 Memory Categories

The memory manager accounts at least the following categories:

- dataset metadata;
- directory and index pages;
- preview pages;
- decoded block cache;
- I/O staging buffers;
- compute working sets;
- bridge/transfer buffers;
- miscellaneous runtime overhead.

Each category can have its own budget. GPU memory is accounted separately by the WebGPU renderer and coordinated through feedback.

## 10.3 Allocators

Allocation is behind an allocator/memory-resource abstraction:

- Start with the system allocator as the default backend.
- Evaluate mimalloc and jemalloc as dedicated backends through benchmarks before selecting a default.
- Do not override process-wide global `operator new`/`delete` or `malloc` inside Electron processes: Chromium, V8, and other native libraries have their own allocators and CRT boundaries.
- A Qoralis buffer must be allocated and freed by the same allocator/module.
- Block allocations are aligned and sized explicitly.
- Arena/monotonic allocation is intentionally low priority and deferred for now; it will be considered later only for clearly scoped transient memory such as per-task scratch buffers.

Allocation statistics are part of the memory manager, not just an allocator feature.

## 10.4 Buffer Ownership

Ownership categories are explicit:

- **Owned** — sole ownership of allocated memory.
- **Borrowed** — temporary non-owning view.
- **Shared** — reference-counted shared ownership.
- **External** — memory owned outside Qoralis, with an explicit deleter/contract.
- **GPU resource** — owned by the renderer backend, never managed by C++ core.

`BufferView` is a non-owning, const-correct view of bytes or typed elements. Ownership never transfers implicitly.

## 10.5 Intrusive Reference Counting

Qoralis uses an intrusive reference-counted smart pointer, `ref_ptr<T>`, backed by a `RefCounted` base:

- the reference count lives inside the object; there is no separate control block allocation;
- `retain()` uses relaxed atomic accounting; `release()` uses acquire/release ordering and destroys on the final release;
- `make_ref<T>()` and explicit adopt/retain operations make ownership transfer unambiguous;
- the last release may happen on any thread; destructors must not depend on thread-local or JS-thread state.

Typical `ref_ptr` users are heavyweight, shared-lifetime objects: datasets, point blocks, buffers, scene nodes, and asynchronous tasks.

Rules:

- Small value types (positions, bounds, schema entries) remain value types.
- Non-owning access uses raw pointers or references; `ref_ptr` is not passed around casually.
- Reference cycles are forbidden by ownership convention: for example, scene parents own children strongly, while child-to-parent links are non-owning. Weak reference support is deferred until a concrete need exists.
- C API handles and Node-API wrappers hold `ref_ptr` references; finalizers release them.
- Cache eviction removes the cache's reference; in-flight jobs keep blocks alive until completion.

## 10.6 Cross-Language Lifetime

- A native buffer exposed to JavaScript is kept alive by the lease/finalizer mechanism.
- The JS side must not hold a view after releasing the lease or receiving an error.
- Asynchronous operations retain all inputs until completion or cancellation.
- Transfer buffers are released after upload completion; the renderer signals completion or drop.

---

# 11. Repository and Code Organization

## 11.1 Target Directory Layout

```text
Qoralis/
├── CMakeLists.txt
├── docs/
│   └── architecture/
│       └── QORALIS_ARCHITECTURE.md
├── qoralis/                        # Native C++ source tree (single include root)
│   ├── CMakeLists.txt
│   ├── core/                       # Foundation: status, version, typed IDs
│   ├── memory/                     # Allocator, Buffer, BufferView, RefCounted/ref_ptr
│   ├── model/                      # Pure point-cloud core model
│   ├── npcf/                       # NPCF storage engine
│   │   └── detail/                 # Private implementation headers/sources
│   ├── runtime/                    # Working set, cache, memory budgets, streaming
│   └── ...                         # math, spatial, compute, scene, adapters as added
├── binding/                        # Future stable native boundaries
│   ├── capi/                       # C ABI; public headers under include/qoralis/capi
│   └── node/                       # Node-API addon
├── packages/                       # TypeScript/JavaScript packages
│   ├── bridge/                     # Typed bridge client and buffer protocol
│   └── webgpu-renderer/            # WebGPU scene renderer
├── apps/                           # Electron applications
├── tools/                          # Conversion, inspection, validation tools
├── tests/
│   ├── CMakeLists.txt
│   ├── unit/<module>/              # Module unit tests (core, memory, model, npcf, runtime)
│   └── integration/                # Cross-module and end-to-end tests
├── benchmarks/
├── third_party/
└── .clang-format
```

Internal module headers and implementation files are co-located:

```text
qoralis/<module>/
├── *.hpp                           # Module headers (included as <qoralis/<module>/...>)
├── *.cpp                           # Module implementation
└── detail/                         # Private implementation headers/sources
```

The repository root is the include root. There is no per-module `include/` directory: internal modules are not independently installable SDKs. A separate `include/` layout is reserved for real public boundaries when they exist, such as the future C ABI under `binding/capi/include/qoralis/capi/`.

Unit tests live under `tests/unit/<module>/` and are registered centrally by `tests/CMakeLists.txt`. Cross-module and end-to-end tests live under `tests/integration/`.

## 11.2 Module Responsibilities and Dependencies

```text
core
 ├── memory
 ├── math
 └── io

model     ← core, memory
npcf      ← core, memory, model, io
spatial   ← core, math, model
runtime   ← core, memory, math, model, npcf, io, spatial
compute   ← core, memory, math, model, runtime
scene     ← core, math, model, runtime, spatial
adapters  ← core, model, npcf, io

binding/capi ← runtime, compute, scene
binding/node ← binding/capi, Node-API

packages/bridge, packages/webgpu-renderer, apps/electron-viewer
    ← Node-API bridge protocol only

tools/validation-viewer ← model, npcf, runtime (+ isolated GPU API)
```

Rules:

- `core` depends on no other Qoralis module.
- `memory` and `math` are foundational and do not depend on geometry or runtime.
- `model` is independent of storage, rendering, and scene.
- `npcf` depends on `model` and `memory`; it must not depend on runtime, scene, compute, or rendering.
- `runtime` coordinates storage, spatial queries, memory, I/O, and tasks; it does not depend on Node-API, Electron, or any GPU API.
- `compute` and `scene` depend on runtime/model interfaces, never on the WebGPU renderer.
- `adapters` depend on model/storage and third-party format libraries; they never manage GPU resources or scene state.
- `binding/capi` wraps stable public interfaces; `binding/node` depends on the C API and Node-API only.
- TypeScript packages communicate with native code solely through the bridge protocol defined by the Node binding.
- `tools/validation-viewer` is the only target allowed to depend on Vulkan/OpenGL, and it is never a dependency of libraries.
- Cross-module includes must follow the dependency direction above. Private headers under a module's `detail/` directory must not be included by another module.

## 11.3 Build Targets

The initial implementation builds a **single `qoralis` static target** containing the core, memory, model, npcf, and runtime modules:

| Target | Kind | Purpose |
|---|---|---|
| `qoralis` | static | Native runtime library aggregating all implemented internal modules |
| `qoralis-capi` | future shared/static | Stable C ABI |
| `qoralis-node` | future shared module | Node-API addon loaded by Electron |
| `qoralis-npcf-cli` | future executable | Conversion/inspection tool |
| `qoralis-validation-viewer` | future executable (optional) | Native validation renderer |

Modules are separated by directory and `qoralis::<module>` namespace rather than by CMake targets at this stage. Separate targets are introduced only for real distribution boundaries, such as the C ABI, the Node-API addon, and tools. This avoids both shared-library and static-library fragmentation.

## 11.4 Coding Conventions

- C++20, CMake, Eigen for internal math.
- Module headers are co-located under `qoralis/<module>/` and included as `<qoralis/<module>/...>`; namespace `qoralis::<module>`.
- Implementation details stay in `detail/` inside the owning module; other modules never include them.
- No Eigen, STL, or template types in the C ABI.
- Google-based clang-format configuration, column limit 120.
- Errors are explicit at API boundaries; internals may use exceptions that are converted before crossing C/Node-API boundaries.
- Every on-disk field has an explicit byte-level definition in the NPCF specification.

## 11.5 Current Implementation Status

- `qoralis/core` contains initial foundation types: `std::error_code`/`std::error_category`-based `ErrorCode`/`Error`/`Status`, `Version`, and strongly typed `Id`/`IdGenerator`.
- `qoralis/memory` contains the initial memory foundation: aligned allocator interface and system allocator, move-only `Buffer` (with explicit clone), const-correct `BufferView`/`ConstBufferView`, and intrusive `RefCounted`/`ref_ptr` with a custom-destroy hook. Weak references remain deferred.
- `qoralis/model` contains the initial pure point-cloud core model: grid encoding, attribute schema/columns, SoA positions backed by `memory::Buffer` with optional allocator injection, point blocks, move-only point cloud container, and floating-origin local frames.
- `qoralis/npcf` contains an initial generic NPCF 0.2 storage engine: explicit schema/header/node/column serialization, memory-bounded external Morton sorting, block/column reader-writer access with attribute projection and selective leaf display reads, previews, paged PointId reverse index, optional LZ4 compression, verification, and atomic publishing.
- `qoralis/runtime` contains the initial out-of-core data runtime: category-based `MemoryManager` budgets, reference-counted `ResidentBlock` accounting, and a thread-safe bounded LRU `BlockCache` with pinning-aware eviction and single-flight block loading.
- All implemented modules are compiled into the single `qoralis` static library target and tested through `tests/unit/<module>/`.
- `build-out/` holds a standalone 0.1 NPCF prototype (format, LAS adapter, CLI, viewer) used as the reference for the production NPCF storage engine.
- NPCF format and storage details are specified in [NPCF.md](NPCF.md).

---

# 12. Development Roadmap

## Phase 0 — Architecture Baseline

- Establish this architecture document and scope.
- Finalize point-cloud core data model.
- Define NPCF core scope and extension policy.

## Phase 1 — Foundation and Core Model

- Implement `qoralis/core`, `qoralis/memory`, and `qoralis/math` foundations.
- Implement allocator abstraction, buffer ownership, and `ref_ptr`.
- Finalize and test `qoralis/model`.

## Phase 2 — NPCF Storage Engine

- Extract the pure point-cloud core from the `build-out` prototype.
- Make the attribute schema generic and independent of LAS point formats.
- Implement reader, writer, random column/block access, previews, reverse index, checksums, compression, and integrity verification.
- Keep LAS/LAZ mapping in an adapter.

## Phase 3 — Out-of-Core Runtime

- Implement dataset handles and lightweight open.
- Implement block cache, memory manager, I/O scheduler, and memory budgets.
- Implement spatial queries, selection, asynchronous loading, cancellation, and prefetching.
- Define CPU/GPU residency state coordination interfaces.

## Phase 4 — Compute and Scene Runtime

- Implement compute engine access patterns: streaming, block, halo, global.
- Implement attribute projection and query planning.
- Implement scene nodes, transforms, camera, visibility, and LOD requests.
- Provide the first dense point-cloud operations and benchmarks.

## Phase 5 — Bridge and Electron WebGPU Vertical Slice

- Implement stable C API and Node-API addon.
- Implement typed buffer leases and async/cancellation protocol.
- Implement the TypeScript WebGPU renderer and GPU cache.
- Implement reference Electron application.
- Validate int32 grid + floating-origin rendering and attribute switching.

## Phase 6 — Ecosystem and Performance

- Implement format adapters and CLI tools.
- Implement optional validation renderer.
- Tune allocator backends and streaming policies with measured data.
- Add broader compute operations and ecosystem bindings.
- Revisit deferred items: E57 auxiliary extensions, GPU compute, additional geometry types.

---

# 13. Validation and Benchmarks

Performance and capacity claims must be backed by reproducible benchmarks that record hardware, storage, software versions, compiler, build configuration, and dataset characteristics.

## 13.1 First Vertical Slice Acceptance

```text
LAS/LAZ
   │ adapter
   ▼
NPCF file
   │ lightweight open
   ▼
Qoralis C++ runtime
   ├── root preview → WebGPU
   ├── on-demand block streaming
   └── dense computation with a memory cap
```

The slice must demonstrate:

- opening does not load the full dataset;
- rendering starts from a preview and streams visible blocks;
- dense computation reads authoritative full-resolution data;
- peak memory stays within the configured budget;
- results and coordinates remain precise under large world coordinates.

## 13.2 Benchmark Categories

- **Storage/open**: open latency, metadata bytes read, random block latency, attribute-only read throughput, compression throughput, integrity verification.
- **Memory**: peak CPU memory, cache hit/eviction rates, working-set behavior under multiple clouds and concurrent operations.
- **Transfer/upload**: bytes delivered to renderer, upload latency and throughput, buffer lifetime and release behavior.
- **Rendering**: first visible frame latency, frame time, LOD completion, attribute switching latency, camera responsiveness.
- **Computation**: streaming throughput, spatial query latency, neighborhood throughput, multithread scaling, CPU memory usage.
- **Scale**: datasets larger than RAM and VRAM, multiple clouds, large coordinate ranges, attribute-heavy clouds, concurrent rendering and computation.

A representative stress scenario is multiple large point clouds whose combined size substantially exceeds available RAM, while maintaining bounded memory consumption and usable interactive access.

---

# 14. Deferred Decisions

The following items are intentionally deferred and must not block the initial vertical slice:

- **Allocator backend**: choose between mimalloc, jemalloc, and platform allocators after benchmark evidence.
- **Arena/monotonic allocation**: later optimization for bounded transient scratch memory.
- **Weak intrusive references**: add only if scene/resource ownership requires them.
- **Out-of-process native runtime**: keep the bridge contract compatible; choose deployment after measuring IPC and memory behavior.
- **E57 auxiliary data**: define extension payload types after the point-cloud core is stable.
- **Float position encoding**: only if future sources cannot be represented safely by an integer grid.
- **GPU compute**: later optimization through WebGPU or another backend.
- **Mesh and Gaussian Splat**: future geometry types with shared runtime infrastructure but independent internal layouts.
- **Generic preview attributes**: preview payload refinement based on rendering attribute-switching requirements.

---

*Qoralis — Native Performance. Web-Native Freedom.*
