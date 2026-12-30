# Roadmap

ECScope had a lot of code that never worked or that no program used. It was removed so that what stays can be built and tested. This page says what those parts were for, what was good in them and what they would need, for anyone who wants to take one up.

It is not a plan. Nobody has promised any of this, and the order means nothing. The [README](../README.md) says what works today.

## How to get it back

Everything is in the tag `archive/pre-cleanup`:

```sh
# Read a file
git show archive/pre-cleanup:src/physics/math3d.hpp

# Bring folders back
git checkout archive/pre-cleanup -- include/ecscope/networking src/networking

# List all that has been removed since then
git diff --no-renames --diff-filter=D --name-only archive/pre-cleanup main
```

Do not expect it to compile. The headers of the core library were missing at that tag, and most files have more errors after that one. What this page says of each part comes from reading its code in December 2026 and, where it could be made to compile, from running it.

## Parts that someone could take up

### Networking

- **What it was for.** To keep the same entities in several computers. One of them decides what happens to an entity and sends the changes. The others apply them, and guess the next ones while they wait.
- **What is worth keeping.** How it is divided. `include/ecscope/networking/udp_socket.hpp` is for moving bytes, `include/ecscope/networking/network_protocol.hpp` for numbering the packets and repeating the ones that get lost, and `include/ecscope/networking/entity_replication.hpp` for turning the changes of the components into messages.
- **Why it did not work.** It sends nothing. `send_packet()` counts the packet, says that it went well and leaves the sending for later. A test program sent 1,000 messages, all of them were accepted, and it made no network call. It also believes what arrives: four fragments of one byte, each one announcing a very long message, made it reserve 1 GB.
- **What it would need.** The sending, checks on each message before reserving memory for it or closing a connection, and a test in which two processes exchange entities over a network that loses packets.
- **Where it is.** `include/ecscope/networking`, `src/networking`, `examples/networking` and `tests/networking`.

### Audio

- **What it was for.** To make each sound come from the place of its entity, and to change it with effects.
- **What is worth keeping.** The list of effects in `include/ecscope/audio/audio_effects.hpp`: reverberation, delay, chorus, distortion, compressor, equalizer and others. All have the same interface, and there is a structure for each parameter to declare its name, its unit and its range.
- **Why it did not work.** There is no code behind it. No source file implements its 22 headers, so a program that creates the engine does not link. One of the few pieces written in a header, the queue that passes samples between two threads, says that it is empty when it is full. It is `LockFreeRingBuffer`, in `include/ecscope/audio_processing_pipeline.hpp`.
- **What it would need.** The whole engine: the output device, the mix of the sounds and the reading of sound files.
- **Where it is.** `include/ecscope/audio`, `include/ecscope/spatial_audio_engine.hpp`, `include/ecscope/audio_processing_pipeline.hpp`, `examples/audio` and `tests/audio`.

### Lua and Python scripts

- **What it was for.** To write what the entities do in Lua or in Python, and to change it while the program runs.
- **What is worth keeping.** One interface for both languages, in `include/ecscope/scripting/script_engine.hpp`: load a script, run it, call one of its functions, read and write its variables and limit its memory.
- **Why it did not work.** To start Python, the engine releases the lock of the interpreter and then goes on using it, which ends the program. The Lua engine gives the functions of ECScope to one interpreter and runs the scripts in another, so the scripts do not find them. And nothing holds a script back: one with a limit of 1 MB reserved 200 MB, another one ran a command of the system, and one with an endless loop never gave control back.
- **What it would need.** Limits of time and memory and a list of what a script can use, with tests that try to get past them. Also a rule for the scripts that keep an entity after it has been destroyed.
- **Where it is.** `include/ecscope/scripting`, `src/scripting`, `examples/advanced/scripting-showcase.cpp` and `tests/scripting_integration_tests.cpp`.

### Plugins

