[![CI](https://github.com/antoniogiacomelli/RK0/actions/workflows/ci.yml/badge.svg)](https://github.com/antoniogiacomelli/RK0/actions/workflows/ci.yml)
[![Version](https://img.shields.io/badge/version-0.95.0-blue)](https://github.com/antoniogiacomelli/RK0/blob/main/CHANGELOG.md)
[![Docs](https://img.shields.io/badge/docs-HTML-orange)](https://antoniogiacomelli.github.io/RK0/)


***

> 📫 **Using RK0?** I estimate that RK0 has around ~200 unique cloners. This is based on a 6-month tracking. If you’re one of them, I’d like to hear what you’re using RK0 for. [Get in touch](mailto:realtimekernel0@proton.me).

<img width="1300" height="394" alt="image" src="https://github.com/user-attachments/assets/1f1fb4f8-2937-492d-ad80-410176828734" />


Last 14 days tracked. Whenever important changes happen, the number of clones climbs quickly on an average of 2:1 (clones/unique). This pattern hasn't changed for more than 6 months. If I am not missing anything, I can figure out RK0 has a stable 2 hundred unique IP addresses that keep coming back. The number of stars has frozen long before. Contributions were virtually nothing, and all had to be refused; even though I explained why and how the contribution could be accepted to never hear back.
If you are using it, studying it, or just replacing your my name with yours for whatever reason (I would like to know how you benefit from, so I can benefit from RK0 on another way -- so far the benefit is having fun). Drop a message. If you feel like contributing, drop a message, make sure you understand the proposal and if you are not sure, drop a message. Drop a message. Speak up. If you hated it, tell me why. 

***

<h1 align="left">RK<em>0</em> - The Embedded Real-Time Kernel '0'<img src="https://github.com/user-attachments/assets/b8b5693b-197e-4fd4-b51e-5865bb568447" width="7%" align="left" alt="image"></h1>

***

## Zero surprises: Not a minimal RTOS...

<img src="https://github.com/user-attachments/assets/5d5a15bf-9a3b-4abb-94f7-6449243e8948" width="12%" align="right" alt="image">

Truly architected, RK0 grew out of my experience in industry to target a common problem. In embedded real-time systems, coordination rules often end up scattered across application code, as a combination of overgeneric primitives (semaphores, queues, etc.).

When application assembles a coordination protocol from generic primitives, it takes on responsibility for defining and preserving the interaction’s semantics. The protocol’s correctness and timing behaviour can depend on assumptions that are neither expressed nor enforced by the primitives. The meaning of a composition depends on conventions that become harder to recover as the system evolves and the behaviour drifts, as 'unrelated' changes affect the interleaving of kernel calls.  **I named this as semantics displacement.**


#### Useful references

* [Interaction-oriented design principles](https://github.com/antoniogiacomelli/RK0/wiki/Interaction%E2%80%90oriented-Services#no-fancy-words-an-original-design-principle): explains details of the design approach that mitigates semantics displacement.

* [RK0 Docbook](https://antoniogiacomelli.github.io/RK0/): compreehensive document with design internals, architecture, caveats and usage examples

* [User Manual](https://github.com/antoniogiacomelli/RK0/wiki/User-Manual): streamlined usage information

* [RK0 Wiki](https://github.com/antoniogiacomelli/RK0/wiki): misc of information: requirement matrix, design patterns, setting up VSCode/QEMU/GDB on Linux/Win/MacOS, profiling metrics.

* [RK0 Blog](https://rkernel0.org/blog/): blogs about RK0 and systems programming in general
  
* [Architecture and Dependency Map](https://github.com/antoniogiacomelli/RK0/blob/main/docs/architecture.md): how the system is structured, in details. 
  
* [RK01 Repo](https://github.com/antoniogiacomelli/RK01): RK01 is a real-time kernel based on RK0 that splits user-space from kernel space, introducing the concept of _Task Domains_, for fault containment.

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

The board support uses direct peripheral register access. The STM32F103RB
also has a FIFO-backed USART1/USART2 TTY, a TIM2 timer device and an independent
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

The debugging/run environment works independently of any IDE. The real
dependencies are ARM-GCC and the GNU Debugger.

### Code Quality

RK0 source code compiles cleanly with the following GCC flags:

`-Wall -Wextra -Wsign-compare -Wsign-conversion -pedantic`

Static Analysis (Cppcheck)  is clean with no warnings, errors, or style issues.

```shell
make cppcheck
make cppcheck-report
```

***

### Dependencies

* _RK0 compiles only with ARM GCC_.

* _The C code standard is C99_.

***

> ⚠️ **Authorship.** I have formulated the interaction-driven design approach for real-time kernels. It is formally documented under my name. RK0 is an artefact that uses this design approach, under an open-source license. The design approach exists as a concept in its own right, separate from RK0/RK01. The concept is not the artefact; reproducing it without referencing its origin is plagiarism.

***
Copyright (C) 2026 Antonio Giacomelli | All Rights Reserved | [www.rkernel0.org](http://www.rkernel0.org) | [📫](mailto:realtimekernel0@proton.me)

***
[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.25023273.svg)](https://doi.org/10.5281/zenodo.25023273)

