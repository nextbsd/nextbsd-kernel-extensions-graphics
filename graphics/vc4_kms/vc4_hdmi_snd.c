/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * HDMI audio on BCM2712 as a sound(4) pcm device, one per vc4_hdmi instance
 * (nextbsd-kernel-extensions-graphics#138).
 *
 * Upstream registers an ASoC card whose CPU DAI is the HDMI MAI FIFO, fed by
 * snd_dmaengine_pcm. FreeBSD has neither, so this replaces both: vc4_hdmi.c
 * keeps upstream's register programming (MAI, N/CTS, the audio infoframe)
 * behind vc4_hdmi_snd_ops, and this file is the pcm channel plus the DMA.
 *
 * The MAI takes IEC 60958 subframes, not PCM. On Linux alsa-lib's iec958
 * plugin frames the samples in user space; here the driver does it: the
 * sound buffer holds S32_LE stereo, and a separate DMA ring of the same size
 * holds the framed words the controller reads. A stereo frame is 8 bytes in
 * both, so slot k of one maps to slot k of the other.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/module.h>
#include <sys/mutex.h>
#include <sys/sysctl.h>
#include <sys/taskqueue.h>

#include <machine/bus.h>

#include <dev/ofw/ofw_bus.h>
#include <dev/ofw/ofw_bus_subr.h>
#include <dev/ofw/openfirm.h>

#ifdef HAVE_KERNEL_OPTION_HEADERS
#include "opt_snd.h"
#endif

#include <dev/sound/pcm/sound.h>

#include "mixer_if.h"

#include "bcm2712_dma.h"
#include "vc4_hdmi_snd.h"

/*
 * One IEC 60958 channel-status block is 192 frames. Making every DMA period
 * a whole number of blocks lets each period start a block, so a period can be
 * re-encoded at any time without tracking the block position across wraps.
 */
#define	VC4SND_IEC_FRAMES	192
#define	VC4SND_FRAMESZ		8	/* S32_LE stereo, or two subframes */
#define	VC4SND_BLKALIGN		(VC4SND_IEC_FRAMES * VC4SND_FRAMESZ)
#define	VC4SND_BUFSZ		(VC4SND_BLKALIGN * 32)

#define	IEC_PRE_B		0x08	/* block start, matches MAI B frame id */
#define	IEC_PRE_M		0x02	/* left */
#define	IEC_PRE_W		0x04	/* right */

/* Consumer channel status, byte 0 to 4 (IEC 60958-3). */
#define	IEC_AES0_NOT_COPYRIGHT	0x04
#define	IEC_AES1_PCM_CODER	0x82	/* original, PCM encoder/decoder */
#define	IEC_AES4_24BIT		0x0b	/* max word length 24, 24 bits */

static const struct {
	uint32_t	rate;
	uint8_t		aes3;
} vc4snd_rates[] = {
	{  32000, 0x03 },
	{  44100, 0x00 },
	{  48000, 0x02 },
	{  88200, 0x08 },
	{  96000, 0x0a },
	{ 176400, 0x0c },
	{ 192000, 0x0e },
};

static uint32_t vc4snd_fmt[] = {
	SND_FORMAT(AFMT_S32_LE, 2, 0),
	0
};

static struct pcmchan_caps vc4snd_caps = {
	32000, 192000, vc4snd_fmt, 0
};

struct vc4snd_softc {
	device_t		dev;
	struct mtx		mtx;
	struct vc4_hdmi_snd_args args;
	struct bcm2712_dma_chan	*dma;
	phandle_t		dma_xref;
	uint32_t		dma_spec;

	struct pcm_channel	*channel;
	struct snd_dbuf		*buffer;
	uint8_t			*swbuf;		/* what sound(4) fills */
	uint32_t		spd;
	unsigned int		blksz;
	unsigned int		blkcnt;

	bus_dma_tag_t		ring_tag;
	bus_dmamap_t		ring_map;
	uint32_t		*ring;		/* what the DMA reads */
	bus_addr_t		ring_paddr;

	/*
	 * The HDMI side takes sleepable LinuxKPI locks, which must not be
	 * taken under the channel mutex trigger runs with, so starting and
	 * stopping the link happens in a task that reconciles hw_on with
	 * want_run.
	 */
	struct task		task;
	bool			want_run;
	bool			hw_on;
	bool			dma_on;
	bool			plugged;
	unsigned int		playing;	/* slot the DMA reads now */
	uint8_t			status[24];
};

static void
vc4snd_ring_load(void *arg, bus_dma_segment_t *segs, int nseg, int error)
{

	if (error == 0) {
		*(bus_addr_t *)arg = segs[0].ds_addr;
	}
}

static inline uint32_t
vc4snd_subframe(int32_t sample, uint32_t preamble, uint32_t cbit)
{
	uint32_t d;

	/* Audio in bits 4-27, MSB at 27; V and U stay 0. */
	d = ((uint32_t)sample >> 4) & 0x0ffffff0u;
	d |= cbit << 30;
	/* Even parity over bits 4-30. */
	d |= (uint32_t)(__builtin_popcount(d & 0x7ffffff0u) & 1) << 31;
	return (d | preamble);
}

static void
vc4snd_encode_slot(struct vc4snd_softc *sc, unsigned int slot)
{
	const int32_t *src;
	uint32_t *dst, cbit;
	unsigned int f, fi, frames;

	src = (const int32_t *)(sc->swbuf + slot * sc->blksz);
	dst = sc->ring + slot * sc->blksz / sizeof(uint32_t);
	frames = sc->blksz / VC4SND_FRAMESZ;
	for (f = 0; f < frames; f++) {
		fi = f % VC4SND_IEC_FRAMES;
		cbit = (sc->status[fi >> 3] >> (fi & 7)) & 1;
		dst[2 * f] = vc4snd_subframe(src[2 * f],
		    fi == 0 ? IEC_PRE_B : IEC_PRE_M, cbit);
		dst[2 * f + 1] = vc4snd_subframe(src[2 * f + 1], IEC_PRE_W,
		    cbit);
	}
}

/* Everything but the slot being played, which the DMA may be reading. */
static void
vc4snd_encode_ahead(struct vc4snd_softc *sc)
{
	unsigned int i;

	mtx_assert(&sc->mtx, MA_OWNED);
	for (i = 1; i < sc->blkcnt; i++) {
		vc4snd_encode_slot(sc, (sc->playing + i) % sc->blkcnt);
	}
	bus_dmamap_sync(sc->ring_tag, sc->ring_map, BUS_DMASYNC_PREWRITE);
}

static void
vc4snd_dma_intr(void *arg)
{
	struct vc4snd_softc *sc = arg;
	bus_addr_t src;

	mtx_lock(&sc->mtx);
	if (!sc->dma_on) {
		mtx_unlock(&sc->mtx);
		return;
	}
	src = bcm2712_dma_get_src(sc->dma);
	/* After the last period SRC can still point at the end of the ring. */
	if (src >= sc->ring_paddr &&
	    src <= sc->ring_paddr + sc->blkcnt * sc->blksz) {
		sc->playing = (src - sc->ring_paddr) / sc->blksz % sc->blkcnt;
	}
	mtx_unlock(&sc->mtx);

	/* Lets the feeder refill what has been played. */
	chn_intr(sc->channel);

	mtx_lock(&sc->mtx);
	if (sc->dma_on) {
		vc4snd_encode_ahead(sc);
	}
	mtx_unlock(&sc->mtx);
}

static void
vc4snd_set_status(struct vc4snd_softc *sc, uint32_t rate)
{
	unsigned int i;

	memset(sc->status, 0, sizeof(sc->status));
	sc->status[0] = IEC_AES0_NOT_COPYRIGHT;
	sc->status[1] = IEC_AES1_PCM_CODER;
	for (i = 0; i < nitems(vc4snd_rates); i++) {
		if (vc4snd_rates[i].rate == rate) {
			sc->status[3] = vc4snd_rates[i].aes3;
		}
	}
	sc->status[4] = IEC_AES4_24BIT;
}

static void
vc4snd_task(void *arg, int pending __unused)
{
	struct vc4snd_softc *sc = arg;
	const struct vc4_hdmi_snd_ops *ops = sc->args.ops;
	bool want, on, plugged;
	uint32_t rate;
	int error;

	mtx_lock(&sc->mtx);
	want = sc->want_run;
	on = sc->hw_on;
	plugged = sc->plugged;
	rate = sc->spd;
	mtx_unlock(&sc->mtx);

	if (want && !on) {
		if (!plugged) {
			device_printf(sc->dev, "no display connected\n");
			return;
		}
		if (sc->dma == NULL) {
			sc->dma = bcm2712_dma_claim(sc->dma_xref, sc->dma_spec,
			    vc4snd_dma_intr, sc);
			if (sc->dma == NULL) {
				device_printf(sc->dev,
				    "no DMA channel (bcm2712_dma not attached?)\n");
				return;
			}
		}
		error = ops->startup(sc->args.hdmi);
		if (error != 0) {
			device_printf(sc->dev,
			    "HDMI link refused audio (%d), sink is not HDMI?\n",
			    error);
			return;
		}
		mtx_lock(&sc->mtx);
		vc4snd_set_status(sc, rate);
		mtx_unlock(&sc->mtx);
		error = ops->prepare(sc->args.hdmi, rate, 2, sc->status);
		if (error != 0) {
			device_printf(sc->dev, "cannot set up %u Hz (%d)\n",
			    rate, error);
			ops->shutdown(sc->args.hdmi);
			return;
		}

		mtx_lock(&sc->mtx);
		sc->hw_on = true;
		/* Stopped again while the link came up. */
		if (!sc->want_run) {
			mtx_unlock(&sc->mtx);
			taskqueue_enqueue(taskqueue_thread, &sc->task);
			return;
		}
		sc->playing = 0;
		vc4snd_encode_slot(sc, 0);
		vc4snd_encode_ahead(sc);
		error = bcm2712_dma_start_cyclic(sc->dma, sc->ring_paddr,
		    sc->blksz, sc->blkcnt, sc->args.mai_data);
		if (error == 0) {
			sc->dma_on = true;
		}
		mtx_unlock(&sc->mtx);
		if (error != 0) {
			device_printf(sc->dev, "cannot start DMA (%d)\n",
			    error);
		}
	} else if (!want && on) {
		ops->shutdown(sc->args.hdmi);
		mtx_lock(&sc->mtx);
		sc->hw_on = false;
		mtx_unlock(&sc->mtx);
	}
}

/* Channel interface. */

static void *
vc4snd_chan_init(kobj_t obj, void *devinfo, struct snd_dbuf *b,
    struct pcm_channel *c, int dir)
{
	struct vc4snd_softc *sc = devinfo;

	if (dir != PCMDIR_PLAY) {
		return (NULL);
	}
	sc->channel = c;
	sc->buffer = b;
	sc->spd = 48000;
	if (sndbuf_setup(b, sc->swbuf, VC4SND_BUFSZ) != 0) {
		return (NULL);
	}
	sc->blksz = VC4SND_BLKALIGN * 2;
	sc->blkcnt = VC4SND_BUFSZ / sc->blksz;
	return (sc);
}

static int
vc4snd_chan_setformat(kobj_t obj, void *data, uint32_t format)
{

	return (format == vc4snd_fmt[0] ? 0 : EINVAL);
}

static uint32_t
vc4snd_chan_setspeed(kobj_t obj, void *data, uint32_t speed)
{
	struct vc4snd_softc *sc = data;
	uint32_t best;
	unsigned int i;

	best = vc4snd_rates[0].rate;
	for (i = 1; i < nitems(vc4snd_rates); i++) {
		if (abs((int)vc4snd_rates[i].rate - (int)speed) <
		    abs((int)best - (int)speed)) {
			best = vc4snd_rates[i].rate;
		}
	}
	mtx_lock(&sc->mtx);
	sc->spd = best;
	mtx_unlock(&sc->mtx);
	return (best);
}

static uint32_t
vc4snd_chan_setblocksize(kobj_t obj, void *data, uint32_t blksz)
{
	struct vc4snd_softc *sc = data;
	unsigned int cnt;

	blksz = roundup(blksz, VC4SND_BLKALIGN);
	blksz = MIN(MAX(blksz, VC4SND_BLKALIGN), VC4SND_BUFSZ / 2);
	cnt = MIN(VC4SND_BUFSZ / blksz, BCM2712_DMA_MAXPERIODS);

	mtx_lock(&sc->mtx);
	if (sc->dma_on) {
		/* The ring is laid out for the running geometry. */
		blksz = sc->blksz;
		cnt = sc->blkcnt;
	}
	sc->blksz = blksz;
	sc->blkcnt = cnt;
	mtx_unlock(&sc->mtx);

	sndbuf_resize(sc->buffer, cnt, blksz);
	return (blksz);
}

static int
vc4snd_chan_trigger(kobj_t obj, void *data, int go)
{
	struct vc4snd_softc *sc = data;

	if (!PCMTRIG_COMMON(go)) {
		return (0);
	}

	mtx_lock(&sc->mtx);
	if (go == PCMTRIG_START) {
		sc->want_run = true;
	} else {
		sc->want_run = false;
		if (sc->dma_on) {
			bcm2712_dma_stop(sc->dma);
			sc->dma_on = false;
		}
	}
	mtx_unlock(&sc->mtx);
	taskqueue_enqueue(taskqueue_thread, &sc->task);
	return (0);
}

static uint32_t
vc4snd_chan_getptr(kobj_t obj, void *data)
{
	struct vc4snd_softc *sc = data;
	uint32_t ptr;

	mtx_lock(&sc->mtx);
	ptr = sc->playing * sc->blksz;
	mtx_unlock(&sc->mtx);
	return (ptr);
}

static struct pcmchan_caps *
vc4snd_chan_getcaps(kobj_t obj, void *data)
{

	return (&vc4snd_caps);
}

static kobj_method_t vc4snd_chan_methods[] = {
	KOBJMETHOD(channel_init,		vc4snd_chan_init),
	KOBJMETHOD(channel_setformat,		vc4snd_chan_setformat),
	KOBJMETHOD(channel_setspeed,		vc4snd_chan_setspeed),
	KOBJMETHOD(channel_setblocksize,	vc4snd_chan_setblocksize),
	KOBJMETHOD(channel_trigger,		vc4snd_chan_trigger),
	KOBJMETHOD(channel_getptr,		vc4snd_chan_getptr),
	KOBJMETHOD(channel_getcaps,		vc4snd_chan_getcaps),
	KOBJMETHOD_END
};
CHANNEL_DECLARE(vc4snd_chan);

/*
 * Mixer interface. HDMI has no volume control of its own; SD_F_SOFTPCMVOL
 * makes sound(4) scale the samples for "pcm", and "vol" is its parent.
 */

static int
vc4snd_mixer_init(struct snd_mixer *m)
{

	mix_setdevs(m, SOUND_MASK_VOLUME);
	mix_setrealdev(m, SOUND_MIXER_VOLUME, SOUND_MIXER_NONE);
	mix_setparentchild(m, SOUND_MIXER_VOLUME, SOUND_MASK_PCM);
	return (0);
}

static int
vc4snd_mixer_set(struct snd_mixer *m, unsigned dev, unsigned left,
    unsigned right)
{

	return (left | (right << 8));
}

static uint32_t
vc4snd_mixer_setrecsrc(struct snd_mixer *m, uint32_t src)
{

	return (0);
}

static kobj_method_t vc4snd_mixer_methods[] = {
	KOBJMETHOD(mixer_init,		vc4snd_mixer_init),
	KOBJMETHOD(mixer_set,		vc4snd_mixer_set),
	KOBJMETHOD(mixer_setrecsrc,	vc4snd_mixer_setrecsrc),
	KOBJMETHOD_END
};
MIXER_DECLARE(vc4snd_mixer);

/* Device. */

static int
vc4snd_sysctl_connected(SYSCTL_HANDLER_ARGS)
{
	struct vc4snd_softc *sc = arg1;
	int val;

	val = sc->args.ops->has_sink(sc->args.hdmi) ? 1 : 0;
	return (sysctl_handle_int(oidp, &val, 0, req));
}

static int
vc4snd_probe(device_t dev)
{
	const struct vc4_hdmi_snd_args *args = device_get_ivars(dev);

	if (args == NULL) {
		return (ENXIO);
	}
	device_set_descf(dev, "vc4 HDMI %d", args->port);
	return (BUS_PROBE_SPECIFIC);
}

static void
vc4snd_free(struct vc4snd_softc *sc)
{

	if (sc->dma != NULL) {
		bcm2712_dma_release(sc->dma);
	}
	if (sc->ring != NULL) {
		bus_dmamap_unload(sc->ring_tag, sc->ring_map);
		bus_dmamem_free(sc->ring_tag, sc->ring, sc->ring_map);
	}
	if (sc->ring_tag != NULL) {
		bus_dma_tag_destroy(sc->ring_tag);
	}
	free(sc->swbuf, M_DEVBUF);
	mtx_destroy(&sc->mtx);
	free(sc, M_DEVBUF);
}

static int
vc4snd_attach(device_t dev)
{
	struct vc4snd_softc *sc;
	char status[SND_STATUSLEN];
	uint32_t dmas[8];
	phandle_t node;
	int error, idx;

	sc = malloc(sizeof(*sc), M_DEVBUF, M_WAITOK | M_ZERO);
	sc->dev = dev;
	sc->args = *(const struct vc4_hdmi_snd_args *)device_get_ivars(dev);
	sc->plugged = true;
	mtx_init(&sc->mtx, device_get_nameunit(dev), "vc4_hdmi audio",
	    MTX_DEF);
	TASK_INIT(&sc->task, 0, vc4snd_task, sc);

	/* The HDMI node names its MAI DMA as "audio-rx": <&dma40 spec>. */
	node = ofw_bus_get_node(device_get_parent(dev));
	if (ofw_bus_find_string_index(node, "dma-names", "audio-rx",
	    &idx) != 0 || OF_getencprop(node, "dmas", dmas,
	    sizeof(dmas)) < (ssize_t)sizeof(uint32_t) * 2 * (idx + 1)) {
		device_printf(dev, "no audio-rx DMA in the device tree\n");
		error = ENXIO;
		goto fail;
	}
	/*
	 * Claimed on the first start, not here: within VideoCore6KMS the HDMI
	 * controllers can bind before bcm2712_dma has attached.
	 */
	sc->dma_xref = dmas[2 * idx];
	sc->dma_spec = dmas[2 * idx + 1];

	sc->swbuf = malloc(VC4SND_BUFSZ, M_DEVBUF, M_WAITOK | M_ZERO);
	error = bus_dma_tag_create(bus_get_dma_tag(dev), 32, 0,
	    BUS_SPACE_MAXADDR, BUS_SPACE_MAXADDR, NULL, NULL,
	    VC4SND_BUFSZ, 1, VC4SND_BUFSZ, 0, NULL, NULL, &sc->ring_tag);
	if (error != 0) {
		goto fail;
	}
	error = bus_dmamem_alloc(sc->ring_tag, (void **)&sc->ring,
	    BUS_DMA_WAITOK | BUS_DMA_COHERENT | BUS_DMA_ZERO, &sc->ring_map);
	if (error != 0) {
		goto fail;
	}
	error = bus_dmamap_load(sc->ring_tag, sc->ring_map, sc->ring,
	    VC4SND_BUFSZ, vc4snd_ring_load, &sc->ring_paddr, BUS_DMA_NOWAIT);
	if (error != 0) {
		goto fail;
	}

	pcm_init(dev, sc);
	pcm_setflags(dev, pcm_getflags(dev) | SD_F_MPSAFE | SD_F_SOFTPCMVOL);
	if (mixer_init(dev, &vc4snd_mixer_class, sc) != 0) {
		device_printf(dev, "cannot create mixer\n");
		error = ENXIO;
		goto fail;
	}
	error = pcm_addchan(dev, PCMDIR_PLAY, &vc4snd_chan_class, sc);
	if (error != 0) {
		goto fail_pcm;
	}
	snprintf(status, sizeof(status), "on %s",
	    device_get_nameunit(device_get_parent(dev)));
	error = pcm_register(dev, status);
	if (error != 0) {
		goto fail_pcm;
	}
	/*
	 * Lets the Sound pane and audiod offer only ports with a display
	 * behind them; nothing else tells user space.
	 */
	SYSCTL_ADD_PROC(device_get_sysctl_ctx(dev),
	    SYSCTL_CHILDREN(device_get_sysctl_tree(dev)), OID_AUTO, "connected",
	    CTLTYPE_INT | CTLFLAG_RD | CTLFLAG_MPSAFE, sc, 0,
	    vc4snd_sysctl_connected, "I",
	    "1 if a display that takes audio is connected");
	return (0);

fail_pcm:
	/* Not registered yet, so pcm_unregister() would leave the mixer. */
	mixer_uninit(dev);
fail:
	device_printf(dev, "attach failed (%d)\n", error);
	vc4snd_free(sc);
	return (error);
}

static int
vc4snd_detach(device_t dev)
{
	struct vc4snd_softc *sc = pcm_getdevinfo(dev);
	int error;

	error = pcm_unregister(dev);
	if (error != 0) {
		return (error);
	}
	taskqueue_drain(taskqueue_thread, &sc->task);
	if (sc->hw_on) {
		sc->args.ops->shutdown(sc->args.hdmi);
	}
	vc4snd_free(sc);
	return (0);
}

static device_method_t vc4snd_methods[] = {
	DEVMETHOD(device_probe,		vc4snd_probe),
	DEVMETHOD(device_attach,	vc4snd_attach),
	DEVMETHOD(device_detach,	vc4snd_detach),
	DEVMETHOD_END
};

static driver_t vc4snd_driver = {
	"pcm",
	vc4snd_methods,
	PCM_SOFTC_SIZE,
};

DRIVER_MODULE(vc4_hdmi_pcm, vc4_hdmi, vc4snd_driver, 0, 0);
MODULE_DEPEND(vc4_hdmi_pcm, sound, SOUND_MINVER, SOUND_PREFVER,
    SOUND_MAXVER);

/* The seam vc4_hdmi.c calls. */

void *
vc4_hdmi_snd_attach(void *parent, const struct vc4_hdmi_snd_args *args)
{
	struct vc4_hdmi_snd_args *ivars;
	device_t child;
	int error;

	ivars = malloc(sizeof(*ivars), M_DEVBUF, M_WAITOK);
	*ivars = *args;

	bus_topo_lock();
	child = device_add_child((device_t)parent, "pcm", DEVICE_UNIT_ANY);
	if (child == NULL) {
		bus_topo_unlock();
		free(ivars, M_DEVBUF);
		return (NULL);
	}
	device_set_ivars(child, ivars);
	error = device_probe_and_attach(child);
	/*
	 * ENXIO: VideoCore6KMS registers its drivers one by one, and the
	 * HDMI controllers can bind before vc4_hdmi_pcm is registered. The
	 * child stays, and newbus attaches it when the driver arrives.
	 */
	if (error != 0 && error != ENXIO) {
		device_delete_child((device_t)parent, child);
		bus_topo_unlock();
		free(ivars, M_DEVBUF);
		return (NULL);
	}
	bus_topo_unlock();
	return (child);
}

void
vc4_hdmi_snd_detach(void *snd)
{
	device_t child = snd;
	void *ivars;

	if (child == NULL) {
		return;
	}
	ivars = device_get_ivars(child);
	bus_topo_lock();
	device_delete_child(device_get_parent(child), child);
	bus_topo_unlock();
	free(ivars, M_DEVBUF);
}

void
vc4_hdmi_snd_plugged(void *snd, bool plugged)
{
	struct vc4snd_softc *sc;

	if (snd == NULL || !device_is_attached((device_t)snd)) {
		return;
	}
	sc = pcm_getdevinfo((device_t)snd);
	mtx_lock(&sc->mtx);
	sc->plugged = plugged;
	mtx_unlock(&sc->mtx);
}