- **What it was for.** To add components and systems from a library that is loaded while the program runs.
- **What is worth keeping.** What a plugin declares about itself (its name, its version, the plugins that it depends on and the permissions that it needs) and the steps of its life, both in `include/ecscope/plugins/plugin_interface.hpp`. A plugin that follows the interface does load.
- **Why it did not work.** To learn the name of a plugin it loads the library, and loading a library runs code of that library, so listing a folder was enough to run whatever was in it. The function that checks the signature of a file always accepts it. The header for those who write plugins, `include/ecscope/plugins/sdk/plugin_sdk.hpp`, does not compile, and the generator of new plugins writes projects that include it.
- **What it would need.** The data of each plugin in a file of its own, which can be read without running anything. After that, signatures that are checked, or a clear notice that a plugin can do all that the program can.
- **Where it is.** `include/ecscope/plugins`, `src/plugins`, `examples/plugins` and `examples/advanced/plugins`.

### Asset pipeline

- **What it was for.** To load images, models and sounds in the background, compressed, and to load them again when their files change.
- **What is worth keeping.** Two interfaces. The one in `include/ecscope/assets/asset_loader.hpp` is the same for a folder, a file mapped in memory and a network address. The one in `include/ecscope/assets/management/asset_manager.hpp` knows which asset needs which: in what order to load them, whether there is a cycle and what can be unloaded.
- **Why it did not work.** It does not load: if a file exists, it is marked as loaded without opening it. It does not compress either: 1,048,576 zeros take 1,048,592 bytes once compressed, and the first half of a compressed file is decompressed as if it was complete.
- **What it would need.** A real compression library, and readers that check a file before they trust the sizes written in it.
- **Where it is.** `include/ecscope/assets`, `include/ecscope/asset_pipeline.hpp`, `src/assets` and `examples/assets`.

### 3D physics

- **What it was for.** To simulate solid bodies in three dimensions. The physics that stays in the engine is 2D.
- **What is worth keeping.** The maths, in `src/physics/math3d.hpp` and `src/physics/math3d.cpp`. In 200,000 random rotations, a quaternion and its matrix take a vector to the same place, with a difference below 0.00001 for vectors up to 17 long. In 100,000 random transforms, the inverse undoes the transform with an error below 0.00001. Two pieces of `src/physics/collision3d_algorithms.cpp` are also right: the rays against spheres, in 100,000 rays, and the test that says whether two turned boxes touch, which gave the same answer as another one in double precision in 20,000 pairs.
- **Why it did not work.** Only spheres collide with each other, so a ball dropped on a box falls through it. A body with a force accumulator receives gravity twice. Friction pushes instead of holding back: a ball that slid at 1 m/s went on at 25.6 m/s. And some functions of the maths are wrong: `Matrix4::look_at`, `vec3::slerp` for angles over 90 degrees, the inverse of a matrix with a very small scale, and `Quaternion::from_euler`, which takes Z as the vertical axis when the rest of the file takes Y.
- **What it would need.** Those functions corrected. Then, a new world with gravity in one place and collisions among all the shapes, tested with results that are known beforehand, such as a tower of boxes that has to stay still.
- **Where it is.** Those files, `src/physics/collision3d.cpp`, `src/physics/components3d.hpp`, `src/physics/world3d.cpp` and `examples/advanced/3d-physics-integration.cpp`.

### Artificial intelligence

- **What it was for.** To decide what the entities do, and to generate terrain and caves.
- **What is worth keeping.** The behavior tree in `include/ecscope/ai/behavior/behavior_tree.hpp`, the state machine in `include/ecscope/ai/behavior/finite_state_machine.hpp` and, in `include/ecscope/ai/pcg/noise.hpp`, three generators of noise: random values that change little by little, like the height of a terrain. They compile with 27 lines in the place of the headers that they lack. Then a sequence of the tree that has to wait goes on where it stopped, the state machine changes its state, and the noise gives the same values for the same seed.
- **Why it did not work.** Those headers, which should be in a folder `core` next to the others, are not in any commit. `include/ecscope/ai/ai.hpp` includes 30 files of its own, and 26 do not exist.
- **What it would need.** The types that are missing, such as the blackboard, where the nodes of a tree leave data for each other. Then, a link with the registry, and tests.
- **Where it is.** `include/ecscope/ai` and `examples/advanced/ai_framework_demo.cpp`.

### Fibers and work stealing

