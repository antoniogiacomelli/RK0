[![CI](https://github.com/antoniogiacomelli/RK0/actions/workflows/ci.yml/badge.svg)](https://github.com/antoniogiacomelli/RK0/actions/workflows/ci.yml)
[![Version](https://img.shields.io/badge/version-0.95.2-blue)](https://github.com/antoniogiacomelli/RK0/blob/main/CHANGELOG.md)
[![Docs](https://img.shields.io/badge/docs-HTML-orange)](https://antoniogiacomelli.github.io/RK0/)


***

> 📫 **Using RK0?** I estimate that RK0 has around ~200 unique cloners. This is based on a 6-month tracking. If you’re one of them, I’d like to hear what you’re using RK0 for. [Get in touch](mailto:realtimekernel0@proton.me).

<img width="1258" height="368" alt="image" src="https://github.com/user-attachments/assets/e1ab39c9-fe98-4949-8283-9547d283fa50" />


Last 14 days tracked. Whenever important changes happen, the number of clones climbs quickly on an average of 2:1 (clones/unique). This pattern hasn't changed for more than 6 months. I would like to know how you are
(not) using it. Drop a line.

***

<h1 align="left">RK<em>0</em> - The Embedded Real-Time Kernel '0'<img src="https://github.com/user-attachments/assets/b8b5693b-197e-4fd4-b51e-5865bb568447" width="7%" align="left" alt="image"></h1>

***

## Zero surprises: Not a minimal RTOS...

<img src="https://github.com/user-attachments/assets/5d5a15bf-9a3b-4abb-94f7-6449243e8948" width="12%" align="right" alt="image">

Truly architected, RK0 grew out of my experience in industry to target a common problem. In embedded real-time systems, coordination rules often end up scattered across application code, as a combination of overgeneric primitives (semaphores, queues, etc.).

When application assembles a coordination protocol from generic primitives, it takes on responsibility for defining and preserving the interaction’s semantics. The protocol’s correctness and timing behaviour can depend on assumptions that are neither expressed nor enforced by the primitives. The meaning of a composition depends on conventions that become harder to recover as the system evolves and the behaviour drifts, as 'unrelated' changes affect the interleaving of kernel calls.  **I named this as semantics displacement.**


#### Useful references

* [User Manual](https://rkernel0.org/wp-content/uploads/2026/12/usermanual.pdf): streamlined usage information

* [RK0 Docbook](https://antoniogiacomelli.github.io/RK0/): compreehensive document with design internals, architecture, caveats and usage examples

* [Interaction-oriented design principles](https://github.com/antoniogiacomelli/RK0/wiki/Interaction%E2%80%90oriented-Services#no-fancy-words-an-original-design-principle): explains details of the design approach that mitigates semantics displacement.

* [20 Usage Patterns](https://github.com/antoniogiacomelli/RK0/wiki/RK0:-twenty-design-patterns): realistic use-cases solved using the interaction-driven methodology.

* [RK0 Wiki](https://github.com/antoniogiacomelli/RK0/wiki): misc of information: requirement matrix, design patterns, setting up VSCode/QEMU/GDB on Linux/Win/MacOS, profiling metrics.

* [RK0 Blog](https://rkernel0.org/blog/): blogs about RK0 and systems programming in general
  
* [Architecture and Dependency Map](https://github.com/antoniogiacomelli/RK0/blob/main/docs/architecture.md): how the system is structured, in details. 
   

***

## Building and Running

RK0 separates the CPU architecture from the board/runtime:

* `ARCH=armv7m` or `ARCH=armv6m` selects the Cortex-M architecture port.

* `PLATFORM=qemu` selects the QEMU runtime. The QEMU machine is chosen from
  `ARCH`: `armv7m` runs `lm3s6965evb`, and `armv6m` runs `microbit`.

`PLATFORM` is required for build/run targets. `make help` prints supported
commands.

## Quick Start: QEMU

Prerequisites:

* ARM GNU Toolchain (`arm-none-eabi-gcc, arm-none-eabi-gdb / gdb-multiarch (Debian)`)

* QEMU for ARM (`qemu-system-arm`)


```shell
git clone https://github.com/antoniogiacomelli/RK0.git
```

Build for the Cortex-M0 QEMU target:

```shell
make PLATFORM=qemu ARCH=armv6m all
```

For QEMU, `RK_CONF_SYSCORECLK=0` selects the emulated target's default clock:
50 MHz for `armv7m` and 20 MHz for `armv6m`. Set `QEMU_SYSCORECLK` or configure
a non-zero `RK_CONF_SYSCORECLK` to override that default.

## Image Builds

Build an image from an app source with:

```shell
make image PLATFORM=<platform> BUILD=<DEBUG|PROFILE|RELEASE> APP=<path/to/app.c> TARGET=<image-name>
```

That writes `build/<arch>/<platform>/<build>/<image-name>.{elf,bin,hex}`.
`BUILD` defaults to `DEBUG` when omitted.

Run an existing QEMU image by path:

```shell
make run PLATFORM=qemu TOOL=qemu IMAGE=build/armv7m/qemu/DEBUG/rk0_demo.elf
```

`IMAGE=<path>` may also be written as the final make goal when the path has a
normal image suffix:

```shell
make run PLATFORM=qemu TOOL=qemu build/armv7m/qemu/DEBUG/rk0_demo.elf
```

## Real Hardware

This building environment also supports real STM32 Nucleo boards:

* `PLATFORM=stm32f030r8` selects the Nucleo-F030R8 Cortex-M0 target.

  > This MCU is very tiny. Recommend using only a couple of optional services, if any.

* `PLATFORM=stm32f103rb` selects the Nucleo-F103RB Cortex-M3 target.

* `PLATFORM=stm32f401re` selects the Nucleo-F401RE Cortex-M4F target.

The board support uses direct peripheral register access. 

### STM32F103RB support

This board based on a Cortex M3, with 20KiB RAM and 128KiB flash was chosen to demonstrate RK0 design patterns and for this reason has more driver coverage (following the RK0 device model, that is decoupled from the kernel, i,e., you do need to follow it.)

Yet the available devices are modest: a FIFO-backed USART1/USART2 TTY, a TIM2 timer device and an independent
watchdog device. The portable device interfaces are in `devices/inc` and
the STM32F103RB implementations are in `devices/stm32f103rb`.

Build the STM32F103RB device example with

```shell
make image PLATFORM=stm32f103rb APP=app/examples/37_stm32f103rb_devices.c TARGET=rk0_devices
```

The example echoes bytes at 115200 baud (8N1) on USART2, PA2 (TX) and PA3
(RX), through the ST-LINK virtual COM port. TIM2 wakes the application task
every 250 ms. Sending `w` in that same terminal starts the IWDG, configured
for a nominal 2-second timeout, which the task refreshes on timer expirations. The ST-LINK
console reports the cumulative expiration, echo and watchdog refresh counts
approximately once per second.
The TTY owns the USART2 receive stream while open, and closing it restores
the previous console receiver.

***

## Dependencies

The debugging/run environment works independently of any IDE. The real
dependencies are ARM-GCC and the GNU Debugger.

* _RK0 compiles only with ARM GCC_.

* The [RK0 C99 engineering profile](docs/c99.md) defines the language
  baseline, permitted compiler extensions and verification obligations.

***

## Code Quality

RK0 source code compiles cleanly with the following GCC flags:

`-Wall -Wextra -Wsign-compare -Wsign-conversion -pedantic`

Static Analysis (Cppcheck)  is clean with no warnings, errors, or style issues.

```shell
make cppcheck
make cppcheck-report
```

***

For the vampires:
 
> ⚠️ **Authorship.** I have formulated the interaction-driven design approach for real-time kernels. It is formally documented under my name. RK0 is an artefact that uses this design approach, under an open-source license. The design approach exists as a concept in its own right, separate from RK0/RK01. The concept is not the artefact; reproducing it without referencing its origin is plagiarism.

***
(C) 2026 Antonio Giacomelli 
[📫](mailto:realtimekernel0@proton.me)
[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.25023273.svg)](https://doi.org/10.5281/zenodo.25023273)

