# lima

DRM driver for the ARM Mali-400 and Mali-450 ("Utgard") GPUs, first for the
Mali-400 MP2 of the Allwinner A64. Packaged as `MaliUtgard.kext`. It renders
only: the display is `sun4i_kms`, and Mesa's `kmsro` connects the two.

The driver is Linux v6.12.85's `drivers/gpu/drm/lima`, unmodified, in
`graphics/drivers/gpu/drm/lima/`:

| file | license |
|---|---|
| all except the two below | GPL-2.0 OR MIT |
| `lima_devfreq.h`, `lima_regs.h` | GPL-2.0 |
| `graphics/include/uapi/drm/lima_drm.h` | (GPL-2.0 WITH Linux-syscall-note) OR MIT |

`lima_devfreq.c` (GPL-2.0) is left out, see below.

What this directory adds:

- `lima_newbus.c`: the newbus driver that calls the Linux probe. It also sets
  the core clock to the rate of the device tree's operating point, when there is
  exactly one (432 MHz on the A64).
- `lima_lkpi.c`: interrupts, registers, clocks, resets and the supply, released
  on detach.
- `lima_prime.c`: CPU mappings of buffers imported from the display device.
- `lima_devfreq_none.c`: stands in for `lima_devfreq.c`.
- `lima_compat.h`: maps the Linux names to the above.

Not there:

- Frequency scaling and thermal cooling. LinuxKPI has no devfreq.
- Runtime power management. The GPU stays clocked while the kext is loaded.
- The `error` file with dumps of failed jobs. Failures are still logged.
- Machines with memory above 4 GB; the driver refuses to attach.

The A64's device tree needs no overlay: the GPU node has no `status` property,
which means enabled, and no `mali-supply`.

The kext depends on `AllwinnerDisplayKMS` so that the display becomes card0. If
the display driver loads but fails to attach, the GPU becomes card0 and X finds
no screen.

## Tunables

Set in the loader:

- `hw.lima.sched_timeout_ms`: job timeout, 0 for the default of 10000.
- `hw.lima.heap_init_nr_pages`: initial size of the tiler heap.