- **What it was for.** To share the work of the systems among several threads. A fiber is a function that can stop halfway and go on later, so that a task that waits does not keep a thread busy. With work stealing, a thread without tasks takes them from the queue of another.
- **What is worth keeping.** `pop()` and `steal()` in `src/concurrency/job_system/work_stealing_job_system.cpp`. They follow the steps and the memory barriers of the queue in ["Correct and efficient work-stealing for weak memory models"](https://doi.org/10.1145/2442516.2442524) (2013). A fiber that stops and goes on in the same thread works too.
- **Why it did not work.** It loses tasks. When the queue grows, it copies them to places where nobody looks for them: with four tasks left, it gave back three. Besides, any thread can add tasks to a queue that only its owner may fill. The fibers have an error of their own: when the first one ends, the whole program ends with it.
- **What it would need.** A copy that keeps the place of each task, as in `src/jobs/fiber_job_system.cpp`, and that does not free the old array while another thread reads it. A way in for the tasks of other threads, tests with ThreadSanitizer, and a measurement that shows an advantage over a plain group of threads.
- **Where it is.** `src/concurrency/job_system`, `src/jobs` and `include/ecscope/jobs`.

### Vulkan and deferred shading

- **What it was for.** To draw 3D scenes with many lights. Deferred shading first saves the color, the position and the orientation of what each pixel shows, and computes the light afterwards, only for what can be seen.
- **What is worth keeping.** The idea of the render graph, in `include/ecscope/rendering/render_graph.hpp`. Each step of the drawing says which images it reads and writes, and the graph puts the steps in order and skips those that nobody needs.
- **Why it did not work.** The Vulkan renderer cannot create shaders, the programs that run in the graphics card: `create_shader()` always returns one that is not valid. The deferred renderer creates one of its shaders with the vertex part empty. The render graph skips a step that draws straight on the screen, and never creates the images that are marked as results.
- **What it would need.** For Vulkan, a compiler of shaders and the code that uses them. The graph can advance without any of that, because its tests need no graphics card.
- **Where it is.** `src/rendering/vulkan_renderer.cpp`, `include/ecscope/rendering/vulkan_backend.hpp`, `src/rendering/deferred_renderer.cpp` and `src/rendering/render_graph.cpp`.

### Screen readers and other aids

- **What it was for.** To use the desktop application with a screen reader, with the keyboard alone or with little precision of movement.
- **What is worth keeping.** [ACCESSIBILITY_GUIDE.md](../ACCESSIBILITY_GUIDE.md), which is still in the repository, as a list of visual, motor and keyboard needs. It is not a description of the code.
- **Why it did not work.** Seven headers declare more than 700 functions, and none of them was written. Besides, Dear ImGui, the library that draws the interface, does not tell a screen reader what is on the screen.
- **What it would need.** For screen readers, another library for the interface. The contrast, the size of the text and the use of the keyboard do not depend on that, and can be improved in the application.
- **Where it is.** `include/ecscope/gui/accessibility_manager.hpp` and the six files next to it whose names also start with `accessibility_`.

### Processor counters

- **What it was for.** To show how often the processor finds the data in its cache, the small and fast memory that it has inside. That is the reason why an ECS keeps the components of each type together.
- **What is worth keeping.** The idea. There is no code to reuse.
- **Why it did not work.** Nothing is measured. The hits are always one million, and the misses come from a random number between 0.85 and 0.95.
- **What it would need.** To ask the system, which in Linux is done with `perf_event_open`, and to say so on the screen when the system does not allow it.
- **Where it is.** `ThreadPerformanceAnalyzer::collect_sample()`, in `src/parallel_computing_lab.cpp`.

### Spatial grid

- **What it was for.** To find the entities that are near a point without looking at all of them. It divides the space into cells and looks only at the closest ones.
- **What is worth keeping.** `SpatialHashGrid`. In a test with 1,000 objects, a search found the 1,000.
- **Why it did not work.** Two cells that are far from each other can have the same key, and then a large search gives an object twice. A region with a shape of its own is only searched inside a cube with sides of 2,000 around the origin. It accepts cells of size zero, and it empties itself when the size changes. The other structure of the file, the tree `RTree`, found 10 of those 1,000 objects.
- **What it would need.** A key that keeps the three coordinates, the real limits of each region, and a link with the registry to know when an entity moves.
- **Where it is.** `include/ecscope/query/spatial_queries.hpp`.

### Sparse set

- **What it was for.** To store the components in another way: an array for each type, without gaps, and an index that says where the component of each entity is. Adding and removing components is cheap, and going through several types at once costs more.
- **What is worth keeping.** The way it adds, reads and removes. With three changes to make it compile, 100,000 random steps gave the same result as a `std::map`.
- **Why it did not work.** It did not compile with any component, and two more errors were waiting. It does not look at the generation, the number that tells apart two entities that have had the same index, so an old ID reads the component of the new entity. And `transform_components()` never ends if the component takes more than 64 bytes.
- **What it would need.** Those errors corrected, a link with the registry, and a measurement that compares it with the storage that the registry uses.
- **Where it is.** `src/ecs/sparse_set.hpp`.

## Other parts that were removed

The job of these parts belongs to another one, named in the second column. Some of those are not finished: the README says which ones work.

| Part | What does its job | Where it is in the tag |
|---|---|---|
| The web page and its WebAssembly code, which never ran the engine | A small page that runs it | `web`, `src/web`, `src/wasm`, `include/ecscope/web` |
| The scripts of the interactive documentation, which made up measurements and results | The documents, which are read without them | `docs/interactive/scripts`, `docs/interactive/src/execution`, `docs/interactive/build-docs.py` |
| A second memory manager, with a garbage collector and pools for special uses | The arena, the pool and the tracker of the memory library | `include/ecscope/memory/memory_manager.hpp`, `src/memory/gc`, `src/memory/specialized`, `src/memory/analysis` |
| Another 2D renderer, and a copy of it | The 2D renderer with OpenGL | `src/renderer`, `src/graphics/renderer` |
| The materials and the shader compiler of the 3D renderer | The shaders of the 2D renderer | `src/rendering/materials.cpp`, `src/rendering/shader_compiler.cpp` |
| Other schedulers for the systems | The scheduler of the ECS library | `include/ecscope/scheduling`, `include/ecscope/ecs_parallel_scheduler.hpp` |
| Another physics engine, with fluids and soft bodies | The 2D physics, only for solid bodies | `include/ecscope/physics`, `include/ecscope/fluid_simulation.hpp`, `include/ecscope/soft_body_physics.hpp` |
| Extensions of the ECS: storage by columns, more concepts and another query | The registry and its queries | `src/ecs/soa_storage.hpp`, `src/ecs/advanced_concepts.hpp`, `src/ecs/enhanced_query.hpp` |
| Another query engine, with a cache and an optimizer | The queries of the ECS library | `include/ecscope/query`, `src/query` |
| Five programs, each one with an engine of its own | The tests, which use the real one | `examples/standalone_test.cpp`, `examples/standalone_performance.cpp`, `examples/ultra_minimal_test.cpp`, `examples/ultra_minimal_performance.cpp`, `examples/quick_performance_demo.cpp` |
| Panels for sound, networking, assets, plugins and scripts, which showed invented data | The panels of the desktop application, which ask the engine | `src/gui`, `include/ecscope/gui` |
| Panels for performance and the cache, with figures that nobody measured | The same panels | `src/ui/panels/panel_performance_lab.cpp`, `src/ui/panels/panel_performance_comparison.cpp`, `src/ui/panels/panel_cache_visualizer.cpp` |
| Drawing of the physics for debugging, and its maths with SIMD, instructions that compute several numbers at once | The physics panel of the desktop application | `src/physics/debug_renderer_2d.cpp`, `src/physics/debug_integration_system.hpp`, `src/physics/simd_math.hpp` |
| Profilers and detection of the hardware | The measurements in `benchmarks` | `src/advanced_profiler.cpp`, `src/platform` |
| Viewers of the ECS | The entity inspector of the desktop application | `src/visual_ecs_inspector.cpp`, `src/sparse_set_visualizer.cpp`, `src/profiling/ecs_profiler.cpp` |
| A debug console and a monitor of the graphics card | The panels of the desktop application | `include/ecscope/debug`, `src/debug`, `src/gpu` |
| A test framework of its own | GoogleTest | `include/ecscope/testing`, `tests/framework` |
| Lessons that only looked for certain words in the answer | Exercises that are compiled and run | `src/learning/interactive_code_examples.cpp`, `src/learning/interactive_learning_integration.cpp` |
