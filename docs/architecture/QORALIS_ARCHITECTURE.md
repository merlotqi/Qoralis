# Qoralis — Architecture Design

**Project:** Qoralis  
**Document:** QORALIS_ARCHITECTURE.md  
**Version:** 0.1.0  
**Status:** Initial Architecture Proposal

---

# 1. Project Overview

## 1.1 Project Vision

Qoralis is an open, native-first 3D runtime designed for high-performance spatial computing and modern web rendering.

The project aims to build a native 3D computing and rendering infrastructure for the modern web technology ecosystem.

Qoralis does not use a traditional Desktop 3D Application as its architectural foundation. Instead, it adopts a hybrid architecture of Native Core + Web Rendering.

Core objectives:

- Build a high-performance native computation core in C++.
- Provide Node.js native bindings via Node-API.
- Use WebGL2 and WebGPU as rendering backends.
- Adopt efficient memory management and data exchange mechanisms.
- Target large-scale point clouds, GIS, 3D geometry, and spatial data processing.
- Provide an extensible cross-platform runtime.

Qoralis does not depend on CloudCompare's application architecture, nor does it inherit its Qt Desktop Renderer design.

CloudCompare may serve as a reference source for algorithms and technical implementations, but it is not the architectural foundation of Qoralis.

## 1.2 Core Principles

Qoralis follows these design principles:

1. Native-first: Compute-intensive tasks are preferentially executed by native code.
2. Renderer-independent: The data model does not depend on any specific rendering backend.
3. Semantic-first: Data attributes are organized as complete semantic units.
4. SoA-first: Data storage preferentially adopts Structure of Arrays.
5. GPU-oriented: Data structures and resource management fully consider GPU consumption patterns.
6. Zero-copy-oriented: Minimize data copying between CPU, Native, and JavaScript.
7. Modular Architecture: Modules have clear responsibilities and dependency boundaries.
8. Backend-independent: Rendering backends can be independently replaced and extended.

---

# 2. Technology Stack

| Layer | Technology |
|---|---|
| Core Language | C++ |
| Build System | CMake |
| Linear Algebra | Eigen |
| Native Interface | C API |
| Node Binding | Node-API / node-addon-api |
| JavaScript | TypeScript |
| Runtime Host | Node.js / Electron |
| Rendering Backend | WebGL2 / WebGPU |
| GPU Compute | WebGPU |
| Memory Exchange | Native Buffer / External ArrayBuffer |
| Testing | C++ Unit Tests / Integration Tests |

## 2.1 Eigen

Eigen is the default linear algebra foundation library for Qoralis.

Primary uses:

- Vector and Matrix
- Quaternion
- Affine Transformation
- Matrix Decomposition
- Geometry Computation

Eigen types should not be directly exposed in the public C ABI.

Public interfaces use stable data structures, pointers, lengths, and handles.

Eigen is primarily used for internal computation, accessing external memory through mechanisms such as Eigen::Map and Eigen::Ref.

## 2.2 C API and Node-API

The two must be strictly separated.

C API:

- Provides a stable cross-language interface.
- Manages Native object lifetimes.
- Provides data access and computation interfaces.
- Does not depend on Node.js.

Node-API:

- Provides Node.js adaptation.
- Manages the relationship between JavaScript objects and Native objects.
- Provides TypedArray and External ArrayBuffer.
- Coordinates memory lifetime between JavaScript and Native.

Node Binding should not determine the internal data structures of the Native Core.

---

# 3. Overall Architecture

Qoralis adopts a layered modular architecture.

```text
Qoralis
│
├── Foundation
│   ├── qoralis-core
│   ├── qoralis-math
│   └── qoralis-memory
│
├── Data & Geometry
│   ├── qoralis-geometry
│   ├── qoralis-spatial
│   └── qoralis-io
│
├── Scene & Rendering
│   ├── qoralis-scene
│   ├── qoralis-renderer
│   ├── qoralis-webgl2
│   └── qoralis-webgpu
│
├── Runtime
│   └── qoralis-runtime
│
└── Integration
    ├── qoralis-capi
    └── qoralis-node
```

