# RK0 partition and dynamic object audit

Baseline `dc28d1c2`. The measurements below compare that revision with the
local patch on Cortex-M0 and Cortex-M3. The public partition API still
requires the caller to supply sufficient storage.

## C99 findings and changes

The original source locations below refer to the baseline.

* **Free-list links** — `core/src/kmem.c:45,115–127,195,250` accessed the
  first bytes of a block through `VOID **` for initialisation, allocation and
  release, and through `BYTE **` during duplicate-release detection. C99
  6.5p6 gives declared storage its declared type. Under 6.5p7, a pointer
  lvalue cannot access an arbitrary word or structure. The character-type
  exception applies to `BYTE` itself, which is unsigned char, and the two
  pointer types are incompatible. Equal representations on ARM do not
  change those rules.
* **Link representation** — `core/src/kmem.c:26` and `core/inc/kmem.h:32`
  now copy exactly
  `sizeof(nextPtr)` bytes between the block and a local `BYTE *` using
  `RK_MEMCPY` (C99 7.21.2.1). All four paths use the same two helpers.
  The null terminator is copied from a real null pointer. The GCC and Clang
  alignment hint describes the validated word alignment and leaves the
  declared type intact. `K_ASSUME_ALIGNED` in `core/inc/kcommondefs.h:38`
  uses the existing `__GNUC__` guard. The fallback passes the pointer through.
  A free block's first bytes belong to the allocator
  until allocation. Clients must initialise object fields before reading them.
* **Geometry** — the original `ULONG *` stepping at `kmem.c:115–124` assumed
  an array of words. C99 6.3.2.3p7 and 6.5.6p8 support byte traversal over
  the supplied array's representation. The new loop advances only to the
  next actual block and terminates at the last block. The target word and
  pointer are both four bytes. Positive sizes below one word still round up
  to a word. The allocator checks the base alignment, rounding overflow,
  pointer capacity, stride times count and the last byte's address before
  writing any links. The API has no backing length argument, so the caller
  must provide the full extent.
* **Foreign pointers** — `kmem.c:54–69` and `kdynobjs.c:127–137` used
  relational comparisons and subtraction on potentially unrelated pointers
  (C99 6.5.8p5 and 6.5.6p9). The shared check in `core/inc/kmem.h` uses
  unsigned `UINTPTR` offsets, relying on the flat address mapping of these
  ARM targets (6.3.2.3p6). A pointer below the base wraps to an offset beyond
  the validated extent. The range check precedes the stride remainder.
  Allocation and unchecked release remain O(1). Checked release still
  searches up to the recorded free count.
* **Dynamic objects** — `core/src/kdynobjs.c:36–76` declared seven word
  arrays. The create paths then accessed them as kernel structures. C99
  6.5p6–7 applies even after a cast through `VOID *`, alignment or zeroing
  with `memset`. The `may_alias` attribute on `RK_MAIL` in
  `core/inc/kcommondefs.h:148` affects accesses through that type.
  Each pool now has the actual object type. The C99 typedef checks under
  the existing guards require a whole number of words and room for a link.
  Initialisation passes the address of the full array and its element size.
  The block stride therefore equals the element size.
* **Public pools** — `core/inc/kapi.h:1981` now declares `TYPE[N_BLOCKS]`
  through `RK_DECLARE_MEM_POOL`. The old two-dimensional `ULONG` layout
  allowed word indexing, so callers using `buf[block][word]` must migrate.
  Use `&buf` and `sizeof(buf[0])` when initialising the partition.
  Public and dynamic pools share the C99 stride check in
  `core/inc/kcommondefs.h:860`. A type that is too small or has a size
  that requires rounding can be a member of a word-aligned wrapper.
  The pool-mailbox example uses the new macro for `SENSOR_FRAME` objects.
  For manually declared word-backed blocks, copy the representation into
  a typed object before using its members.

## MRM review

