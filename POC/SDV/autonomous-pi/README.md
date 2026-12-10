# Autonomous Pi

A layered, modular autonomous-driving prototype targeting Raspberry Pi. The project separates camera input, computer-vision perception, inter-process communication (IPC), and motion-control logic into independent components and processes.

The current development setup uses **WSL2 Ubuntu 22.04 (x86_64)** and an MP4 video source for hardware-free testing. The intended target platform is a **Raspberry Pi** with a CSI-2 camera and I²C-connected actuator hardware.

> **Project status:** The video-file hardware abstraction is the current input implementation. Raspberry Pi camera and PCA9685 actuator implementations are planned next steps. Do not connect this prototype to a real vehicle or use it for safety-critical operation.

## Contents

- [Overview](#overview)
- [Architecture](#architecture)
- [Data flow](#data-flow)
- [Project structure](#project-structure)
- [Main components](#main-components)
- [IPC contract](#ipc-contract)
- [Build dependencies](#build-dependencies)
- [Build and run](#build-and-run)
- [Current development setup and target hardware](#current-development-setup-and-target-hardware)
- [Development roadmap](#development-roadmap)
- [Limitations and safety](#limitations-and-safety)

## Overview

The application is organized into five logical layers:

1. **OS, kernel and physical hardware** – Linux, device nodes and the physical target platform.
2. **Hardware Abstraction Layer (HAL)** – a common frame-source interface that keeps perception independent of the physical camera.
3. **Perception and AI inference** – lane tracking with OpenCV and object detection using YOLOv8n through ncnn.
4. **IPC and middleware abstraction** – D-Bus interfaces and generated C++ wrappers, using `sdbus-c++`.
5. **Application and motion control** – a separate control process that consumes perception updates, runs a PID steering controller, and handles obstacle-stop and failsafe states.

The design aims to keep the perception and control processes independently buildable and maintainable, with a defined D-Bus contract between them.

## Architecture

```text
                  LAYER 5: APPLICATION & MOTION CONTROL
                  -------------------------------------
                  control_daemon
                  - 50 Hz control loop
                  - State machine:
                    LANE_FOLLOW -> OBSTACLE_STOP -> FAILSAFE
                  - PID steering controller (Kp, Ki, Kd)
                  - 150 ms watchdog timer
                              ^
                              |
                         D-Bus IPC
                              |
                  LAYER 4: IPC & MIDDLEWARE
                  -------------------------
                  org.autonomy.Perception.xml
                  - D-Bus interface contract
                  - PerceptionAdaptor.h (server)
                  - PerceptionProxy.h (client)
                  - sdbus-c++ / sd-bus
                              ^
                              |
                    In-memory telemetry structs
                              |
                  LAYER 3: PERCEPTION & AI
                  -----------------------
                  perception_daemon
                  - Lane tracking thread: 30 Hz
                  - Object detection thread: asynchronous
                  - OpenCV lane pipeline
                  - ncnn YOLOv8n inference
                              ^
                              |
                       640 x 480 BGR frames
                              |
                  LAYER 2: HARDWARE ABSTRACTION
                  -----------------------------
                  IFrameSource interface
                  - Current: VideoFileSource (.mp4)
                  - Planned: LibcameraSource (CSI camera)
                              ^
                              |
                    Kernel device nodes / file I/O
                              |
                  LAYER 1: OS & HARDWARE
                  ----------------------
                  Current: WSL2 Ubuntu 22.04, x86_64
                  Target: Raspberry Pi, ARM NEON,
                          CSI-2 camera, /dev/i2c-1
```

### Process model

The workspace defines two independent executable processes:

- `perception_daemon` – obtains frames, runs lane tracking and object detection, and publishes perception information over D-Bus.
- `control_daemon` – subscribes to perception information and runs the motion-control state machine and 50 Hz control loop.

This process separation reduces direct dependencies between perception and control. The D-Bus interface is the boundary between them.

## Data flow

1. `VideoFileSource` reads frames from `videos/road_test.mp4` through the `IFrameSource` abstraction.
2. Frames are provided to the perception layer as **640 × 480 BGR `cv::Mat`** images.
3. The lane-tracking thread runs at **30 Hz**. Its documented pipeline is grayscale conversion, blur, Canny edge detection and Hough-line processing.
4. The object-detection thread runs asynchronously. It uses the ncnn YOLOv8n model and OpenCV NMS post-processing.
5. The perception process publishes results through the D-Bus interface.
6. `control_daemon` receives perception updates and executes its **50 Hz** control loop.
7. The control state machine includes `LANE_FOLLOW`, `OBSTACLE_STOP` and `FAILSAFE`. A **150 ms watchdog timer** is specified for failsafe monitoring.

The architecture document identifies these rates and states; detailed scheduling, thresholds, PID tuning values and watchdog recovery behavior are not specified in the supplied project documents.

## Project structure

```text
autonomous-pi/
├── CMakeLists.txt
├── latest_debug.jpg
├── interfaces/
│   └── org.autonomy.Perception.xml
├── models/
│   ├── yolov8n.param
│   └── yolov8n.bin
├── videos/
│   └── road_test.mp4
├── src/
│   ├── generated/
│   │   ├── PerceptionAdaptor.h
│   │   └── PerceptionProxy.h
│   ├── hal/
│   │   ├── IFrameSource.hpp
│   │   └── VideoFileSource.hpp
│   ├── perception/
│   │   ├── LaneTracker.hpp
│   │   ├── ObjectDetector.hpp
│   │   └── perception_main.cpp
│   └── control/
│       └── control_main.cpp
├── third_party/
│   ├── sdbus-cpp/
│   └── ncnn/
└── build/
    ├── perception_daemon
    └── control_daemon
```

### Directory guide

| Path | Responsibility |
|---|---|
| `interfaces/` | D-Bus introspection XML contract |
| `models/` | Quantized YOLOv8n ncnn model files |
| `videos/` | Offline video input for hardware-free testing |
| `src/hal/` | Frame-source abstraction and video-file implementation |
| `src/perception/` | Lane tracking, object detection and perception daemon |
| `src/control/` | D-Bus subscriber, control loop and failsafe state machine |
| `src/generated/` | Generated D-Bus adaptor and proxy headers |
| `third_party/` | External C++ dependencies built from source |
| `build/` | Generated build artifacts and executables |

`latest_debug.jpg` is documented as a live annotated output frame containing lane lines and YOLO bounding boxes.

## Main components

### Hardware abstraction layer

- `IFrameSource.hpp` defines the abstract frame-source interface, including `open` and `readFrame`.
- `VideoFileSource.hpp` implements the interface using an MP4 file.
- The planned Raspberry Pi implementation is `LibcameraSource` for a CSI camera.
- A `Pca9685Actuator` using I²C is also listed as upcoming hardware abstraction work.

The interface is intended to let the perception code use a common frame-source API without depending directly on a particular camera implementation.

### Lane tracking

`LaneTracker.hpp` contains the documented classical computer-vision lane pipeline:

```text
Input frame
   |
Grayscale conversion
   |
Blur
   |
Canny edge detection
   |
Hough line detection
   |
Lane information
```

The lane-tracking thread is specified to run at 30 Hz.

### Object detection

`ObjectDetector.hpp` uses:

- YOLOv8n model files in ncnn format.
- ncnn for neural-network inference.
- OpenCV NMS post-processing to filter overlapping detections.
- A 320 × 320 model input, as documented in the workspace file tree.

Object detection runs asynchronously relative to the lane-tracking thread.

### Motion control

`control_main.cpp` implements the control-side process described in the architecture:

- D-Bus subscription to perception updates.
- 50 Hz control loop.
- PID steering controller with `Kp`, `Ki` and `Kd` terms.
- State machine with `LANE_FOLLOW`, `OBSTACLE_STOP` and `FAILSAFE`.
- 150 ms watchdog timer.

The supplied documents do not specify the final actuator output implementation or the numerical PID gains.

## IPC contract

The D-Bus interface definition is located at:

```text
interfaces/org.autonomy.Perception.xml
```

The project uses `sdbus-c++`, which wraps Linux `sd-bus`. Generated C++ wrappers are located in `src/generated/`:

- `PerceptionAdaptor.h` – server-side adaptor.
- `PerceptionProxy.h` – client-side proxy.

The architecture document lists these D-Bus members:

| Member | Purpose indicated by its name/signature |
|---|---|
| `LaneUpdated(offset, curvature, conf)` | Publishes lane offset, curvature and confidence |
| `ObjectsDetected(array<iddddd>)` | Publishes an array of detected-object records |
| `SetPipelineState(bool)` | Sets a pipeline state using a Boolean argument |

The exact D-Bus method/signal direction, argument names, units and semantics should be taken from `org.autonomy.Perception.xml`. The table above reflects the supplied architecture summary, not a replacement for the XML contract.

The generated headers should be regenerated from the XML contract when the interface changes, using the project's configured `sdbus-c++-xml2cpp` workflow.

## Build dependencies

The supplied workspace identifies these main build components:

- C++20 toolchain.
- CMake.
- OpenCV.
- `sdbus-c++` (and its Linux `sd-bus` dependency).
- ncnn.
- Ninja build artifacts are present in the documented `build/` directory.

The project documents show these dependencies and the top-level `CMakeLists.txt`, but do not provide the exact package installation commands, CMake options, or complete build command sequence. Use the dependency versions and configuration declared in the repository's `CMakeLists.txt` and third-party build setup.

## Build and run

The documented output executables are:

```text
build/perception_daemon
build/control_daemon
```

The two processes are intended to run independently and communicate through D-Bus.

A typical development workflow is:

1. Install the dependencies required by `CMakeLists.txt`.
2. Configure the CMake project.
3. Build the project.
4. Ensure the D-Bus environment required by the application is available.
5. Start `perception_daemon` with the configured video input.
6. Start `control_daemon` and verify that it receives the D-Bus updates.

**Note:** The supplied project documents do not specify the exact CMake configure/build commands, command-line arguments, D-Bus bus name, service activation configuration, or process startup scripts. Check the source code and `CMakeLists.txt` before treating any command sequence as definitive.

## Current development setup and target hardware

| Area | Current / planned configuration |
|---|---|
| Development host | WSL2 Ubuntu 22.04 |
| Development CPU architecture | x86_64 |
| Current frame input | MP4 video through `VideoFileSource` |
| Target board | Raspberry Pi |
| Target CPU capability noted | ARM NEON |
| Planned camera | CSI-2 camera through libcamera |
| Planned I²C device | `/dev/i2c-1` |
| Planned actuator interface | PCA9685 over I²C |

The current video-file input supports offline development without requiring the physical camera hardware. The Raspberry Pi-specific camera and actuator classes are identified as upcoming work, not as completed implementations.

## Development roadmap

Based on the supplied architecture and workspace documents, the next hardware-integration work is:

1. Implement `LibcameraSource` behind the existing `IFrameSource` interface.
2. Validate camera capture and frame format on the Raspberry Pi.
3. Implement `Pca9685Actuator` for the planned I²C actuator interface.
4. Validate the perception-to-control D-Bus contract on the target board.
5. Measure lane-tracking, object-detection and control-loop timing on the Raspberry Pi.
6. Validate watchdog behavior, state transitions and fault handling before any hardware actuation tests.

These are suggested next steps derived from the components marked as upcoming in the supplied documents; they are not claims that the work is already complete.

## Limitations and safety

- This repository describes a development prototype, not a production autonomous-driving system.
- The supplied documents identify video-file input as the current implementation and Raspberry Pi camera/actuator support as upcoming.
- No safety certification, functional-safety process, ASIL rating, road validation, or production readiness is established by the supplied project documents.
- A watchdog timer and failsafe state name alone do not establish that the system is safe.
- Test with recorded video and simulated or disconnected actuators first. Do not test on public roads or connect unvalidated control outputs to a real vehicle.
- Before hardware testing, independently verify actuator limits, emergency-stop behavior, timing, failure handling and electrical safety.

## License

No license information was included in the supplied project documents. Add a `LICENSE` file and update this section before distributing or accepting contributions to the repository.
