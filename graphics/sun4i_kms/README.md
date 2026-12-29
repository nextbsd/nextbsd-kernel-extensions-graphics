# sun4i_kms

KMS driver for the display engine of the Allwinner A64: DE2 mixers, TCON and
the DesignWare HDMI transmitter with its DDC. Packaged as
`AllwinnerDisplayKMS.kext`. HDMI only; no DSI, LVDS, RGB, CEC or HDMI audio.

The driver is Linux v6.12.85's sun4i-drm, below `graphics/drivers/gpu/drm/`:

| file | license |
|---|---|
| `sun4i/sun4i_{drv,framebuffer,crtc,tcon,tcon_dclk,rgb}.c` and headers | GPL-2.0-or-later |
| `sun4i/sun4i_lvds.c` | GPL-2.0+ |
| `sun4i/sun8i_{mixer,ui_layer,vi_layer,csc}.c` | GPL-2.0-or-later |
| `sun4i/sun8i_{ui,vi}_scaler.c` | GPL-2.0 only (notice, no SPDX line) |
| `sun4i/sun8i_{dw_hdmi,hdmi_phy,hdmi_phy_clk}.c` | GPL-2.0+ |
| `bridge/synopsys/dw-hdmi.c` | GPL-2.0-or-later |
| `drm_of.c` | GPL-2.0-only |

Changes to these files are marked `DEVIATION` or `__FreeBSD__`; apart from
those, `dev->of_node` became `dev_of_node(dev)` because LinuxKPI's struct
device has no such member.

What this directory adds:

- `sun4i_kms_newbus.c`: newbus drivers that call the Linux probe functions.
  It also sets the video PLL to 297 MHz once. The mode filter in
  `sun8i_dw_hdmi.c` only lets modes through whose pixel clock divides that.
- `aw_de2_bus.c`: the bus the mixers and their clock unit sit on.

`../lkpi` supplies the rest of LinuxKPI: device-tree graph, regmap, regulators
and the clocks the driver implements itself.

The device tree needs no overlay: the nodes are enabled in the upstream
`sun50i-a64-pine64-plus` tree.

## Tunables

- `hw.sun4i_kms.noedid_height`: preferred height for a monitor that gives no
  EDID. 1080 (default), 720, or 0 to leave it to DRM, whose modes the driver
  cannot show.
- `kern.vt.fb.modes.HDMI-A-1="1920x1080@60e"`: force the output on when the
  monitor does not signal hot plug either.

The module cannot be unloaded once its devices have attached.