The dynamic `RK_MRM` control block is now typed. Its two caller-supplied
partitions have distinct requirements. Both use the same validation helpers
as the partition allocator.

* **Descriptors and payloads** — `core/src/kmrm.c:149–174,177–245` uses
  `RK_MRM_BUF[]` for descriptors and a separate pool with a stride of
  `dataSizeWords * RK_WORD_SIZE`. Descriptor field accesses are valid for
  actual `RK_MRM_BUF` elements. The cast to `ULONG *` at line 159 does
  not itself dereference the payload. Publish and get use byte copies.
  Supply disjoint buffers of the full configured size, including any
  padding. A payload declared as `ULONG[]` permits direct word access,
  as in `app/examples/27_mrm_owner.c:81–84`. A structure stored there
  must be copied out before accessing its fields.
* **Checked ownership** — the original `kmrm.c:49–59` compared and
  subtracted potentially unrelated pointers. Line 77 read a free block as
  `BYTE **`, violating 6.5p7 for descriptors starting with `RK_OBJ_ID` and
  word payloads starting with `ULONG`. The patched
  `kMRMPartOwnsAllocatedBlock_` at line 39 checks partition state and
  minimum size, then uses `kMemPartitionBlockValid_` and the bounded
  `kMemPartitionFreeListContains_` in `core/inc/kmem.h`. The latter
  copies each link into a local `BYTE *` via `RK_MEMCPY`. Checked publish
  validates both partitions before and after copying, and unget validates
  before decrementing the count.
* **Lifetime** — `kmrm.c:249–305` reuses an unpinned current descriptor
  or allocates a descriptor and payload together. A failed payload allocation
  returns the descriptor. Publish copies outside the critical section while
  the buffer is reserved. Get pins the current buffer before copying, and
  unget releases a superseded version when its last reader leaves.
  `kdynobjs.c:956–1020` checks for outstanding reservations and readers
  before destruction. The owner regression exercised static and dynamic
  publication, pinned versions and release on both cores.

## Other storage findings

* **Asynchronous messages** — The audited implementation declared a word
  array and accessed it through incompatible header and payload types.
  The subsequent fix in [kapi.h](../core/inc/kapi.h) declares an array
  of blocks with an `RK_MESG` header and a typed payload. It checks the
  member offset and stride at compile time. Pass the address of the
  entire array to `kMesgPoolInit`. [kmesg.c](../core/src/kmesg.c) now
  locates the payload within that array and reports its declared size.
* **Dynamic stacks** — `core/inc/kapi.h:229–232` declares `RK_STACK`
  rows. `RK_STACK` is `UINT`, matching the writes in both ports'
  `kInitStack_` (`arch/armv6m/kernel/inc/kcoredefs.h:151` and
  `arch/armv7m/kernel/inc/kcoredefs.h:116`). Generic `ULONG` pools
  would be incompatible even at equal width. The base is eight-byte
  aligned, so each row needs an even word count to preserve that alignment.
  See `core/src/ksch.c:906–918,1303–1330`.

## Verification

The new `app/examples/38_partition.c` checks invalid geometry and overflow,
single-block rounding, exhaustion, link order, reuse, guard words, checked
foreign and duplicate releases, and all seven dynamic object lifecycles.
It tests failed semaphore creation and rollback after the second MRM
partition fails to initialise, then repeats the lifecycle 64 times.

The three-block test uses the typed macro. A separate two-word buffer
tests rounding a five-byte request. GCC and Clang on both cores accepted
an eight-byte structure and a word-aligned wrapper for a six-byte payload.
Both rejected bare one-byte and six-byte types at the stride check.
The sensor-frame mailbox example passed on both QEMU targets and built
for STM32F103RB.

