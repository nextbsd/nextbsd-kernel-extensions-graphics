# sun4i_kms

KMS driver for the display engine of the Allwinner A64: DE2 mixers, TCON and
the DesignWare HDMI transmitter with its DDC. Packaged as
`AllwinnerDisplayKMS.kext`. HDMI only; no DSI, LVDS, RGB or CEC.

The driver is Linux v6.12.85's sun4i-drm, below `graphics/drivers/gpu/drm/`:

| file | license |
|---|---|
| `sun4i/sun4i_{drv,framebuffer,crtc,tcon,tcon_dclk,rgb}.c` and headers | GPL-2.0-or-later |
| `sun4i/sun4i_lvds.c` | GPL-2.0+ |
| `sun4i/sun8i_{mixer,ui_layer,vi_layer,csc}.c` | GPL-2.0-or-later |
| `sun4i/sun8i_{ui,vi}_scaler.c` | GPL-2.0 only (notice, no SPDX line) |
| `sun4i/sun8i_{dw_hdmi,hdmi_phy,hdmi_phy_clk}.c` | GPL-2.0+ |
| `bridge/synopsys/dw-hdmi.c` | GPL-2.0-or-later |
| `bridge/synopsys/dw-hdmi-i2s-audio.c` | GPL-2.0-only |
| `drm_of.c` | GPL-2.0-only |

Changes to these files are marked `DEVIATION` or `__FreeBSD__`; apart from
those, `dev->of_node` became `dev_of_node(dev)` because LinuxKPI's struct
device has no such member.

What this directory adds:

- `sun4i_kms_newbus.c`: newbus drivers that call the Linux probe functions.
  It also sets the video PLL to 297 MHz once. The mode filter in
  `sun8i_dw_hdmi.c` only lets modes through whose pixel clock divides that.
- `aw_de2_bus.c`: the bus the mixers and their clock unit sit on.
- `sun8i_hdmi_snd.c`: sound, in place of Linux's `hdmi-codec`, see below.

`../lkpi` supplies the rest of LinuxKPI: device-tree graph, regmap, regulators
and the clocks the driver implements itself.

The device tree needs no overlay: the nodes are enabled in the upstream
`sun50i-a64-pine64-plus` tree.

## Start of the display

The driver takes over the picture U-Boot left running. It reads the mode back
from the transmitter and offers it as the preferred one; when the console then
sets it, clocks, TCON, transmitter and PHY are left alone and only the mixer is
pointed at the new buffer, so the monitor sees no interruption. That is not done
if the monitor prefers another size that the driver can show, and the offer ends
when the monitor is unplugged. The kernel log says `kept the running link` when
it worked and `U-Boot's mode is not the one wanted` when it did not. Sound can
need one interruption later, see below.

## Sound

The transmitter's audio side belongs to this driver, as on Linux. It gives its
HDMI device a `pcm` child and offers it the callbacks of
`dw-hdmi-i2s-audio.c` through the interface in `aw_hdmi_snd.h`. The sound(4)
driver for the child, with the I2S controller behind it, is `AwHDMIAudio.kext`
in nextbsd-kernel-extensions. Neither kext needs the other to load, and the
order does not matter; without `AwHDMIAudio` there is a picture and no sound.

Sound follows the monitor: signaling comes from its EDID, and clock
regeneration, infoframe and I2S input are set up again with every mode set.
Each time the driver checks that the transmitter sees the I2S clock and resets
its input until it does.
A monitor whose EDID offers no sound gets DVI signaling and none.

Some monitors play sound all the same. `hw.sun4i_kms.force_hdmi_audio=1` is
the owner's word for that: HDMI signaling and sound whatever the EDID says,
assuming no more than 16 bit stereo PCM at 48 kHz. `dev.pcm.N.sink` then starts
with "forced:". A monitor that only understands DVI may show a wrong picture or
none; setting it back to 0 over the network returns to what the EDID says.
Such a monitor can stay silent if its link came up before sound ran, as it does
at boot. So when the sound driver has started and its clock is seen, the link
goes off for a second and comes back with sound. The log says `restarting the
link with sound`. Without `AwHDMIAudio` this never happens. The same is done for
any monitor that takes sound if U-Boot runs the link with DVI signaling.
A monitor whose EDID says HDMI gets TV modes as limited range RGB, marked so, as
HDMI wants it. One that is only forced stays at full range in every mode.

`aw_hdmi_snd.h` is also in nextbsd-kernel-extensions (`AwHDMIAudio/src/`).
Change both copies together and raise `AW_HDMI_SND_VERSION`.

`AwHDMIAudio` can also drive the transmitter on U-Boot's picture, with
`hw.aw_hdmi_audio.standalone=1`. This driver then refuses to start and says so.

## Tunables

- `hw.sun4i_kms.noedid_height`: preferred height for a monitor that gives no
  EDID. 1080 (default), 720, or 0 to leave it to DRM, whose modes the driver
  cannot show.
- `hw.sun4i_kms.force_hdmi_audio`: 0 (default) or 1, see Sound. In the kernel
  environment it holds from the first mode set on. As a sysctl it acts at once,
  with the screen black for a second or two so that the monitor locks on anew,
  and lasts until reboot. It stays in force through
  hot plug and changes of mode.
- `kern.vt.fb.modes.HDMI-A-1="1920x1080@60e"`: force the output on when the
  monitor does not signal hot plug either.

The module cannot be unloaded once its devices have attached.