Cross-cutting foundational systems:

- Streaming System
- Task System
- Resource System

These systems may initially be implemented as internal subsystems of the Runtime, with decisions about splitting them into independent modules made after they mature.

---

# 4. Module Specifications

## 4.1 qoralis-core

Foundation module.

Responsibilities:

- Fundamental Types
- Error Handling
- Logging
- ID Management
- Common Interfaces
- Version Information
- Platform Abstraction

Must not depend on Geometry, Renderer, Node.js, or any specific GPU API.

## 4.2 qoralis-math

Mathematics foundation module.

Responsibilities:

- Vector
- Matrix
- Quaternion
- Transform
- Bounding Volume
- Coordinate Transformation

Depends on Eigen.

Provides Qoralis's own mathematical semantic interfaces, avoiding Eigen types becoming part of the public ABI.

## 4.3 qoralis-memory

Memory management module.

This is one of the core infrastructure components of Qoralis.

Responsibilities:

- Native Memory Allocation
- Buffer Management
- Memory Alignment
- Buffer Ownership
- Reference Counting
- External Memory Mapping
- Shared Memory
- Memory Pool

Design goal:

Enable the same Native data to be used by different modules with clear ownership and access rules.

Must distinguish:

- Owned Buffer
- Borrowed Buffer
- Shared Buffer
- External Buffer
- GPU Resource

Special note:

CPU zero-copy does not equal GPU zero-copy.

NativeBuffer and WebGPU GPUBuffer belong to different memory domains; it cannot be assumed that they can directly share physical memory.

## 4.4 qoralis-geometry

Geometry data module.

Responsibilities:

- PointCloud
- Mesh
- Polyline
- Triangle
- Geometry Attributes
- Bounding Information
- Geometry Operations

Geometry does not depend on Renderer.

Geometry data objects only describe data and its semantics; they are not responsible for GPU resource management.

### Attribute Model

Adopts Semantic-first design.

Typical attributes:

| Attribute | Components | Type |
|---|---:|---|
| Position | 3 | Float32 |
| Normal | 3 | Float32 |
| Color | 4 | UInt8 |
| Rotation | 4 | Float32 |
| TexCoord | 2 | Float32 |
| Intensity | 1 | Float32 |

XYZ, RGBA, Quaternion, etc. are provided externally as complete semantic attributes.

Users are not required to manage X, Y, Z components separately.

Example:

```cpp
struct Position3f {
    float x;
    float y;
    float z;
};

struct Color4u8 {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
};

struct Quaternionf {
    float x;
    float y;
    float z;
    float w;
};
```

The above structures are used for semantic expression and do not imply that the underlying storage must use AoS.

### Storage Strategy

Defaults to SoA (Structure of Arrays).

```text
Position:
    X[]
    Y[]
    Z[]

Color:
    R[]
    G[]
    B[]
    A[]

Rotation:
    X[]
    Y[]
    Z[]
    W[]
```

Physical storage at the lower level is separated from semantic attributes at the upper level.

Future extensions supported:

- SoA
- AoS
- AoSoA
- Interleaved GPU Buffer

Phase 1 prioritizes implementing SoA; it is not necessary to support all storage strategies at once.

## 4.5 qoralis-spatial

Spatial data and spatial indexing module.

Responsibilities:

- KD-Tree
- Octree
- BVH
- Spatial Query
- Frustum Culling
- Spatial Partitioning
- LOD Support

Spatial indexing should not depend on any specific Renderer.

Geometry should be handled through a unified data access interface.

## 4.6 qoralis-io

Data input/output module.

Phase 1 focus:

- LAS
- LAZ
- PLY
- OBJ

Future extensions:

- COPC
- E57
- GeoTIFF
- Other spatial data formats

Data reading should support:

- Streaming
- Asynchronous Loading
- Partial Loading
- Chunk Loading
- Cancellation
- Metadata Reading