The extended `app/examples/27_mrm_owner.c` checks static and dynamic MRM
rejection of foreign descriptors, foreign and free payloads, misaligned
payloads and released descriptors. It verifies that rejected publishes
preserve the reservation, payload and current version. Both MRM targets
passed on both cores. The checked test also passed all eight combinations
of GCC and Clang, M0 and M3, and `-O2` and `-O3 -flto`.

Run the checked and unchecked targets with `ARCH=armv6m` or `ARCH=armv7m`.

```sh
make PLATFORM=qemu ARCH=armv6m run-partition-regression run-partition-release-regression
make PLATFORM=qemu ARCH=armv7m public-qemu-benches QEMU_BENCH_TIMEOUT=12
```

All 40 pre-existing public QEMU targets passed on each core. Two M3
broadcast runs missed the initial four-second timeout and passed on retry
with 12 seconds, on both baseline and patched images. Some existing targets
force checking via `RK_QEMU_UNIT_TEST`. The new targets explicitly select
both modes and disable fault dispatch for negative cases.

### Compiler matrix

Each cell represents four successful runs of the new regression on QEMU
(M0 and M3, each with checking on and off). The 48 builds used `-std=c99`,
`-Dasm=__asm__` for RK0's existing assembly spelling, all seven dynamic
services, two user tasks, tracing off and the Arm GNU linker and nano libc.
Clang used `--target=arm-none-eabi` and `-fshort-enums` for the library ABI.

| Compiler | -O0 | -O2 | -O3 | -O2 -flto | -O3 -flto | -O2 -fno-strict-aliasing |
|---|---|---|---|---|---|---|
| Arm GCC 14.2.1 | 4/4 | 4/4 | 4/4 | 4/4 | 4/4 | 4/4 |
| Clang 21.1.7 | 4/4 | 4/4 | 4/4 | 4/4 | 4/4 | 4/4 |

For link-time optimisation (LTO), the syscall and QEMU UART units were
compiled as native objects to retain the newlib hooks. Clang bitcode was
combined with `llvm-lto`, exporting `main`, the vector table and symbols
referenced by native objects. The initial M3 links discarded
`g_pfnVectors` from `arch/armv7m/kernel/src/startup.c`. The map showed an
empty `.isr_vector` and QEMU faulted at reset. Retaining the symbol with
`-Wl,-u,g_pfnVectors` for GCC and `--exported-symbol=g_pfnVectors` for
LLVM resolved all eight M3 LTO runs. These are verification build flags.

### Standalone reproductions

`app/examples/partition_alias.c` isolates the incompatible link store
and an object ID read after a word write to the same storage. Compile it
on a host where a pointer fits one `unsigned long`. Define
`RK_REPRO_ORIGINAL` only for the intentionally undefined cases.

```sh
gcc-15 -std=c99 -O2 -DRK_REPRO_ORIGINAL app/examples/partition_alias.c -o /tmp/alias-original
gcc-15 -std=c99 -O2 app/examples/partition_alias.c -o /tmp/alias-fixed
/tmp/alias-original
/tmp/alias-fixed
```

On arm64 macOS, GCC 15.2 returned a stale word and object ID 1 instead
of 0 at `-O2`, `-O3` and both LTO levels. At `-O0` and with
`-O2 -fno-strict-aliasing` both values matched. Clang 21.1.7 returned
the expected values in all six original runs. Both compilers passed
all six corrected runs. These are observed failures of the isolated
original cases. The C99 findings apply independently of compiler output.

## ARM footprint and instructions

The comparison uses `app/src/application.c`, the same service switches,
default tracing, `-std=c99 -O2 -DNDEBUG`, section garbage collection and
no LTO. Values are bytes from `arm-none-eabi-size -A` on the linked ELF.
The separate heap/stack reservation is excluded from `.bss`.

