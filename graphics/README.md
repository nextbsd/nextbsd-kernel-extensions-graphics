# graphics/ — vendored DRM pieces drm-kmod does not ship

Staging area for the virtual-GPU KMS work described in
[the graphics plan](https://pkgdemon.github.io/nextbsd-graphics-plan.html).

## Why this exists

drm-kmod (`6.12-lts`) builds the DRM core plus i915/amdgpu/radeon, but its
`drivers/gpu/drm/` holds **no** `tiny/` (bochs), no `virtio`, no `vmwgfx` — and,
more importantly, none of the GEM/KMS convenience helpers those small drivers
sit on. Verified against `6.12-lts` @ `01682db`:

| piece | in drm-kmod 6.12-lts? |
|---|---|
| `ttm/`, `drm_gem_ttm_helper`, atomic/format/fbdev helpers | present |
| `drm_simple_kms_helper.c` (+ header) | **missing** |
| `drm_gem_vram_helper.c` (+ header) | **missing** |
| `drm_gem_shmem_helper.c` | **missing entirely** — not in the tree at all; vendored here for virtio-gpu |
| `drm_fbdev_shmem.c` | present, **compiled by nothing** (`drm/Makefile` builds `drm_fbdev_ttm.c` and `drm_fbdev_client.c`) |
| `linux/virtio*.h`, LinuxKPI virtio | **missing from FreeBSD base**, not just drm-kmod — `sys/compat/linuxkpi` has no virtio at all |
| `drm_gem_framebuffer_helper.c` | **a 76-line stub** — implements 3 of the functions its own header declares; `drm_gem_fb_create` is absent |

So the plan's central finding holds at 6.12: *the cost of a small virtual-GPU
driver is the helper layer, not the driver*.

## Layout

    drivers/gpu/drm/   Linux v6.12 sources; the helpers are verbatim, drivers
                       carry FreeBSD deltas in #ifdef __FreeBSD__ blocks --
                       the same convention drm-kmod uses for its own vendored
                       Linux sources
    include/drm/       their headers, verbatim
    include/linux/     LinuxKPI additions (virtio*.h) -- ours, not vendored
    include/asm/       likewise (asm/page.h, for vmwgfx)
    include/uapi/      Linux uapi headers, verbatim
    drm_extra_helpers/ FreeBSD module: simple-KMS, VRAM GEM, shadow planes
    drm_shmem_helpers/ FreeBSD module: shmem GEM + fbdev-over-shmem
    linuxkpi_virtio/   FreeBSD module: the LinuxKPI virtio shim
    bochs/             \
    vboxvideo/          > driver modules: Makefile + kld glue
    virtio_gpu_drm/    /
    vmwgfx/            non-gating build, wrapped as VMwareGraphics.kext -- see "vmwgfx" below

Each helper `.ko` compiles its helpers **once** and exports them. Bundling them
per-driver would make two drivers collide on `EXPORT_SYMS`, which is why the
plan calls for shared modules.

The helpers are split across two modules rather than one because
`drm_extra_helpers` is load-bearing: the boot test requires
`IOGraphicsExtras.kext`, since `BochsGraphics` resolves through it. Adding
unproven code to it would let a compile error in a new helper take down a
driver that already works.

## Licensing

Vendored files keep their upstream SPDX line; there is no single licence across
`graphics/`, and no invariant that there should be:

| what | licence |
|---|---|
| DRM helpers (`drm_simple_kms_helper.c`, `drm_gem_vram_helper.c`, `drm_gem_atomic_helper.c`, `drm_gem_framebuffer_helper.c`), `tiny/bochs.c` | GPL-2.0-or-later |
| `vboxvideo/` | MIT |
| `drivers/gpu/drm/virtio/` | MIT (the X11-style Red Hat header), except `virtgpu_submit.c` which is SPDX MIT |
| `drivers/gpu/drm/vmwgfx/` (65 files, Linux v6.12.85) | SPDX `GPL-2.0 OR MIT` on 63 files; `vmwgfx_msg_x86.h` is SPDX `GPL-2.0+ OR MIT`; `ttm_object.h` has no SPDX line and carries only the VMware permission-notice header (MIT wording) |
| `lib/genalloc.c`, `drm_gem_shmem_helper.c` | **GPL-2.0-only** |
| our own code — the virtio shim, every `*_freebsd.c` glue file, `virtgpu_trace.h` | BSD-2-Clause, as is the repo |

Two consequences worth stating plainly, because an earlier version of this file
asserted "or-later" as an invariant and the tree did not hold it —
`lib/genalloc.c` has been GPL-2.0-only and shipping inside `VBoxGraphics.kext`
since PR #32:

- **For shipping, this changes nothing.** The combined `.ko` is conveyed under
  GPL-2.0 either way, because it is vendored Linux; corresponding source is
  public; nothing here is GPLv3.
- **For upstreaming, it decides one thing.** FreeBSD base will not take GPL
  code into `sys/`, so a GPL-2.0-only helper can never go there. The virtio
  shim is deliberately BSD-2-Clause for exactly that reason: it is the piece
  that plausibly belongs in base, and keeping it clean costs nothing today.

`virtgpu_vram.c` is not vendored. It is the one GPL-2.0-only file in the
virtio-gpu driver, and it implements host-visible blob resources, which need a
`get_shm_region` bus method FreeBSD's virtio bus does not have — so the two
reasons to leave it out agree.

## Measured linuxkpi gaps (bochs)

From the CI build log, not estimated:

| gap | resolution |
|---|---|
| `pdev->resource[N].flags` | LinuxKPI's `struct pci_dev` has no `resource[]`; use `pci_resource_flags()`, which it does provide |
| `request_region()` for the legacy VBE ioports | absent from LinuxKPI. That path only runs on devices with no MMIO BAR; qemu stdvga, `-device bochs-display` and Simics all have one, so the FreeBSD build refuses such a device rather than driving unclaimed ports |
| `sysctl___hw_bochs` undeclared | `-DDRM_SYSCTL_PARAM_PREFIX=_bochs` needs a `SYSCTL_NODE(_hw, …, bochs)` **in the same TU as the module params** — bochs.c has `module_param_named(modeset, …)`, so it goes there, not in the glue file |
| `VGA_ATT_W` / `VGA_IS1_RC` / `VGA_MIS_COLOR` undeclared | FreeBSD's linuxkpi *does* ship `video/vga.h` (19 lines, `common/include/`), but only carries `VGA_MIS_W` of the four bochs needs. It wins the include search, so bochs.c supplements the missing three rather than shadowing it |
| `drm_device` has no `anon_inode` (**the VRAM helper's only gap**) | drm-kmod's `ttm_device_init()` takes `void *dummy` where Linux takes `struct address_space *`; `radeon_ttm.c` passes `NULL`, and the helper now does the same |

## Status

| piece | state |
|---|---|
| `drm_extra_helpers` | **shipping**, both arches (`IOGraphicsExtras.kext`) |
| `bochs` | **shipping**, amd64 — loads, binds `1234:1111` and drives the framebuffer in the CI boot guest |
| `vboxvideo` | **shipping**, amd64 — compile + kext packaging proven; attach proven on a real VirtualBox guest |
| `drm_shmem_helpers` | compile-only, non-gating, both arches |
| `linuxkpi_virtio` | compile-only, non-gating, both arches |
| `virtio_gpu_drm` | compile-only, non-gating, both arches |
| `vmwgfx` | non-gating build, both arches, wrapped as `VMwareGraphics.kext` (`15ad:0405`, `15ad:0406`) — attaches and runs the Desktop on VirtualBox amd64 (BIOS and UEFI) and arm64; not tried on VMware (see "vmwgfx" below) |

The three new steps exist to *measure*, in the same shape the bochs and
vboxvideo steps started in: they print missing headers, undeclared identifiers,
incomplete types and undefined symbols from the build log, so the plan's
estimates become a task list. Nothing new is packaged as a kext yet.

virtio-gpu is the first driver here where the **arm64** leg is the point rather
than a bonus. qemu's arm64 `virt` machine has no VGA device for bochs to bind
(`ArmVirtQemu.dsc` ships `QemuRamfbDxe` and `VirtioGpuDxe`, not
`QemuVideoDxe`), and VirtualBox guests are x86 — so on arm64 this is the only
candidate for `/dev/dri/card0`. It matters equally on amd64, where a QEMU/KVM
guest gets the same driver and the existing boot test can actually exercise it.

What is **not** proven yet, in dependency order:

1. that the three modules compile at all (this PR measures it),
2. that they `kldload` — symbols resolve at load, not at link, so
   `tools/check-kext-symbols.py` is the gate once they are packaged,
3. that the newbus attach in `virtio_gpu_drm_freebsd.c` binds — in particular
   that `lkpinew_pci_dev()` on the virtio-pci parent gives the vendored code a
   `struct device` complete enough for `drm_dev_alloc()` and the
   `efifb` → `drmfb` handover,
4. that KMS comes up, and only then that VIRGL negotiates and Mesa's virgl
   binds.

Userspace needs no work for any of it: Mesa already builds the virgl Gallium
driver unconditionally on both architectures, and `libdrm` installs
`virtgpu_drm.h` on both.

## vmwgfx (nextbsd/nextbsd#842)

The VMware SVGA driver, for VirtualBox's default display adapter (VMSVGA, PCI
`15ad:0405`) and for VMware guests (`15ad:0405` on x86, SVGA3 `15ad:0406` on
arm64). Vendored from Linux v6.12.85 to match drm-kmod `drm_v6.12.85_3`. The
uapi header `drm/vmwgfx_drm.h` is not vendored: drm-kmod ships it,
byte-identical.

Unlike bochs, vboxvideo and virtio-gpu it needs none of the helper modules. It
brings its own TTM managers and planes and sits on `drm.ko`, `ttm.ko` and
`dmabuf.ko` directly.

### Measured (CI probe, clang 19, `-Werror`)

| | amd64 | arm64 |
|---|---|---|
| sources compiled | 38 of 38 | 38 of 38 |
| compiler errors | 0 | 0 |
| `vmwgfx.ko` links | yes | yes |
| undefined symbols resolvable by kernel + drm + ttm + dmabuf | all 347 | all 346 |

### Tested (2026-12-06, live Desktop image 27.0.0-225, kext copied in)

| | VirtualBox 7.2.6, amd64 guest | VirtualBox 7.2.22, arm64 guest |
|---|---|---|
| device | `15ad:0405` SVGA II, I/O ports + FIFO | `15ad:0406` SVGA3, MMIO, no FIFO |
| attach | yes, legacy BIOS and UEFI | yes (UEFI) |
| console hand-over | `vga` -> `drmfb` (BIOS), `efifb` -> `drmfb` (UEFI) | `efifb` -> `drmfb` |
| interrupt | INTx | INTx |
| WindowServer | starts, 1280x800, Desktop comes up | same |
| mode change from the guest | 1600x900 | 1920x1080 |
| loaded by kextd on the PCI match | yes | not tried |
| cursor image path | `SVGA_CMD_DEFINE_ALPHA_CURSOR` | cursor MOB |
| cursor position path | FIFO cursor bypass 3 | `SVGA_REG_CURSOR_X/Y/ON` |
| pointer: shape changes reach the host (arrow, I-beam), hot spot, absolute and relative motion, after a mode change | yes | yes (absolute only: the guest has a USB tablet) |

The pointer was checked through VirtualBox's own state (`debugvm info
vmsvga`, and the pointer shape its API hands a frontend) on headless VMs, not
by eye in a VM window. A hardware cursor is not part of a headless
screenshot.

Not tested: VMware (Workstation, Fusion, ESXi); a boot from an image that
already contains the kext; an installed system; 3D.

### Not compiled

`vmwgfx_msg.c` — the VMware backdoor RPC channel (host log, guestinfo, the MSG
ioctl) and mksGuestStats. It needs `<asm/vmware.h>`'s `vmware_hypercall1..7`
and the high-bandwidth variants, `<linux/objtool.h>`, `strncpy_from_user()` and
`task_pgrp_vnr()`, none of which LinuxKPI has. `vmwgfx_freebsd.c` supplies its
eight entry points as "no backdoor" stubs. The driver disables the backdoor by
itself on a hypervisor that is not VMware, so on VirtualBox nothing is lost; on
VMware the host log line, the simulated-vblank guestinfo query and the
MSG/MKSSTAT ioctls are.

### Gaps closed here

| gap | needed by | how |
|---|---|---|
| `linux/rbtree_types.h`, `linux/hrtimer_types.h`, `linux/fsnotify.h`, `asm/page.h` absent | `vmwgfx_bo.h`, `vmwgfx_vkms.h`, `vmwgfx_stdu.c`, `vm_basic_types.h`, `vmwgfx_mksstat.h` | headers under `include/` |
| `atomic64_t` not visible through `linux/types.h` | `vm_basic_types.h` | guarded `#include <linux/atomic.h>` |
| `PCI_VENDOR_ID_VMWARE`, `LIST_HEAD_INIT`, `VM_RAND_READ`, `LINUX_VERSION_MAJOR/PATCHLEVEL/SUBLEVEL`, `idr_init_base()`, `dma_get_max_seg_size()` | `vmwgfx_drv.c`, `vmwgfx_validation.h`, `vmwgfx_page_dirty.c`, `ttm_object.c`, `vmwgfx_ttm_buffer.c` | `vmwgfx/vmwgfx_freebsd.h` |
| `devm_memremap()` (SVGA II FIFO BAR) | `vmwgfx_drv.c` | `memremap()` + `lkpi_devm_add_action()` |
| `dma_buf_mmap()` | `vmwgfx_gem.c` | returns `-ENODEV`: mmap of an *imported* dma-buf is unsupported |
| `inl()`/`outl()` on arm64 | `vmwgfx_drv.h` (`vmw_read`/`vmw_write`, IRQ status) | compile-only stubs; arm64 is SVGA3, MMIO only |
| `hypervisor_is_type(X86_HYPER_VMWARE)` | `vmwgfx_drv.c` | `vm_guest == VM_GUEST_VMWARE` |
| `drm_device::anon_inode` | `vmwgfx_drv.c` | `NULL`, as radeon and the VRAM helper pass |
| `drm_module_pci_driver()`, one-argument `MODULE_VERSION`, driver name | `vmwgfx_drv.c` | `LKPI_DRIVER_MODULE`, `.name = "drmn"`, as bochs and vboxvideo |
| `wp_shared_mapping_range()`, `clean_record_shared_mapping_range()`, `unmap_shared_mapping_range()`, `page_mkwrite`/`pfn_mkwrite` vm_ops | `vmwgfx_page_dirty.c`, `vmwgfx_gem.c` | every page of a tracked buffer is reported dirty on each scan; MKWRITE mode is never selected; unmap goes through `drm_vma_node_unmap()` |
| `struct page::lru` | `vmwgfx_validation.c` | a list node per page |
| `dma_buf->file->f_count` is a native `refcount(9)` count | `ttm_object.c` | `refcount_acquire_if_not_zero()` |
| `drm_file::pid` is a `pid_t`; no `PIDTYPE_TGID` | `vmwgfx_gem.c` (debugfs) | prints the pid only |
| `hrtimer_forward_now()` returns nothing; `struct hrtimer` has no `node.expires` | `vmwgfx_vkms.c` | overrun count fixed at 1; expiry approximated as now + one period |
| VRAM BAR pfns have no `vm_page` | `vmwgfx_drv.c` | `vm_phys_fictitious_reg_range()`, the same fix as the VRAM GEM helper |

Found by loading it, each one a failed attach or a panic until fixed:

| gap | symptom | how |
|---|---|---|
| `devm_ioremap()` is a LinuxKPI inline returning NULL | arm64: "Failed mapping registers mmio memory" | `ioremap()` + a devres action, in `vmwgfx_freebsd.h` |
| `pci_alloc_irq_vectors(PCI_IRQ_ALL_TYPES)` returns `-ENOSPC` for a device with no MSI capability, without trying INTx | "IRQ's are unavailable, nvec: -28" | ask again for `PCI_IRQ_INTX` alone |
| `dma_pool_zalloc()` passes `M_ZERO` to UMA, which zeroes the pool's bookkeeping object, not the buffer | NULL from the first call, then `panic: pctrie_insert_lookup_strict: key 0 is already present` | allocate without the flag, `memset()` the buffer |
| `dma_get_max_seg_size()` stand-in answered `UINT_MAX`; `__sg_alloc_table_from_pages()` wants a page-aligned `max_segment` | "Unable to initialize guest Memory OBjects" (`-EINVAL`) | round down to a page |
| upstream logs three "unsupported hypervisor" errors on anything that is not VMware | console noise on VirtualBox | one info line when `vm_guest == VM_GUEST_VBOX` |

### Gaps still open

| gap | size | plan |
|---|---|---|
| VMware hosts | — | untested; nothing here is VirtualBox-specific, but nothing has run there |
| A failed attach on VirtualBox arm64 took the VM down | — | seen twice while the gaps above were open: the driver's error unwind after a failed `vmw_request_device_late()` made VirtualBox 7.2.22 itself crash (NULL dereference in its device code on a register write). Not seen once attach succeeds. Unload has not been tried |
| Resize when the VM window is resized | medium | the device only suggests a size; Linux guests act on it through a user-space helper that calls the driver's update-layout ioctl. Until something does that here, the mode is changed from the guest (Displays, `wsctl displays`) |
| Real dirty tracking | large | walk the pmap of the object's mappings (`pmap_is_modified()` / `pmap_remove_write()`), or a FreeBSD write-notify hook; until then tracked buffers are uploaded whole |
| Backdoor on VMware hosts | small on x86, medium on arm64 | x86: FreeBSD's own `vmware_hvcall()` (`x86/include/vmware.h`) covers the low-bandwidth calls; the `rep ins/outs` high-bandwidth path and the arm64 `mrs`-trap calls in `vmwgfx_msg_arm64.h` need writing or porting |
| `dma_buf_mmap()` | small | add to drm-kmod's dma-buf |
| vkms vblank timestamps | small | an absolute expiry in LinuxKPI's `struct hrtimer`; only reachable with the backdoor |

### Cursor

All three paths are compiled; none is dropped.

| path | used when | needs |
|---|---|---|
| image: cursor MOB | `SVGA_CAP2_CURSOR_MOB` and MOBs (guest-backed objects) | a TTM buffer + kernel map |
| image: `SVGA_CMD_DEFINE_ALPHA_CURSOR` | otherwise | a FIFO or command-buffer reservation |
| position: `SVGA_REG_CURSOR4_*` | `SVGA_CAP2_EXTRA_REGS` | register writes |
| position: FIFO cursor bypass 3 | `SVGA_FIFO_CAP_CURSOR_BYPASS_3` | writes into the mapped FIFO |
| position: `SVGA_REG_CURSOR_X/Y/ON` | otherwise | register writes |
| cursor-bypass ioctl, legacy hotspot | userspace asks | nothing platform-specific |

One thing a compositor must know: the driver sets `DRIVER_CURSOR_HOTSPOT`, and
drm-kmod's `drm_plane.c` then hides the cursor plane from an **atomic** client
that has not set `DRM_CLIENT_CAP_CURSOR_PLANE_HOTSPOT`. A client that sees no
cursor plane on this device has to set that cap (or use the legacy cursor
ioctl).