File format parsing and Geometry internal storage are mutually independent.

## 4.7 qoralis-scene

Scene management module.

Responsibilities:

- Scene
- Scene Node
- Camera
- Transform Hierarchy
- Visibility
- Scene Traversal
- Object Management

Scene manages logical objects and spatial relationships.

Scene does not directly manage WebGL or WebGPU resources.

## 4.8 qoralis-renderer

Rendering abstraction module.

Responsibilities:

- Renderer Interface
- Render Pipeline Abstraction
- Render Submission
- GPU Resource Interface
- Shader Abstraction
- Render State
- Draw Command

Renderer does not depend on specific business data formats.

Obtains rendering data through the data interfaces provided by Geometry.

Rendering backends:

```text
qoralis-renderer
    │
    ├── qoralis-webgl2
    │
    └── qoralis-webgpu
```

WebGL2 and WebGPU have independent implementations.

Special mechanisms of a particular backend must not leak into the public Renderer API.

## 4.9 qoralis-webgl2

WebGL2 Backend.

Responsibilities:

- WebGL2 Context
- Vertex Buffer
- Index Buffer
- Shader Program
- Texture
- Draw Submission
- Resource Lifecycle

Serves as the primary rendering validation backend in Phase 1.

## 4.10 qoralis-webgpu

WebGPU Backend.

Responsibilities:

- GPUDevice
- GPUBuffer
- GPUTexture
- Compute Pipeline
- Render Pipeline
- Bind Group
- GPU Resource Lifecycle

Key exploration areas:

- GPU Compute
- GPU-driven LOD
- GPU Culling
- Large-scale Point Rendering
- Asynchronous Resource Management

WebGPU is not merely a replacement for WebGL; it should also assume the responsibilities of next-generation GPU computing.

## 4.11 qoralis-runtime

Runtime module.

Responsibilities:

- Engine Initialization
- Module Lifecycle
- Task Scheduling
- Resource Coordination
- Streaming Coordination
- Runtime Configuration

Responsible for coordinating modules without reimplementing their business functionality.

## 4.12 qoralis-capi

C ABI module.

Responsibilities:

- Public C API
- Object Handles
- Native Object Lifecycle
- Buffer Access
- Error Codes
- Versioned Interfaces

Requirements:

- Do not expose C++ template types.
- Do not expose Eigen types.
- Do not expose STL containers.
- Do not depend on Node.js.
- Clearly define ownership and release rules.
- Maintain ABI stability as much as possible.

## 4.13 qoralis-node

Node.js Binding module.

Responsibilities:

- Node-API
- Native Object Wrapping
- TypedArray
- External ArrayBuffer
- Native Memory Finalization
- Async Operations

Prefer Node-API and avoid depending on V8 private interfaces.

---

# 5. Coordinate System and Precision

This is a critical foundational design for Qoralis targeting GIS and large-scale spatial data.

## 5.1 Global Coordinate

Global coordinates use Float64.

Used for:

- Raw data coordinates
- CRS transformation
- Dataset positioning
- World coordinate localization

## 5.2 Local Coordinate

Local coordinates use Float32.

Used for:

- Geometry storage
- Point cloud attributes
- GPU vertex data
- Local geometry computation

Adopts:

```text
Global Position = Local Position + Origin
```

Where:

- Origin uses Float64.
- Local Position uses Float32.

## 5.3 Coordinate Frame

Must clearly distinguish:

1. Source Coordinate System
2. Dataset Coordinate Frame
3. World Coordinate Frame
4. Render Coordinate Frame
5. Camera-relative Coordinate Frame

CRS and local Origin are distinct concepts and must not be conflated.

## 5.4 Camera-relative Rendering

For large-coordinate data, the CPU side uses Float64 computation:

```text
Relative Origin = Dataset Origin - Camera Origin
```

Then converts relative coordinates to Float32 for transmission to the GPU.

In the shader:

```glsl
vec3 relativePosition =
    localPosition + datasetRelativeOrigin;
```

