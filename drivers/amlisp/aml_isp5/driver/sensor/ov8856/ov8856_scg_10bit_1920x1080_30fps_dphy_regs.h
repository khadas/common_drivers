/* SPDX-License-Identifier: GPL-2.0-only */
/* Centre crop of the full window, retaining the offsets and 30 fps timing. */

static const struct reg_sequence ov8856_scg_10bit_1920x1080_30fps_dphy_regs[] = {
	{ 0x3800, 0x02 }, /* X start = 672 */
	{ 0x3801, 0xa0 },
	{ 0x3802, 0x02 }, /* Y start = 696 */
	{ 0x3803, 0xb8 },
	{ 0x3804, 0x0a }, /* X end = 2623 */
	{ 0x3805, 0x3f },
	{ 0x3806, 0x06 }, /* Y end = 1783 */
	{ 0x3807, 0xf7 },
	{ 0x3808, 0x07 }, /* Output width = 1920 */
	{ 0x3809, 0x80 },
	{ 0x380a, 0x04 }, /* Output height = 1080 */
	{ 0x380b, 0x38 },
};
