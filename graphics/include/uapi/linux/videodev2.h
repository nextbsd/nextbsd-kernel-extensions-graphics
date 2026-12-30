/*
 * Copyright (c) 2026 Simon Peter
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * <uapi/linux/videodev2.h>: the color encodings dw-hdmi names. The values are
 * the Linux ABI's.
 */
#ifndef _UAPI_LINUX_VIDEODEV2_H_
#define	_UAPI_LINUX_VIDEODEV2_H_

enum v4l2_ycbcr_encoding {
	V4L2_YCBCR_ENC_DEFAULT	= 0,
	V4L2_YCBCR_ENC_601	= 1,
	V4L2_YCBCR_ENC_709	= 2,
	V4L2_YCBCR_ENC_XV601	= 3,
	V4L2_YCBCR_ENC_XV709	= 4,
};

#endif /* _UAPI_LINUX_VIDEODEV2_H_ */