Avoid directly converting large-value global coordinates to Float32 for GPU computation.

## 5.5 Coordinate Scale

The concept of Scale must be preserved, but it must be clearly defined whether it represents unit conversion, local scaling, or other transformations.

A single Scale field must not simultaneously serve different purposes such as CRS transformation, model scaling, and precision compensation.

---

# 6. Memory and Data Flow

One of Qoralis's core technical goals is to reduce data copying.

Target data flow:

```text
LAS / LAZ
    │
    ▼
Native IO
    │
    ▼
Native Geometry
    │
    ▼
Native Memory Buffer
    │
    ├─────────────► C++ Algorithms
    │
    ▼
C API
    │
    ▼
Node-API
    │
    ▼
TypedArray / External ArrayBuffer
    │
    ▼
WebGL2 / WebGPU Upload
    │
    ▼
GPU Resources
```

Design requirements:

1. Minimize Native internal data copying.
2. Support Native Buffer mapping.
3. Clearly define Buffer ownership.
4. Clearly define Buffer lifetime.
5. Avoid JavaScript objects becoming the sole owner of Native data.
6. Support Buffer lifetime management during asynchronous tasks.
7. Distinguish between CPU Memory and GPU Memory.

Future research directions:

- NativeBuffer
- Shared Memory
- GPU Buffer Sharing
- WebGPU External Memory Integration

All cross-language data interfaces must clearly define thread safety rules.

---

# 7. Cross-cutting Systems

## 7.1 Streaming System

Responsible for streaming loading of large-scale spatial data.

Includes:

- Chunk Management
- LOD Management
- Asynchronous Loading
- Cache
- Request Priority
- Cancellation
- Partial Data Loading

## 7.2 Task System

Responsible for asynchronous tasks and parallel computation.

Includes:

- Thread Pool
- Job Queue
- Task Dependency
- CPU Task
- GPU Task Coordination

CPU Tasks and GPU Tasks use different execution mechanisms but can share task scheduling abstractions.

## 7.3 Resource System

Responsible for resource lifetimes.

Includes:

- Resource Registry
- Resource Reference
- Resource Cache
- Resource Eviction
- GPU Resource Management
- Device Loss Recovery

Renderer is responsible for specific GPU resource operations; Resource System is responsible for cross-module resource coordination.

---

# 8. Dependency Rules

Module dependencies must follow clear directions.

```text
core
 ↑
 ├── math
 └── memory
       │
       ▼
   geometry
       │
       ▼
    spatial

geometry ───────► scene
scene ──────────► renderer
renderer ───────► backend implementations

runtime ────────► module interfaces

capi ───────────► public native interfaces
node ───────────► capi
```

The above represents conceptual dependency relationships; specific dependencies should be isolated through interfaces.

Constraints:

1. Core does not depend on any business module.
2. Geometry does not depend on Renderer.
3. Spatial does not depend on any specific rendering backend.
4. Scene does not directly manage GPU resources.
5. Renderer does not depend on Node.js.
6. C API does not depend on Node.js.
7. Node Binding does not determine the Native data model.
8. WebGL2 and WebGPU do not depend on each other.
9. Modules must not form circular dependencies.

---

# 9. Repository Structure

Adopts Monorepo.

```text
qoralis/
│
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── LICENSE
├── CONTRIBUTING.md
│
├── modules/
│   ├── core/
│   ├── math/
│   ├── memory/
│   ├── geometry/
│   ├── spatial/
│   ├── io/
│   ├── scene/
│   ├── renderer/
│   └── runtime/
│
├── backends/
│   ├── webgl2/
│   └── webgpu/
│
├── bindings/
│   ├── capi/
│   └── node/
│
├── tests/
│   ├── unit/
│   ├── integration/
│   └── benchmarks/
│
├── examples/
│   ├── native/
│   └── electron/
│
├── third_party/
│
└── docs/
    ├── architecture/
    ├── design/
    └── api/
```

