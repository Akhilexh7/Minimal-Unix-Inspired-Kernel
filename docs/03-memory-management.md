# 03 — Physical Memory Management

This document explains the bitmap **physical frame allocator** in `src/pmm.c`,
how it learns about memory from the Multiboot memory map, exactly which regions
it reserves, and how to interpret the `meminfo` command.

There is **no paging** in this kernel. A "physical address" and a "virtual
address" are the same number. The PMM only answers one question:

> Which 4 KiB physical chunks of RAM are free, and which are already in use?

---

## 1. Frames and pages

The x86 MMU, when paging is enabled, divides memory into **pages** (usually
4 KiB). A **frame** is a 4 KiB-aligned physical chunk of RAM. Since paging is
off here, the kernel still uses the frame concept for allocation:

| Term | Meaning in this kernel |
|------|------------------------|
| frame | physical 4 KiB block, identified by `address / 4096` |
| frame number | integer index `0 .. total_frames - 1` |
| page | same size, but "page" usually implies virtual mapping; not used yet |
| bitmap | one bit per frame: `1` = used/reserved, `0` = free |

The page size constant is `PMM_PAGE_SIZE = 4096` in `src/pmm.h`.

---

## 2. The bitmap

### 2.1 Size and limits

`src/pmm.c`:

```c
#define PMM_MAX_FRAMES   (1024u * 1024u)          // 1,048,576 frames
#define PMM_BITMAP_WORDS (PMM_MAX_FRAMES / 32u)   // 32,768 uint32_t words

static uint32_t bitmap[PMM_BITMAP_WORDS];          // 128 KiB in .bss
```

- 1,048,576 frames × 4 KiB = **4 GiB** addressable physical memory.
- 1 bit per frame → 1,048,576 bits = 131,072 bytes = **128 KiB**.
- Stored as 32,768 `uint32_t` words.
- Lives in `.bss`, so it does not increase the ELF file size; GRUB zero-fills
  it and `pmm_init` also calls `memset(bitmap, 0xFF, ...)`.

The actual number of managed frames is usually much smaller
(`total_frames <= PMM_MAX_FRAMES`).

### 2.2 Bit conventions

```text
bit = 1  → frame is used / reserved / unavailable
bit = 0  → frame is free and may be allocated
```

Bit `n` is in word `n / 32`, at bit position `n % 32`:

```c
uint32_t word = frame / 32;
uint32_t mask = 1u << (frame % 32);

bitmap[word] |=  mask;   // mark used
bitmap[word] &= ~mask;   // mark free
```

`used_frames` is maintained incrementally by `bitmap_mark_used` /
`bitmap_mark_free`, so `meminfo` is O(1) rather than scanning the bitmap.

### 2.3 Why start with everything used?

The safest initialization is pessimistic:

1. Mark every frame used.
2. Free only the regions the firmware explicitly reports as available.
3. Re-reserve critical regions (low memory, kernel, Multiboot data).

If a region is missing from the memory map, or the map is absent entirely, the
allocator will never hand out memory it does not know about. This is much safer
than starting with everything free and accidentally allocating firmware or MMIO
addresses.

---

## 3. Reading the Multiboot memory map

GRUB provides the map through `multiboot_info_t`:

```c
mbi->flags       // bit 6 (0x40) means mmap_length/mmap_addr are valid
mbi->mmap_length // size in bytes of the entry buffer
mbi->mmap_addr   // physical address of the first entry
```

Each entry (`src/multiboot.h`):

```c
typedef struct multiboot_mmap_entry {
    uint32_t size;       // bytes of this entry excluding `size`
    uint32_t addr_low;
    uint32_t addr_high;
    uint32_t len_low;
    uint32_t len_high;
    uint32_t type;       // 1 = available RAM
} PACKED multiboot_mmap_entry_t;
```

Iteration:

```c
uint32_t cursor = mbi->mmap_addr;
uint32_t limit  = mbi->mmap_addr + mbi->mmap_length;

while (cursor < limit) {
    multiboot_mmap_entry_t *e = (multiboot_mmap_entry_t *)cursor;
    if (e->size < 20)
        break;
    /* ... */
    cursor += e->size + 4u;   // size field plus the 4 bytes of `size`
}
```