| Compiler | Core | Checks | .text before → after | .data both | .bss both |
|---|---|---|---:|---:|---:|
| GCC | M0 | On | 18956 → 18988 | 128 | 7372 |
| GCC | M0 | Off | 18040 → 18072 | 128 | 7372 |
| GCC | M3 | On | 18160 → 18164 | 128 | 10948 |
| GCC | M3 | Off | 17340 → 17348 | 128 | 10948 |
| Clang | M0 | On | 62920 → 61876 | 128 | 10876 |
| Clang | M0 | Off | 57224 → 56260 | 128 | 10876 |
| Clang | M3 | On | 69948 → 67424 | 128 | 18500 |
| Clang | M3 | Off | 64392 → 61628 | 128 | 18500 |

Individual pool symbols from `arm-none-eabi-nm -S` on `kdynobjs.o` had
identical sizes before and after for both compilers and checking modes.

| Pool | M0 bytes | M3 bytes |
|---|---:|---:|
| Semaphore | 160 | 160 |
| Mutex | 208 | 208 |
| Sleep queue | 144 | 144 |
| Mailbox | 288 | 288 |
| Broadcast message | 272 | 272 |
| Timer | 272 | 272 |
| MRM | 140 | 280 |

The first six pools contain four objects each. MRM has one object on M0
and two on M3. The following function sizes come from `kmem.o` at `-O2`.

| Compiler | Core | Checks | Init | Alloc | Free |
|---|---|---|---:|---:|---:|
| GCC | M0 | On | 228 → 256 | 124 → 124 | 200 → 196 |
| GCC | M0 | Off | 188 → 220 | 56 → 56 | 36 → 36 |
| GCC | M3 | On | 208 → 216 | 116 → 116 | 192 → 188 |
| GCC | M3 | Off | 168 → 176 | 58 → 58 | 36 → 36 |
| Clang | M0 | On | 296 → 348 | 132 → 128 | 380 → 396 |
| Clang | M0 | Off | 260 → 304 | 54 → 52 | 40 → 38 |
| Clang | M3 | On | 310 → 346 | 122 → 120 | 300 → 324 |
| Clang | M3 | Off | 264 → 288 | 52 → 50 | 38 → 36 |

Disassembly with `arm-none-eabi-objdump -dr` showed inline word loads
and stores for the links, including initialisation and checked traversal.
Neither compiler emitted a call to memcpy in `kmem.o` at `-O2` or
`-O3`. For example, these are the GCC M0 unchecked success sequences
with tracing enabled, omitting argument setup and the critical-section
entry and exit.

```asm
@ Allocation before
ldr r4, [r0, #16]
ldr r3, [r0, #32]
ldr r2, [r4, #0]
subs r3, #1
str r2, [r0, #16]
str r3, [r0, #32]

@ Allocation after
ldr r4, [r0, #16]
ldr r3, [r0, #32]
subs r3, #1
str r3, [r0, #32]
ldr r2, [r4, #0]
str r2, [r0, #16]

@ Release before and after
ldr r3, [r0, #16]
str r3, [r1, #0]
ldr r3, [r0, #32]
str r1, [r0, #16]
adds r3, #1
str r3, [r0, #32]
```

GCC's unchecked release was byte-identical on both cores. On M3 the
allocation link load used `ldr r1, [r4, #0]` and the release link store
used `str r3, [r1, #0]`. Clang moved the count store ahead of the link
load on both cores and removed the unchecked functions' frame-pointer
setup. Checked release also changed its range test. These are static
code measurements. No cycle timings were taken.

The `K_ASSUME_ALIGNED` wrapper produced byte-identical allocator functions
to the direct builtin at `-O2` on both cores with both compilers and checking
on and off. With the plain-pointer fallback forced, the partition regression
passed on both cores with GCC. On M0, GCC then emitted calls to memcpy
and Clang used byte accesses for the links. Both kept inline word accesses
on M3.

At `-O2` the checked MRM validation also used inline link loads on both
cores with both compilers. The calls to `memcpy` or `__aeabi_memcpy` in
`kmrm.o` copy variable-length message payloads during publish and get.