Module directories can be built and tested independently, but in Phase 1 it is not necessary to implement all modules as separate dynamic libraries.

---

# 10. Development Roadmap

## Phase 0 — Architecture Foundation

Goal: Establish the project foundation.

- CMake Project
- Repository Structure
- Coding Standards
- Dependency Management
- CI
- Architecture Documentation

## Phase 1 — Foundation

Implement:

- qoralis-core
- qoralis-math
- qoralis-memory

Focus:

- Eigen Integration
- SoA Storage Foundation
- Buffer Ownership
- Coordinate Frame
- Basic Math Types

## Phase 2 — Geometry and Spatial

Implement:

- qoralis-geometry
- qoralis-spatial
- qoralis-io

Focus:

- PointCloud
- Attribute System
- LAS Loading
- Spatial Index
- Bounding Volume
- Local Coordinate System

## Phase 3 — Native Integration

Implement:

- qoralis-capi
- qoralis-node

Focus:

- Stable C ABI
- N-API
- External ArrayBuffer
- TypedArray
- Native Memory Lifecycle

## Phase 4 — Rendering

Implement:

- qoralis-scene
- qoralis-renderer
- qoralis-webgl2

Focus:

- Scene Management
- Camera
- Geometry Upload
- Point Cloud Rendering
- LOD Prototype

## Phase 5 — WebGPU

Implement:

- qoralis-webgpu
- GPU Resource Management
- GPU Compute
- GPU-driven Rendering
- Advanced Streaming

---

# 11. Initial Milestone

Phase 1 does not aim for a complete 3D Engine.

The first priority is to complete an end-to-end demo that proves the architectural correctness.

Target flow:

```text
LAS File
   │
   ▼
Qoralis Native IO
   │
   ▼
PointCloud Geometry
   │
   ▼
SoA Attribute Storage
   │
   ▼
Native Buffer
   │
   ▼
C API
   │
   ▼
Node-API
   │
   ▼
Electron
   │
   ▼
WebGL2
   │
   ▼
Rendered Point Cloud
```

Acceptance criteria:

- Can load real LAS files.
- Supports Float64 Origin + Float32 Local Position.
- Position and Color use semantic attribute interfaces.
- Uses SoA at the underlying level.
- C++ can directly access and process Native Buffers.
- Node.js can access corresponding TypedArrays.
- Can complete point cloud rendering in Electron.
- Can independently test the Native Core.
- Does not depend on Qt.

---

# 12. Open Design Decisions

The following questions should not be prematurely finalized in the initial phase.

1. Should Geometry support multiple physical storage layouts?
2. Should Attributes support dynamic addition and removal?
3. Should ECS be introduced as the internal implementation of Scene?
4. Does the Streaming System need to be an independent module?
5. Is GPU-driven LOD needed?
6. Should multiple GPU Devices be supported?
7. Is an independent Rust Runtime or Rust extension needed?
8. Should a custom Shader Language be adopted?
9. Should future exploration be conducted on sharing GPU resources between WebGPU and Node Native?

These questions should be decided through prototypes and benchmarks, rather than prematurely increasing architectural complexity.

---

# 13. Final Architectural Direction

Qoralis's long-term goal is not to reimplement CloudCompare, nor is it simply to add a C++ plugin to Three.js.

What it aims to establish is a:

**Native-first, Data-oriented, GPU-oriented 3D Runtime.**

Core technical路线:

- C++ Native Computation
- Eigen-based Mathematics
- SoA-first Geometry
- Float64 Global Origin
- Float32 Local Coordinates
- Native Memory Management
- Stable C API
- Node-API Integration
- WebGL2 / WebGPU Rendering

Most important architectural principles:

**Data is independent of Rendering.**

**Memory is a first-class architectural component.**

**Native computation and Web rendering are independent but interoperable systems.**

Qoralis should possess its own data model, memory model, scene model, and rendering abstraction, rather than inheriting the historical architecture of a Desktop 3D Application.

---

*Qoralis — Native Performance. Web-Native Freedom.*