The `+ 4` is required because `size` does **not** include itself. With the usual
`size = 20`, the step is 24 bytes.

### 3.1 64-bit addresses on a 32-bit kernel

The map uses 64-bit base/length values. Without PAE, this kernel can only address
4 GiB. The code handles that by:

- ignoring entries with `addr_high != 0` (start above 4 GiB),
- clamping region ends to `PMM_MAX_ADDRESS` (`0xFFFFF000`),
- detecting 32-bit wraparound (`end < start`) and clamping.

Memory above 4 GiB is simply not managed.

### 3.2 Fallback when the map is missing

If the mmap is absent or empty, `pmm.c` falls back to `mem_upper`:

```c
uint32_t region_end = 0x00100000 + (mbi->mem_upper * 1024u);
```

`mem_upper` is in KiB above 1 MiB. In that case the whole range
`[1 MiB, region_end)` is treated as available (then the kernel is re-reserved).

If there is no Multiboot info at all, the kernel defaults to a conservative
16 MiB top. It also never lets the detected top fall below `kernel_end`, because
the kernel is obviously already resident.

`has_memory_map()` in `pmm.c` decides between the two paths.

---

## 4. Initialization algorithm

### 4.1 High-level pseudocode

```text
pmm_init(mbi):
    bitmap[all] = 0xFF                 # every frame used
    used_frames = 0
    total_frames = 0

    detect_memory(mbi)                 # highest usable 32-bit address
    used_frames = total_frames         # everything used again

    release_available_memory(mbi)      # free type-1 regions >= 1 MiB

    reserve [0, 1 MiB)                 # real-mode/BIOS/VGA holes
    reserve [kernel_start, kernel_end) # code, rodata, data, bss, bitmap, stack
    reserve [mbi, mbi + 88)            # boot info structure
    reserve [mmap_addr, mmap_addr + mmap_length)  # memory map itself
```

### 4.2 `detect_memory`

Goal: find `total_frames`, the highest address the allocator should manage.

For each available map entry with `addr_high == 0`:

```c
uint32_t region_end = e->addr_low + e->len_low;
if (region_end < e->addr_low)       // 32-bit overflow
    region_end = PMM_MAX_ADDRESS;
if (region_end > highest_address)
    highest_address = region_end;
```

Then:

```c
if (highest_address == 0)
    highest_address = 16 MiB;              // no info at all
if (highest_address < (uint32_t)kernel_end)
    highest_address = (uint32_t)kernel_end;
if (highest_address > PMM_MAX_ADDRESS)
    highest_address = PMM_MAX_ADDRESS;
highest_address &= ~0xFFF;                 // round down to a frame
total_frames = highest_address / 4096;
```

The rounded-down top means a partial trailing frame is not managed.

### 4.3 `release_available_memory`

For each type-1 entry:

```c
start = e->addr_low;
end   = start + e->len_low;
if (end < start) end = PMM_MAX_ADDRESS;
pmm_free_range(start, end);
```

`pmm_free_range`:

- clamps `start` up to `0x00100000` (never free the first MiB),
- rounds `start` **up** to a page boundary,
- rounds `end` **down** to a page boundary,
- marks each frame in `[start, end)` free.

Clamping to 1 MiB protects the real-mode IVT, BDA, EBDA, option ROMs, VGA
memory, and other legacy holes, regardless of what the map says.

### 4.4 `pmm_reserve_range`

`pmm_reserve_range(start, end)`:

- rounds `start` **down** to a page boundary,
- rounds `end` **up** to a page boundary,
- clamps to `PMM_MAX_ADDRESS`,
- marks every covered frame used (only if `frame < total_frames`).

This is used for:

| Range | Why it must be reserved |
|-------|--------------------------|
| `0x00000000 .. 0x00100000` | IVT, BDA, EBDA, VGA, ROMs, BIOS |
| `kernel_start .. kernel_end` | `.text`, `.rodata`, `.data`, `.bss`, bitmap, boot stack |
| `mbi .. mbi + 88` | GRUB's `multiboot_info_t` |
| `mmap_addr .. mmap_addr + mmap_length` | The memory map entries themselves |

