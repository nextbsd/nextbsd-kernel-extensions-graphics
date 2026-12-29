/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * lima without frequency scaling.
 *
 * The vendored lima_devfreq.c is not built: it sits on devfreq, OPP and the
 * thermal cooling framework, none of which LinuxKPI has. Upstream treats
 * devfreq as optional (no operating-points-v2, no scaling), and these entry
 * points take that path. Nothing is lost on the A64, whose table has a single
 * 432 MHz entry; lima_newbus.c programs that rate once at attach.
 */

#include "lima_device.h"
#include "lima_devfreq.h"

int
lima_devfreq_init(struct lima_device *ldev __unused)
{

	return (0);
}

void
lima_devfreq_fini(struct lima_device *ldev __unused)
{
}

void
lima_devfreq_record_busy(struct lima_devfreq *devfreq __unused)
{
}

void
lima_devfreq_record_idle(struct lima_devfreq *devfreq __unused)
{
}

int
lima_devfreq_resume(struct lima_devfreq *devfreq __unused)
{

	return (0);
}

int
lima_devfreq_suspend(struct lima_devfreq *devfreq __unused)
{

	return (0);
}