The kernel is re-reserved **after** freeing available regions. If a large
available region covers the kernel image, this second reservation protects it.
Similarly, the map and info structure may sit inside an available region; the
reservation prevents later allocation from overwriting them.

### 4.5 Why not just reserve the kernel first?

Order matters. The free pass would clear reserved bits if it ran after the
reservation. The code therefore does:

```text
mark all used → free available → re-reserve critical regions
```

The final state is correct regardless of where the available regions overlap the
kernel.

---

## 5. Worked example: QEMU with 128 MiB

From the verified run (`-m 128M`):

| Quantity | Value |
|----------|-------|
| Highest managed address | `0x07FE0000` (128 MiB minus 128 KiB of firmware/ACPI holes) |
| Total frames | `0x07FE0000 / 0x1000 = 32736` |
| Total managed memory | 32736 × 4 KiB = 130,944 KiB = 127.875 MiB |
| Low memory reserved | frames 0–255 = 1 MiB = 256 frames |
| Kernel span | `0x00100000 .. 0x00128AB0` = 166,576 bytes = 40.67 → 41 frames |
| Used frames | 256 + 41 = **297** |
| Free frames | 32736 − 297 = **32439** |
| Bitmap bytes actually used | `ceil(32736 / 32) × 4 = 4092` |

The `meminfo` output from the same run:

```text
Physical Memory Manager (bitmap frame allocator)
  Page size      : 4096 bytes
  Total frames   : 32736
  Used frames    : 297
  Free frames    : 32439
  Total memory   : 130944 KiB (127 MiB)
  Used memory    : 1188 KiB
  Free memory    : 129756 KiB (126 MiB)
  Bitmap address : 0x00104980
  Bitmap size    : 4092 bytes
```

Why 297:

- 256 frames are the reserved first megabyte.
- The kernel image (including the 128 KiB bitmap and 16 KiB boot stack) spans
  about 41 frames.
- The Multiboot info and memory map happen to live in low memory in this QEMU
  configuration, so they are already covered by the 256 reserved frames.

The "127 MiB" display is integer division of 130,944 KiB by 1024. The exact
managed size is 127.875 MiB; the top of RAM is partly reserved by firmware.

---

## 6. Allocation API

All functions are declared in `src/pmm.h`.

| Function | Behaviour |
|----------|-----------|
| `void pmm_init(multiboot_info_t *mbi)` | Build the bitmap from the memory map and reserve critical ranges |
| `uint32_t pmm_alloc_frame(void)` | Scan from frame 0 for the first free bit, mark it used, return its physical address; returns `0` if none |
| `void pmm_free_frame(uint32_t address)` | Free the frame at a page-aligned address; ignores unaligned or out-of-range addresses |
| `void pmm_reserve_range(uint32_t start, uint32_t end)` | Mark a byte range used, page-rounded outward |
| `void pmm_free_range(uint32_t start, uint32_t end)` | Mark a byte range free, page-rounded inward, never below 1 MiB |
| `uint32_t pmm_total_frames(void)` | Number of managed frames |
| `uint32_t pmm_used_frames(void)` | Number of frames currently marked used |
| `uint32_t pmm_free_frames(void)` | `total - used` |
| `uint32_t pmm_bitmap_address(void)` | Physical address of the bitmap |
| `uint32_t pmm_bitmap_size(void)` | Bytes of bitmap actually needed for `total_frames` |

### 6.1 `pmm_alloc_frame`

```c
uint32_t pmm_alloc_frame(void)
{
    for (uint32_t frame = 0; frame < total_frames; frame++) {
        uint32_t word = frame / 32u;
        uint32_t mask = 1u << (frame % 32u);

        if ((bitmap[word] & mask) == 0) {
            bitmap[word] |= mask;
            used_frames++;
            return frame * PMM_PAGE_SIZE;
        }
    }
    return 0;
}
```

Properties:

- First-fit from the lowest frame.
- Returns a physical address (frame × 4096).
- Returns `0` on exhaustion. Address 0 is never a valid allocation anyway
  because low memory is reserved.
- O(total_frames) worst case; fine for a small kernel, but a free-list or
  next-fit hint would be faster at scale.
- The whole function is not interrupt-safe: if you call it from both an IRQ and
  normal code, you need `cli`/`sti` or a lock. The current shell only allocates
  from normal context (in fact, it does not allocate at all; the API is ready
  for future use).

### 6.2 `pmm_free_frame`

```c
void pmm_free_frame(uint32_t address)
{
    if (address & (PMM_PAGE_SIZE - 1u))
        return;                         // not page-aligned
    uint32_t frame = address / PMM_PAGE_SIZE;
    if (frame < total_frames)
        bitmap_mark_free(frame);
}
```

Freeing an already-free or reserved frame is harmless; `bitmap_mark_free` only
decrements `used_frames` if the bit was set.

---

## 7. Using the allocator

The shell does not currently allocate frames, but a typical use looks like:

```c
uint32_t frame = pmm_alloc_frame();
if (frame == 0) {
    vga_puts("Out of physical memory\n");
} else {
    /* frame is a physical address; with paging off, use it directly */
    uint8_t *ptr = (uint8_t *)frame;
    memset(ptr, 0, PMM_PAGE_SIZE);
    ...
    pmm_free_frame(frame);
}
```

Because there is no identity mapping problem yet (paging is off), the physical
address is directly dereferenceable. Once you enable paging, you will need a
virtual mapping to access allocated frames.

---

## 8. Edge cases handled

| Case | Handling |
|------|----------|
| `end <= start` | Ignored |
| Start below 1 MiB | Clamped up to 1 MiB on free; low memory always reserved |
| Unaligned range | Reserve rounds outward; free rounds inward |
| `end` above 4 GiB | Clamped to `0xFFFFF000` |
| 32-bit `start + len` overflow | Treated as reaching the 4 GiB cap |
| `addr_high != 0` | Entry ignored (not addressable without PAE) |
| Bad/short map entry (`size < 20`) | Iteration stops |
| No Multiboot info | 16 MiB default top, all used except the kernel is protected |
| No mmap but `mem_upper` | Fallback frees `[1 MiB, 1 MiB + mem_upper KiB)` |
| Frame beyond `total_frames` | Ignored |
| Freeing frame 0 / low memory | Low-memory bits can be cleared only if `pmm_free_range` is misused; the public free path never lowers the 1 MiB clamp |

---

## 9. Limitations and natural next steps

Current limitations:

- No virtual memory or paging.
- No heap; only whole 4 KiB frames.
- Bitmap is static and caps at 4 GiB.
- First-fit allocation is O(n).
- No per-process address spaces (there are no processes).
- No allocation auditing or guard pages.
- No frame zeroing on allocation.

Suggested progression:

1. **Frame zeroing** — add `pmm_alloc_frame_zeroed()` or `memset` after alloc.
2. **Next-fit hint** — start scanning from the last allocated frame.
3. **Paging** — build page directories/tables, map the kernel higher-half or
   identity-map the first N MiB, then treat `pmm_alloc_frame()` as a source of
   page-table backing frames.
4. **Heap** — implement `kmalloc`/`kfree` on top of a few allocated frames.
5. **Higher-half kernel** — link at `0xC0000000` with a physical load at 1 MiB.
6. **Memory map debugging** — a `mmap` shell command that prints each Multiboot
   entry.

---

## 10. Quick reference

```text
PMM_PAGE_SIZE      4096
PMM_MAX_FRAMES     1,048,576        (4 GiB / 4 KiB)
PMM_BITMAP_WORDS   32,768           (128 KiB)
PMM_LOW_MEMORY_END 0x00100000
PMM_MAX_ADDRESS    0xFFFFF000

bitmap[32768]      in .bss at 0x00104980 (current build)
kernel_start       0x00100000
kernel_end         0x00128AB0 (current build; shifts when code changes)
bitmap size used   ceil(total_frames / 32) * 4
```

Relevant constants live in `src/pmm.c`; the public API is in `src/pmm.h`.

Next: [04-drivers.md](04-drivers.md)
