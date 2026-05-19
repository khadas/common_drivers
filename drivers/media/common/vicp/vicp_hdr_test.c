// SPDX-License-Identifier: (GPL-2.0+ OR MIT)
/*
 * Copyright (c) 2025 Amlogic, Inc. All rights reserved.
 */

#include <linux/types.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/amlogic/media/vfm/vframe.h>
#include <linux/amlogic/media/amvecm/amvecm.h>
#include <linux/amlogic/cpu_version.h>
#include "vicp_reg.h"
#include "vicp_log.h"
#include "vicp_hardware.h"
#include "vicp_hdr_test.h"

#define FLTZERO 0xfc000/*float zero*/
#define OE_BW      12/*same IE_BW*/

static int s2h_eotf_lut[148] = {
	1032192, 163840, 199044, 219570, 234611, 247036, 255751, 264272, 270593,
	277939, 282430, 292441, 299792, 307054, 313394, 318215, 323651, 328697,
	335722, 344064, 348910, 354448, 360570, 364052, 367901, 372123, 376722,
	379268, 384835, 391196, 395793, 399793, 404214, 409063, 411973, 414834,
	417919, 421229, 424767, 427260, 429261, 431380, 433618, 435975, 438453,
	441054, 443072, 444496, 445981, 447530, 449142, 450817, 452556, 454360,
	456229, 458163, 459457, 460489, 461555, 462654, 463787, 464953, 466153,
	467387, 468655, 469957, 471294, 472665, 474071, 475324, 476062, 476817,
	477590, 478381, 479190, 480016, 480861, 481723, 482603, 483502, 484418,
	485353, 486306, 487278, 488267, 489276, 490302, 491348, 491966, 492507,
	493057, 493618, 494187, 494766, 495354, 495952, 496559, 497176, 497803,
	498439, 499084, 499740, 500405, 501079, 501764, 502458, 503161, 503875,
	504598, 505332, 506075, 506828, 507590, 508133, 508525, 508921, 509322,
	509728, 510140, 510556, 510977, 511404, 511835, 512272, 512713, 513160,
	513611, 514068, 514530, 514997, 515469, 515946, 516429, 516916, 517409,
	517907, 518410, 518918, 519432, 519950, 520474, 521003, 521537, 522077,
	522622, 523172, 523727, 524287
};

static int s2h_oetf_lut[149] = {
	0, 3, 5, 8, 12, 19, 28, 41, 60, 67, 74, 80, 85, 96, 105, 113, 120, 134, 146,
	157, 167, 184, 200, 214, 227, 250, 270, 288, 304, 332, 357, 380, 400, 435,
	465, 492, 517, 559, 595, 628, 656, 706, 749, 787, 820, 850, 878, 903, 927,
	949, 970, 989, 1008, 1042, 1073, 1102, 1129, 1154, 1177, 1199, 1219, 1258,
	1292, 1324, 1354, 1381, 1407, 1431, 1453, 1495, 1533, 1568, 1600, 1630, 1657,
	1683, 1708, 1753, 1794, 1831, 1865, 1897, 1926, 1954, 1980, 2028, 2071, 2110,
	2146, 2179, 2210, 2239, 2267, 2317, 2361, 2402, 2440, 2474, 2506, 2536, 2564,
	2616, 2662, 2704, 2742, 2778, 2810, 2841, 2870, 2922, 2969, 3011, 3050, 3086,
	3119, 3150, 3179, 3231, 3278, 3321, 3360, 3396, 3429, 3459, 3488, 3540, 3587,
	3629, 3668, 3703, 3736, 3766, 3795, 3821, 3846, 3870, 3892, 3913, 3934, 3953,
	3971, 3989, 4006, 4022, 4038, 4053, 4068, 4082, 4095
};

static int s2h_ogain_lut0[149] = {
	0x400, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
	0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
	0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
	0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
	0x000, 0x000, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001,
	0x002, 0x002, 0x002, 0x002, 0x002, 0x003, 0x003, 0x003, 0x003,
	0x004, 0x004, 0x004, 0x005, 0x005, 0x006, 0x006, 0x007, 0x007,
	0x008, 0x009, 0x00a, 0x00a, 0x00b, 0x00c, 0x00d, 0x00f, 0x010,
	0x012, 0x013, 0x015, 0x016, 0x018, 0x01b, 0x01e, 0x021, 0x024,
	0x027, 0x02a, 0x02d, 0x030, 0x035, 0x03b, 0x041, 0x047, 0x04d,
	0x052, 0x058, 0x05e, 0x069, 0x075, 0x080, 0x08c, 0x097, 0x0a2,
	0x0ad, 0x0b8, 0x0ce, 0x0e4, 0x0f9, 0x10e, 0x123, 0x138, 0x14c,
	0x161, 0x189, 0x1af, 0x1d5, 0x1fb, 0x21f, 0x242, 0x264, 0x286,
	0x2c7, 0x304, 0x33e, 0x374, 0x3a8, 0x3d8, 0x406, 0x430, 0x47c,
	0x4be, 0x4f5, 0x522, 0x546, 0x561, 0x574, 0x580, 0x585, 0x583,
	0x57b, 0x56e, 0x55c, 0x546, 0x52d, 0x510, 0x4f1, 0x4d0, 0x4ad,
	0x48a, 0x466, 0x443, 0x421, 0x400
};

static int s2h_ogain_lut1[149] = {
	0x400, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
	0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
	0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
	0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000, 0x000,
	0x000, 0x000, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001, 0x001,
	0x002, 0x002, 0x002, 0x002, 0x002, 0x003, 0x003, 0x003, 0x003,
	0x004, 0x004, 0x004, 0x005, 0x005, 0x006, 0x006, 0x007, 0x007,
	0x008, 0x009, 0x00a, 0x00a, 0x00b, 0x00c, 0x00d, 0x00f, 0x010,
	0x012, 0x013, 0x015, 0x016, 0x018, 0x01b, 0x01e, 0x021, 0x024,
	0x027, 0x02a, 0x02d, 0x030, 0x035, 0x03b, 0x041, 0x047, 0x04d,
	0x052, 0x058, 0x05e, 0x069, 0x075, 0x080, 0x08c, 0x097, 0x0a2,
	0x0ad, 0x0b8, 0x0ce, 0x0e4, 0x0f9, 0x10e, 0x123, 0x138, 0x14c,
	0x161, 0x189, 0x1af, 0x1d5, 0x1fb, 0x21f, 0x242, 0x264, 0x286,
	0x2c7, 0x304, 0x33e, 0x374, 0x3a8, 0x3d8, 0x406, 0x430, 0x47c,
	0x4be, 0x4f5, 0x522, 0x546, 0x561, 0x574, 0x580, 0x585, 0x583,
	0x57b, 0x56e, 0x55c, 0x546, 0x52d, 0x510, 0x4f1, 0x4d0, 0x4ad,
	0x48a, 0x466, 0x443, 0x421, 0x400
};

static int s2h_cgain_lut[65] = {
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023
};

static int h2s_ogain_lut0[149] = {
	0x400, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xffe, 0xffe, 0xffe, 0xffe, 0xffe, 0xffd, 0xffd, 0xffd, 0xffd,
	0xffc, 0xffc, 0xffc, 0xffb, 0xffb, 0xffa, 0xffa, 0xff9, 0xff9,
	0xff8, 0xff7, 0xff6, 0xff6, 0xff5, 0xff4, 0xff3, 0xff1, 0xff0,
	0xfee, 0xfed, 0xfeb, 0xfea, 0xfe8, 0xfe5, 0xfe2, 0xfdf, 0xfdc,
	0xfd9, 0xfd6, 0xfd3, 0xfd0, 0xfca, 0xfc4, 0xfbe, 0xfb8, 0xfb2,
	0xfac, 0xfa6, 0xfa0, 0xf94, 0xf88, 0xf7c, 0xf70, 0xf64, 0xf58,
	0xf4c, 0xf40, 0xf28, 0xf10, 0xef8, 0xee0, 0xec8, 0xeb1, 0xe99,
	0xe81, 0xe51, 0xe21, 0xdf2, 0xdc3, 0xd93, 0xd64, 0xd35, 0xd06,
	0xca9, 0xc4c, 0xbf0, 0xb94, 0xb3a, 0xae0, 0xa88, 0xa30, 0x984,
	0x8de, 0x83d, 0x7a2, 0x70e, 0x681, 0x5fc, 0x580, 0x50d, 0x4a3,
	0x443, 0x3ee, 0x3a4, 0x366, 0x335, 0x310, 0x2f9, 0x2f0, 0x2f5,
	0x30a, 0x32e, 0x363, 0x3a9, 0x400
};

static int h2s_ogain_lut1[149] = {
	0x400, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff, 0xfff,
	0xffe, 0xffe, 0xffe, 0xffe, 0xffe, 0xffd, 0xffd, 0xffd, 0xffd,
	0xffc, 0xffc, 0xffc, 0xffb, 0xffb, 0xffa, 0xffa, 0xff9, 0xff9,
	0xff8, 0xff7, 0xff6, 0xff6, 0xff5, 0xff4, 0xff3, 0xff1, 0xff0,
	0xfee, 0xfed, 0xfeb, 0xfea, 0xfe8, 0xfe5, 0xfe2, 0xfdf, 0xfdc,
	0xfd9, 0xfd6, 0xfd3, 0xfd0, 0xfca, 0xfc4, 0xfbe, 0xfb8, 0xfb2,
	0xfac, 0xfa6, 0xfa0, 0xf94, 0xf88, 0xf7c, 0xf70, 0xf64, 0xf58,
	0xf4c, 0xf40, 0xf28, 0xf10, 0xef8, 0xee0, 0xec8, 0xeb1, 0xe99,
	0xe81, 0xe51, 0xe21, 0xdf2, 0xdc3, 0xd93, 0xd64, 0xd35, 0xd06,
	0xca9, 0xc4c, 0xbf0, 0xb94, 0xb3a, 0xae0, 0xa88, 0xa30, 0x984,
	0x8de, 0x83d, 0x7a2, 0x70e, 0x681, 0x5fc, 0x580, 0x50d, 0x4a3,
	0x443, 0x3ee, 0x3a4, 0x366, 0x335, 0x310, 0x2f9, 0x2f0, 0x2f5,
	0x30a, 0x32e, 0x363, 0x3a9, 0x400
};

static int h2s_eotf_lut[148] = {
	59392, 66560, 94208, 110592, 121984, 132160, 138816, 146496, 151296,
	156128, 161472, 168768, 175968, 182240, 186960, 192272, 197400, 200680,
	208240, 215102, 220346, 226400, 231349, 235271, 239686, 244625, 247940,
	250984, 258030, 264312, 269323, 275208, 280295, 284260, 288817, 294028,
	297434, 300794, 304586, 308851, 312465, 315139, 318120, 321437, 325119,
	328439, 330693, 333181, 335922, 338938, 342251, 344974, 346965, 349143,
	351524, 354124, 356960, 360050, 361931, 363762, 365751, 367912, 370258,
	372802, 375559, 377689, 379306, 381056, 382948, 384994, 387204, 389591,
	392167, 394081, 395581, 397197, 398940, 400818, 402840, 405018, 407363,
	409743, 411100, 412561, 414132, 415820, 417636, 419588, 421685, 423939,
	426172, 427472, 428869, 430370, 431980, 433710, 435567, 437561, 439701,
	441999, 443416, 444740, 446160, 447685, 449321, 451078, 452962, 454986,
	457157, 459120, 460370, 461713, 463154, 464701, 466363, 468146, 470061,
	472118, 474326, 475917, 477191, 478560, 480031, 481611, 483309, 485135,
	487098, 489208, 491477, 492719, 494032, 495444, 496965, 498601, 500363,
	502261, 504304, 506506, 508391, 509670, 511049, 512536, 514140, 515870,
	517739, 519756, 521934, 524287
};

static int h2s_oetf_lut[149] = {
	0, 0, 1, 1, 2, 2, 4, 5, 7, 8, 9, 9, 10, 11, 12,
	13, 14, 15, 16, 18, 19, 21, 23, 24, 26, 29, 31, 34, 36, 40,
	43, 46, 49, 55, 59, 64, 68, 75, 81, 87, 93, 103, 112, 120, 128,
	135, 141, 147, 153, 159, 165, 170, 175, 185, 194, 202, 210, 218, 226, 233,
	240, 253, 266, 277, 289, 299, 309, 319, 329, 347, 364, 380, 396, 410, 424,
	438, 451, 476, 499, 521, 542, 562, 582, 600, 618, 652, 684, 714, 743, 771,
	797, 823, 847, 894, 938, 979, 1019, 1056, 1093, 1127, 1161, 1225, 1285, 1342, 1396,
	1448, 1497, 1545, 1591, 1679, 1761, 1839, 1913, 1984, 2052, 2118, 2181, 2301, 2414, 2520,
	2622, 2719, 2812, 2902, 2989, 3153, 3308, 3454, 3593, 3727, 3854, 3977, 4095, 4095, 4095,
	4095, 4095, 4095, 4095, 4095, 4095, 4095, 4095, 4095, 4095, 4095, 4095, 4095, 4095
};

static int h2s_cgain_lut[65] = {
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023,
	1023, 1023, 1023, 1023, 1023
};

//static int ncl_2020_709[9] = {3401, -1204, -149, -255, 2320, -17 , -37, -206, 2291}; //norm 2048
//static int cl_2020_709[9] = {-1775, 3867, -44, 3422, -1154, -220 ,-304, 43, 2309}; //norm 2048
static int ncl_709_2020[9] = {1285, 674, 89, 142, 1883, 23, 34, 180, 1834}; //norm 2048
//static int cl_709_2020[9] = {436, 1465, 148, 1285, 674, 89 , 34, 180, 1834}; //norm 2048

//matrix coef BT709
static int yuv2rgbmat[15] = {
	1197, 0, 0, 1197, 1851, 0, 1197, 0, 1163, 1197, 2271, 0, 1197, 0, 2011};
static int rgb2ycbcr[15] = {230, 594, 52, -125, -323, 448, 448, -412, -36, 0, 0, 0, 0, 0, 0};
static int rgb2ycbcr_709[15] = {186, 627, 63, -103, -345, 448, 448, -407, -41, 0, 0, 0, 0, 0, 0};
static int rgb2ycbcr_ncl2020[15] = {
	230, 594, 52, -125, -323, 448, 448, -412, -36, 0, 0, 0, 0, 0, 0};
static int ycbcr2rgb[15] = {1197, 0, 1726, 1197, -193, -669, 1197, 2202, 0, 0, 0, 0, 0, 0, 0};
//static int yrb2ycbcr_cl2020[15] = {876,0,0,-566,0,566,-902,902,0,-462,0,462,-521,521,0};
static int ycbcr2rgb_ncl2020[15] = {
	1197, 0, 1726, 1197, -193, -669, 1197, 2202, 0, 0, 0, 0, 0, 0, 0};
//static int ycbcr2yrb_cl2020[15] = {1197,0,0,1197,0,1163,1197,1851,0,1197,0,2011,1197,2271,0};

struct aml_vicp_hdr_reg_s sdr2hdr_reg = {
	.reg_hdr_demo_mode                     = 0,
	.reg_ergb_sel_mode                     = 0,
	.reg_din_swap                          = 0,
	.reg_out_rgb                           = 0,
	.reg_only_mat                          = 0,
	.reg_mtrxo_en                          = 1,
	.reg_mtrxi_en                          = 1,
	.reg_hdr2_top_en                       = 1,
	.reg_c_gain_mode                       = 1,
	.reg_gmut_mode                         = 1,
	.reg_in_shift                          = 0,
	.reg_in_fmt                            = 1,
	.reg_eo_enable                         = 1,
	.reg_oe_enable                         = 1,
	.reg_ogain_enable                      = 1,
	.reg_cgain_enable                      = 0,
	.reg_mtrxi_coef[0][0]                  = 1194,
	.reg_mtrxi_coef[0][1]                  = 0,
	.reg_mtrxi_coef[0][2]                  = 1726,
	.reg_mtrxi_coef[1][0]                  = 1194,
	.reg_mtrxi_coef[1][1]                  = -193,
	.reg_mtrxi_coef[1][2]                  = -669,
	.reg_mtrxi_coef[2][0]                  = 1194,
	.reg_mtrxi_coef[2][1]                  = 2202,
	.reg_mtrxi_coef[2][2]                  = 0,
	.reg_mtrxi_coef[3][0]                  = 0,
	.reg_mtrxi_coef[3][1]                  = 0,
	.reg_mtrxi_coef[3][2]                  = 0,
	.reg_mtrxi_coef[4][0]                  = 0,
	.reg_mtrxi_coef[4][1]                  = 0,
	.reg_mtrxi_coef[4][2]                  = 0,
	.reg_mtrxi_offst_oup[0]                = 0,
	.reg_mtrxi_offst_oup[1]                = 0,
	.reg_mtrxi_offst_oup[2]                = 0,
	.reg_mtrxi_offst_inp[0]                = -64,
	.reg_mtrxi_offst_inp[1]                = -512,
	.reg_mtrxi_offst_inp[2]                = -512,
	.reg_mtrxo_coef[0][0]                  = 186,
	.reg_mtrxo_coef[0][1]                  = 627,
	.reg_mtrxo_coef[0][2]                  = 63,
	.reg_mtrxo_coef[1][0]                  = -103,
	.reg_mtrxo_coef[1][1]                  = -345,
	.reg_mtrxo_coef[1][2]                  = 448,
	.reg_mtrxo_coef[2][0]                  = 448,
	.reg_mtrxo_coef[2][1]                  = -407,
	.reg_mtrxo_coef[2][2]                  = -41,
	.reg_mtrxo_coef[3][0]                  = 0,
	.reg_mtrxo_coef[3][1]                  = 0,
	.reg_mtrxo_coef[3][2]                  = 0,
	.reg_mtrxo_coef[4][0]                  = 0,
	.reg_mtrxo_coef[4][1]                  = 0,
	.reg_mtrxo_coef[4][2]                  = 0,
	.reg_mtrxo_offst_oup[0]                = 64,
	.reg_mtrxo_offst_oup[1]                = 512,
	.reg_mtrxo_offst_oup[2]                = 512,
	.reg_mtrxo_offst_inp[0]                = 0,
	.reg_mtrxo_offst_inp[1]                = 0,
	.reg_mtrxo_offst_inp[2]                = 0,
	.reg_mtrxi_comp_thrd                   = 0,
	.reg_mtrxi_rs                          = 0,
	.reg_mtrxi_clmod                       = 0,
	.reg_mtrxo_comp_thrd                   = 0,
	.reg_mtrxo_rs                          = 0,
	.reg_mtrxo_clmod                       = 0,
	.reg_adpscl_shift1                     = 13,
	.reg_adpscl_shift0                     = 12,
	.reg_cgain_oft[0]                      = 0,
	.reg_cgain_oft[1]                      = 512,
	.reg_cgain_oft[2]                      = 512,
	.reg_c_gain_lim_coef[0]                = 920,
	.reg_c_gain_lim_coef[1]                = 2376,
	.reg_c_gain_lim_coef[2]                = 208,
	.reg_sel_opt                           = 1,
	.reg_c_gain_lim_maxrgb                 = 1024,
	.reg_adpscl1_sft                       = 5,
	.reg_ogain_blend                       = 0,
	.reg_adpscl_sel_opt                    = 1,
	.reg_adpscl_max                        = 63,
	.reg_adpscl_clip_en                    = 0,
	.reg_adpscl_bypass[0]                  = 0,
	.reg_adpscl_bypass[1]                  = 0,
	.reg_adpscl_bypass[2]                  = 0,
	.reg_adpscl1_mode                      = 1,
	.reg_adpscl_mode                       = 1,
	.reg_adpscl_alpha[0]                   = 4096,
	.reg_adpscl_alpha[1]                   = 4096,
	.reg_adpscl_alpha[2]                   = 4096,
	.reg_adpscl_shift2[0]                  = 10,
	.reg_adpscl_shift2[1]                  = 7,
	.reg_adpscl_shift2[2]                  = 12,
	.reg_adpscl_beta_s[0]                  = 0,
	.reg_adpscl_beta_s[1]                  = 0,
	.reg_adpscl_beta_s[2]                  = 0,
	.reg_adpscl_beta[0]                    = 1032192,
	.reg_adpscl_beta[1]                    = 1032192,
	.reg_adpscl_beta[2]                    = 1032192,
	.reg_adpscl_ys_coef[0]                 = 1024,
	.reg_adpscl_ys_coef[1]                 = 1024,
	.reg_adpscl_ys_coef[2]                 = 1024,
	.reg_new_mode                          = 0,
	.reg_gmut_shift                        = 12,
	.reg_gmut_coef[0][0]                   = 1285,
	.reg_gmut_coef[0][1]                   = 674,
	.reg_gmut_coef[0][2]                   = 89,
	.reg_gmut_coef[1][0]                   = 142,
	.reg_gmut_coef[1][1]                   = 1883,
	.reg_gmut_coef[1][2]                   = 23,
	.reg_gmut_coef[2][0]                   = 34,
	.reg_gmut_coef[2][1]                   = 180,
	.reg_gmut_coef[2][2]                   = 1834,
	.reg_matrixi_en_ctrl                   = 1,
	.reg_matrixo_en_ctrl                   = 1,
	.reg_vcbus_rd_idx                      = 0,
	.reg_gclk_ctrl0                        = 0,
	.reg_piecewise_mode                    = 0,
	.reg_hist_win_mode                     = 1,
	.reg_maxRGB_rshift                     = 0,
	.reg_maxRGB_sel                        = 0,
	.reg_hdr2_gm_comp_en                   = 0,
	.reg_hdr_comp_ofst_r                   = 85900,
	.reg_hdr_comp_ofst_g                   = 85900,
	.reg_hdr_comp_ofst_b                   = 85900,
	.reg_hdr_comp_min_r                    = 510025,
	.reg_hdr_comp_min_g                    = 472965,
	.reg_hdr_comp_min_b                    = 467019,
	.reg_hdr_comp_rat_r                    = 152108,
	.reg_hdr_comp_rat_g                    = 472965,
	.reg_hdr_comp_rat_b                    = 467019,
	.reg_omax_sync_gain_sft                = 0,
	.reg_omax_sync_gain                    = 1,
	.reg_cgain_pos                         = 0,
	.reg_ogain_inser                       = 0
};

struct aml_vicp_hdr_reg_s hdr2sdr_reg = {
	.reg_hdr_demo_mode                     = 0,
	.reg_ergb_sel_mode                     = 0,
	.reg_din_swap                          = 0,
	.reg_out_rgb                           = 0,
	.reg_only_mat                          = 0,
	.reg_mtrxo_en                          = 1,
	.reg_mtrxi_en                          = 1,
	.reg_hdr2_top_en                       = 1,
	.reg_c_gain_mode                       = 1,
	.reg_gmut_mode                         = 1,
	.reg_in_shift                          = 0,
	.reg_in_fmt                            = 1,
	.reg_eo_enable                         = 1,
	.reg_oe_enable                         = 1,
	.reg_ogain_enable                      = 1,
	.reg_cgain_enable                      = 0,
	.reg_mtrxi_coef[0][0]                  = 1194,
	.reg_mtrxi_coef[0][1]                  = 0,
	.reg_mtrxi_coef[0][2]                  = 1726,
	.reg_mtrxi_coef[1][0]                  = 1194,
	.reg_mtrxi_coef[1][1]                  = -193,
	.reg_mtrxi_coef[1][2]                  = -669,
	.reg_mtrxi_coef[2][0]                  = 1194,
	.reg_mtrxi_coef[2][1]                  = 2202,
	.reg_mtrxi_coef[2][2]                  = 0,
	.reg_mtrxi_coef[3][0]                  = 0,
	.reg_mtrxi_coef[3][1]                  = 0,
	.reg_mtrxi_coef[3][2]                  = 0,
	.reg_mtrxi_coef[4][0]                  = 0,
	.reg_mtrxi_coef[4][1]                  = 0,
	.reg_mtrxi_coef[4][2]                  = 0,
	.reg_mtrxi_offst_oup[0]                = 0,
	.reg_mtrxi_offst_oup[1]                = 0,
	.reg_mtrxi_offst_oup[2]                = 0,
	.reg_mtrxi_offst_inp[0]                = -64,
	.reg_mtrxi_offst_inp[1]                = -512,
	.reg_mtrxi_offst_inp[2]                = -512,
	.reg_mtrxo_coef[0][0]                  = 186,
	.reg_mtrxo_coef[0][1]                  = 627,
	.reg_mtrxo_coef[0][2]                  = 63,
	.reg_mtrxo_coef[1][0]                  = -103,
	.reg_mtrxo_coef[1][1]                  = -345,
	.reg_mtrxo_coef[1][2]                  = 448,
	.reg_mtrxo_coef[2][0]                  = 448,
	.reg_mtrxo_coef[2][1]                  = -407,
	.reg_mtrxo_coef[2][2]                  = -41,
	.reg_mtrxo_coef[3][0]                  = 0,
	.reg_mtrxo_coef[3][1]                  = 0,
	.reg_mtrxo_coef[3][2]                  = 0,
	.reg_mtrxo_coef[4][0]                  = 0,
	.reg_mtrxo_coef[4][1]                  = 0,
	.reg_mtrxo_coef[4][2]                  = 0,
	.reg_mtrxo_offst_oup[0]                = 64,
	.reg_mtrxo_offst_oup[1]                = 512,
	.reg_mtrxo_offst_oup[2]                = 512,
	.reg_mtrxo_offst_inp[0]                = 0,
	.reg_mtrxo_offst_inp[1]                = 0,
	.reg_mtrxo_offst_inp[2]                = 0,
	.reg_mtrxi_comp_thrd                   = 0,
	.reg_mtrxi_rs                          = 0,
	.reg_mtrxi_clmod                       = 0,
	.reg_mtrxo_comp_thrd                   = 0,
	.reg_mtrxo_rs                          = 0,
	.reg_mtrxo_clmod                       = 0,
	.reg_adpscl_shift1                     = 7,
	.reg_adpscl_shift0                     = 10,
	.reg_cgain_oft[0]                      = 0,
	.reg_cgain_oft[1]                      = 512,
	.reg_cgain_oft[2]                      = 512,
	.reg_c_gain_lim_coef[0]                = 920,
	.reg_c_gain_lim_coef[1]                = 2376,
	.reg_c_gain_lim_coef[2]                = 208,
	.reg_sel_opt                           = 1,
	.reg_c_gain_lim_maxrgb                 = 1024,
	.reg_adpscl1_sft                       = 5,
	.reg_ogain_blend                       = 0,
	.reg_adpscl_sel_opt                    = 1,
	.reg_adpscl_max                        = 24,
	.reg_adpscl_clip_en                    = 0,
	.reg_adpscl_bypass[0]                  = 0,
	.reg_adpscl_bypass[1]                  = 0,
	.reg_adpscl_bypass[2]                  = 0,
	.reg_adpscl1_mode                      = 1,
	.reg_adpscl_mode                       = 1,
	.reg_adpscl_alpha[0]                   = 1024,
	.reg_adpscl_alpha[1]                   = 1024,
	.reg_adpscl_alpha[2]                   = 1024,
	.reg_adpscl_shift2[0]                  = 10,
	.reg_adpscl_shift2[1]                  = 7,
	.reg_adpscl_shift2[2]                  = 12,
	.reg_adpscl_beta_s[0]                  = 0,
	.reg_adpscl_beta_s[1]                  = 0,
	.reg_adpscl_beta_s[2]                  = 0,
	.reg_adpscl_beta[0]                    = 0,
	.reg_adpscl_beta[1]                    = 0,
	.reg_adpscl_beta[2]                    = 0,
	.reg_adpscl_ys_coef[0]                 = 1024,
	.reg_adpscl_ys_coef[1]                 = 1024,
	.reg_adpscl_ys_coef[2]                 = 1024,
	.reg_new_mode                          = 0,
	.reg_gmut_shift                        = 8,
	.reg_gmut_coef[0][0]                   = 425,
	.reg_gmut_coef[0][1]                   = -150,
	.reg_gmut_coef[0][2]                   = -18,
	.reg_gmut_coef[1][0]                   = -31,
	.reg_gmut_coef[1][1]                   = 290,
	.reg_gmut_coef[1][2]                   = -2,
	.reg_gmut_coef[2][0]                   = -5,
	.reg_gmut_coef[2][1]                   = -25,
	.reg_gmut_coef[2][2]                   = 286,
	.reg_matrixi_en_ctrl                   = 1,
	.reg_matrixo_en_ctrl                   = 1,
	.reg_vcbus_rd_idx                      = 0,
	.reg_gclk_ctrl0                        = 0,
	.reg_piecewise_mode                    = 0,
	.reg_hist_win_mode                     = 1,
	.reg_maxRGB_rshift                     = 0,
	.reg_maxRGB_sel                        = 0,
	.reg_hdr2_gm_comp_en                   = 1,
	.reg_hdr_comp_ofst_r                   = 85900,
	.reg_hdr_comp_ofst_g                   = 85900,
	.reg_hdr_comp_ofst_b                   = 85900,
	.reg_hdr_comp_min_r                    = 510025,
	.reg_hdr_comp_min_g                    = 472965,
	.reg_hdr_comp_min_b                    = 467019,
	.reg_hdr_comp_rat_r                    = 152108,
	.reg_hdr_comp_rat_g                    = 472965,
	.reg_hdr_comp_rat_b                    = 467019,
	.reg_omax_sync_gain_sft                = 0,
	.reg_omax_sync_gain                    = 1,
	.reg_cgain_pos                         = 0,
	.reg_ogain_inser                       = 0
};

struct aml_vicp_hdr_reg_s hdr2vivid_reg = {
	.reg_hdr_demo_mode                     = 0,
	.reg_ergb_sel_mode                     = 0,
	.reg_din_swap                          = 0,
	.reg_out_rgb                           = 0,
	.reg_only_mat                          = 0,
	.reg_mtrxo_en                          = 1,
	.reg_mtrxi_en                          = 1,
	.reg_hdr2_top_en                       = 1,
	.reg_c_gain_mode                       = 1,
	.reg_gmut_mode                         = 2,
	.reg_in_shift                          = 0,
	.reg_in_fmt                            = 1,
	.reg_eo_enable                         = 1,
	.reg_oe_enable                         = 1,
	.reg_ogain_enable                      = 1,
	.reg_cgain_enable                      = 1,
	.reg_mtrxi_coef[0][0]                  = 1197,
	.reg_mtrxi_coef[0][1]                  = 0,
	.reg_mtrxi_coef[0][2]                  = 1726,
	.reg_mtrxi_coef[1][0]                  = 1197,
	.reg_mtrxi_coef[1][1]                  = -193,
	.reg_mtrxi_coef[1][2]                  = -669,
	.reg_mtrxi_coef[2][0]                  = 1197,
	.reg_mtrxi_coef[2][1]                  = 2202,
	.reg_mtrxi_coef[2][2]                  = 0,
	.reg_mtrxi_coef[3][0]                  = 0,
	.reg_mtrxi_coef[3][1]                  = 0,
	.reg_mtrxi_coef[3][2]                  = 0,
	.reg_mtrxi_coef[4][0]                  = 0,
	.reg_mtrxi_coef[4][1]                  = 0,
	.reg_mtrxi_coef[4][2]                  = 0,
	.reg_mtrxi_offst_oup[0]                = 0,
	.reg_mtrxi_offst_oup[1]                = 0,
	.reg_mtrxi_offst_oup[2]                = 0,
	.reg_mtrxi_offst_inp[0]                = -64,
	.reg_mtrxi_offst_inp[1]                = -512,
	.reg_mtrxi_offst_inp[2]                = -512,
	.reg_mtrxo_coef[0][0]                  = 745,
	.reg_mtrxo_coef[0][1]                  = 2506,
	.reg_mtrxo_coef[0][2]                  = 253,
	.reg_mtrxo_coef[1][0]                  = -411,
	.reg_mtrxo_coef[1][1]                  = -1381,
	.reg_mtrxo_coef[1][2]                  = 1792,
	.reg_mtrxo_coef[2][0]                  = 1792,
	.reg_mtrxo_coef[2][1]                  = -1628,
	.reg_mtrxo_coef[2][2]                  = -164,
	.reg_mtrxo_coef[3][0]                  = 0,
	.reg_mtrxo_coef[3][1]                  = 0,
	.reg_mtrxo_coef[3][2]                  = 0,
	.reg_mtrxo_coef[4][0]                  = 0,
	.reg_mtrxo_coef[4][1]                  = 0,
	.reg_mtrxo_coef[4][2]                  = 0,
	.reg_mtrxo_offst_oup[0]                = 64,
	.reg_mtrxo_offst_oup[1]                = 512,
	.reg_mtrxo_offst_oup[2]                = 512,
	.reg_mtrxo_offst_inp[0]                = 0,
	.reg_mtrxo_offst_inp[1]                = 0,
	.reg_mtrxo_offst_inp[2]                = 0,
	.reg_mtrxi_comp_thrd                   = 0,
	.reg_mtrxi_rs                          = 0,
	.reg_mtrxi_clmod                       = 0,
	.reg_mtrxo_comp_thrd                   = 0,
	.reg_mtrxo_rs                          = 0,
	.reg_mtrxo_clmod                       = 0,
	.reg_adpscl_shift1                     = 12,
	.reg_adpscl_shift0                     = 10,
	.reg_cgain_oft[0]                      = 0,
	.reg_cgain_oft[1]                      = 512,
	.reg_cgain_oft[2]                      = 512,
	.reg_c_gain_lim_coef[0]                = 920,
	.reg_c_gain_lim_coef[1]                = 2376,
	.reg_c_gain_lim_coef[2]                = 208,
	.reg_sel_opt                           = 1,
	.reg_c_gain_lim_maxrgb                 = 1023,
	.reg_adpscl1_sft                       = 5,
	.reg_ogain_blend                       = 0,
	.reg_adpscl_sel_opt                    = 1,
	.reg_adpscl_max                        = 24,
	.reg_adpscl_clip_en                    = 0,
	.reg_adpscl1_mode                      = 1,
	.reg_adpscl_mode                       = 1,
	.reg_adpscl_alpha[0]                   = 1024,
	.reg_adpscl_alpha[1]                   = 1024,
	.reg_adpscl_alpha[2]                   = 1024,
	.reg_adpscl_shift2[0]                  = 10,
	.reg_adpscl_shift2[1]                  = 7,
	.reg_adpscl_shift2[2]                  = 12,
	.reg_adpscl_beta_s[0]                  = 0,
	.reg_adpscl_beta_s[1]                  = 0,
	.reg_adpscl_beta_s[2]                  = 0,
	.reg_adpscl_beta[0]                    = 0,
	.reg_adpscl_beta[1]                    = 0,
	.reg_adpscl_beta[2]                    = 0,
	.reg_adpscl_ys_coef[0]                 = 1024,
	.reg_adpscl_ys_coef[1]                 = 1024,
	.reg_adpscl_ys_coef[2]                 = 1024,
	.reg_new_mode                          = 0,
	.reg_gmut_shift                        = 14,
	.reg_gmut_coef[0][0]                   = 27206,
	.reg_gmut_coef[0][1]                   = -9627,
	.reg_gmut_coef[0][2]                   = -1193,
	.reg_gmut_coef[1][0]                   = -2041,
	.reg_gmut_coef[1][1]                   = 18561,
	.reg_gmut_coef[1][2]                   = -136,
	.reg_gmut_coef[2][0]                   = -298,
	.reg_gmut_coef[2][1]                   = -1648,
	.reg_gmut_coef[2][2]                   = 18329,
	.reg_matrixi_en_ctrl                   = 1,
	.reg_matrixo_en_ctrl                   = 1,
	.reg_vcbus_rd_idx                      = 0,
	.reg_gclk_ctrl0                        = 0,
	.reg_piecewise_mode                    = 0,
	.reg_hist_win_mode                     = 1,
	.reg_maxRGB_rshift                     = 0,
	.reg_maxRGB_sel                        = 0,
	.reg_hdr2_gm_comp_en                   = 0,
	.reg_hdr_comp_ofst_r                   = 85900,
	.reg_hdr_comp_ofst_g                   = 85900,
	.reg_hdr_comp_ofst_b                   = 85900,
	.reg_hdr_comp_min_r                    = 510025,
	.reg_hdr_comp_min_g                    = 472965,
	.reg_hdr_comp_min_b                    = 467019,
	.reg_hdr_comp_rat_r                    = 152108,
	.reg_hdr_comp_rat_g                    = 472965,
	.reg_hdr_comp_rat_b                    = 467019,
	.reg_omax_sync_gain_sft                = 0,
	.reg_omax_sync_gain                    = 100,
	.reg_cgain_pos                         = 1,
	.reg_ogain_inser                       = 0
};

struct aml_vicp_hdr_reg_s hdr2gm0_reg = {
	.reg_hdr_demo_mode                     = 0,
	.reg_ergb_sel_mode                     = 0,
	.reg_din_swap                          = 0,
	.reg_out_rgb                           = 0,
	.reg_only_mat                          = 0,
	.reg_mtrxo_en                          = 1,
	.reg_mtrxi_en                          = 1,
	.reg_hdr2_top_en                       = 1,
	.reg_c_gain_mode                       = 1,
	.reg_gmut_mode                         = 1,
	.reg_in_shift                          = 0,
	.reg_in_fmt                            = 1,
	.reg_eo_enable                         = 1,
	.reg_oe_enable                         = 1,
	.reg_ogain_enable                      = 1,
	.reg_cgain_enable                      = 0,
	.reg_mtrxi_coef[0][0]                  = 1197,
	.reg_mtrxi_coef[0][1]                  = 0,
	.reg_mtrxi_coef[0][2]                  = 1726,
	.reg_mtrxi_coef[1][0]                  = 1197,
	.reg_mtrxi_coef[1][1]                  = -193,
	.reg_mtrxi_coef[1][2]                  = -669,
	.reg_mtrxi_coef[2][0]                  = 1197,
	.reg_mtrxi_coef[2][1]                  = 2202,
	.reg_mtrxi_coef[2][2]                  = 0,
	.reg_mtrxi_coef[3][0]                  = 0,
	.reg_mtrxi_coef[3][1]                  = 0,
	.reg_mtrxi_coef[3][2]                  = 0,
	.reg_mtrxi_coef[4][0]                  = 0,
	.reg_mtrxi_coef[4][1]                  = 0,
	.reg_mtrxi_coef[4][2]                  = 0,
	.reg_mtrxi_offst_oup[0]                = 0,
	.reg_mtrxi_offst_oup[1]                = 0,
	.reg_mtrxi_offst_oup[2]                = 0,
	.reg_mtrxi_offst_inp[0]                = -64,
	.reg_mtrxi_offst_inp[1]                = -512,
	.reg_mtrxi_offst_inp[2]                = -512,
	.reg_mtrxo_coef[0][0]                  = 745,
	.reg_mtrxo_coef[0][1]                  = 2506,
	.reg_mtrxo_coef[0][2]                  = 253,
	.reg_mtrxo_coef[1][0]                  = -411,
	.reg_mtrxo_coef[1][1]                  = -1381,
	.reg_mtrxo_coef[1][2]                  = 1792,
	.reg_mtrxo_coef[2][0]                  = 1792,
	.reg_mtrxo_coef[2][1]                  = -1628,
	.reg_mtrxo_coef[2][2]                  = -164,
	.reg_mtrxo_coef[3][0]                  = 0,
	.reg_mtrxo_coef[3][1]                  = 0,
	.reg_mtrxo_coef[3][2]                  = 0,
	.reg_mtrxo_coef[4][0]                  = 0,
	.reg_mtrxo_coef[4][1]                  = 0,
	.reg_mtrxo_coef[4][2]                  = 0,
	.reg_mtrxo_offst_oup[0]                = 64,
	.reg_mtrxo_offst_oup[1]                = 512,
	.reg_mtrxo_offst_oup[2]                = 512,
	.reg_mtrxo_offst_inp[0]                = 0,
	.reg_mtrxo_offst_inp[1]                = 0,
	.reg_mtrxo_offst_inp[2]                = 0,
	.reg_mtrxi_comp_thrd                   = 0,
	.reg_mtrxi_rs                          = 0,
	.reg_mtrxi_clmod                       = 0,
	.reg_mtrxo_comp_thrd                   = 0,
	.reg_mtrxo_rs                          = 0,
	.reg_mtrxo_clmod                       = 0,
	.reg_adpscl_shift1                     = 12,
	.reg_adpscl_shift0                     = 10,
	.reg_cgain_oft[0]                      = 0,
	.reg_cgain_oft[1]                      = 512,
	.reg_cgain_oft[2]                      = 512,
	.reg_c_gain_lim_coef[0]                = 920,
	.reg_c_gain_lim_coef[1]                = 2376,
	.reg_c_gain_lim_coef[2]                = 208,
	.reg_sel_opt                           = 1,
	.reg_c_gain_lim_maxrgb                 = 1023,
	.reg_adpscl1_sft                       = 12,
	.reg_ogain_blend                       = 0,
	.reg_adpscl_sel_opt                    = 1,
	.reg_adpscl_max                        = 63,
	.reg_adpscl_clip_en                    = 0,
	.reg_adpscl1_mode                      = 0,
	.reg_adpscl_mode                       = 1,
	.reg_adpscl_alpha[0]                   = 1024,
	.reg_adpscl_alpha[1]                   = 1024,
	.reg_adpscl_alpha[2]                   = 1024,
	.reg_adpscl_shift2[0]                  = 10,
	.reg_adpscl_shift2[1]                  = 7,
	.reg_adpscl_shift2[2]                  = 12,
	.reg_adpscl_beta_s[0]                  = 0,
	.reg_adpscl_beta_s[1]                  = 0,
	.reg_adpscl_beta_s[2]                  = 0,
	.reg_adpscl_beta[0]                    = 0,
	.reg_adpscl_beta[1]                    = 0,
	.reg_adpscl_beta[2]                    = 0,
	.reg_adpscl_ys_coef[0]                 = 1024,
	.reg_adpscl_ys_coef[1]                 = 1024,
	.reg_adpscl_ys_coef[2]                 = 1024,
	.reg_new_mode                          = 0,
	.reg_gmut_shift                        = 14,
	.reg_gmut_coef[0][0]                   = 2722,
	.reg_gmut_coef[0][1]                   = 1428,
	.reg_gmut_coef[0][2]                   = 188,
	.reg_gmut_coef[1][0]                   = 300,
	.reg_gmut_coef[1][1]                   = 3994,
	.reg_gmut_coef[1][2]                   = 49,
	.reg_gmut_coef[2][0]                   = 71,
	.reg_gmut_coef[2][1]                   = 382,
	.reg_gmut_coef[2][2]                   = 3890,
	.reg_matrixi_en_ctrl                   = 1,
	.reg_matrixo_en_ctrl                   = 1,
	.reg_vcbus_rd_idx                      = 0,
	.reg_gclk_ctrl0                        = 0,
	.reg_piecewise_mode                    = 0,
	.reg_hist_win_mode                     = 1,
	.reg_maxRGB_rshift                     = 0,
	.reg_maxRGB_sel                        = 0,
	.reg_hdr2_gm_comp_en                   = 0,
	.reg_hdr_comp_ofst_r                   = 85900,
	.reg_hdr_comp_ofst_g                   = 85900,
	.reg_hdr_comp_ofst_b                   = 85900,
	.reg_hdr_comp_min_r                    = 510025,
	.reg_hdr_comp_min_g                    = 472965,
	.reg_hdr_comp_min_b                    = 467019,
	.reg_hdr_comp_rat_r                    = 152108,
	.reg_hdr_comp_rat_g                    = 472965,
	.reg_hdr_comp_rat_b                    = 467019,
	.reg_omax_sync_gain_sft                = 0,
	.reg_omax_sync_gain                    = 100,
	.reg_cgain_pos                         = 1,
	.reg_ogain_inser                       = 0
};

struct aml_vicp_hdr_reg_s hdr2gm1_reg = {
	.reg_hdr_demo_mode                     = 0,
	.reg_ergb_sel_mode                     = 0,
	.reg_din_swap                          = 0,
	.reg_out_rgb                           = 0,
	.reg_only_mat                          = 0,
	.reg_mtrxo_en                          = 1,
	.reg_mtrxi_en                          = 1,
	.reg_hdr2_top_en                       = 1,
	.reg_c_gain_mode                       = 1,
	.reg_gmut_mode                         = 2,
	.reg_in_shift                          = 0,
	.reg_in_fmt                            = 1,
	.reg_eo_enable                         = 1,
	.reg_oe_enable                         = 1,
	.reg_ogain_enable                      = 1,
	.reg_cgain_enable                      = 0,
	.reg_mtrxi_coef[0][0]                  = 1024,
	.reg_mtrxi_coef[0][1]                  = 0,
	.reg_mtrxi_coef[0][2]                  = 1510,
	.reg_mtrxi_coef[1][0]                  = 1024,
	.reg_mtrxi_coef[1][1]                  = -168,
	.reg_mtrxi_coef[1][2]                  = -585,
	.reg_mtrxi_coef[2][0]                  = 1024,
	.reg_mtrxi_coef[2][1]                  = 1926,
	.reg_mtrxi_coef[2][2]                  = 0,
	.reg_mtrxi_coef[3][0]                  = 0,
	.reg_mtrxi_coef[3][1]                  = 0,
	.reg_mtrxi_coef[3][2]                  = 0,
	.reg_mtrxi_coef[4][0]                  = 0,
	.reg_mtrxi_coef[4][1]                  = 0,
	.reg_mtrxi_coef[4][2]                  = 0,
	.reg_mtrxi_offst_oup[0]                = 0,
	.reg_mtrxi_offst_oup[1]                = 0,
	.reg_mtrxi_offst_oup[2]                = 0,
	.reg_mtrxi_offst_inp[0]                = 0,
	.reg_mtrxi_offst_inp[1]                = -512,
	.reg_mtrxi_offst_inp[2]                = -512,
	.reg_mtrxo_coef[0][0]                  = 745,
	.reg_mtrxo_coef[0][1]                  = 2506,
	.reg_mtrxo_coef[0][2]                  = 253,
	.reg_mtrxo_coef[1][0]                  = -411,
	.reg_mtrxo_coef[1][1]                  = -1381,
	.reg_mtrxo_coef[1][2]                  = 1792,
	.reg_mtrxo_coef[2][0]                  = 1792,
	.reg_mtrxo_coef[2][1]                  = -1628,
	.reg_mtrxo_coef[2][2]                  = -164,
	.reg_mtrxo_coef[3][0]                  = 0,
	.reg_mtrxo_coef[3][1]                  = 0,
	.reg_mtrxo_coef[3][2]                  = 0,
	.reg_mtrxo_coef[4][0]                  = 0,
	.reg_mtrxo_coef[4][1]                  = 0,
	.reg_mtrxo_coef[4][2]                  = 0,
	.reg_mtrxo_offst_oup[0]                = 64,
	.reg_mtrxo_offst_oup[1]                = 512,
	.reg_mtrxo_offst_oup[2]                = 512,
	.reg_mtrxo_offst_inp[0]                = 0,
	.reg_mtrxo_offst_inp[1]                = 0,
	.reg_mtrxo_offst_inp[2]                = 0,
	.reg_mtrxi_comp_thrd                   = 0,
	.reg_mtrxi_rs                          = 0,
	.reg_mtrxi_clmod                       = 0,
	.reg_mtrxo_comp_thrd                   = 0,
	.reg_mtrxo_rs                          = 0,
	.reg_mtrxo_clmod                       = 0,
	.reg_adpscl_shift1                     = 9,
	.reg_adpscl_shift0                     = 12,
	.reg_cgain_oft[0]                      = 0,
	.reg_cgain_oft[1]                      = 512,
	.reg_cgain_oft[2]                      = 512,
	.reg_c_gain_lim_coef[0]                = 920,
	.reg_c_gain_lim_coef[1]                = 2376,
	.reg_c_gain_lim_coef[2]                = 208,
	.reg_sel_opt                           = 1,
	.reg_c_gain_lim_maxrgb                 = 1023,
	.reg_adpscl1_sft                       = 12,
	.reg_ogain_blend                       = 0,
	.reg_adpscl_sel_opt                    = 1,
	.reg_adpscl_max                        = 63,
	.reg_adpscl_clip_en                    = 0,
	.reg_adpscl1_mode                      = 1,
	.reg_adpscl_mode                       = 0,
	.reg_adpscl_alpha[0]                   = 1024,
	.reg_adpscl_alpha[1]                   = 1024,
	.reg_adpscl_alpha[2]                   = 1024,
	.reg_adpscl_shift2[0]                  = 12,
	.reg_adpscl_shift2[1]                  = 9,
	.reg_adpscl_shift2[2]                  = 10,
	.reg_adpscl_beta_s[0]                  = 0,
	.reg_adpscl_beta_s[1]                  = 0,
	.reg_adpscl_beta_s[2]                  = 0,
	.reg_adpscl_beta[0]                    = 0,
	.reg_adpscl_beta[1]                    = 0,
	.reg_adpscl_beta[2]                    = 0,
	.reg_adpscl_ys_coef[0]                 = 1076,
	.reg_adpscl_ys_coef[1]                 = 2777,
	.reg_adpscl_ys_coef[2]                 = 243,
	.reg_new_mode                          = 0,
	.reg_gmut_shift                        = 12,
	.reg_gmut_coef[0][0]                   = 25666,
	.reg_gmut_coef[0][1]                   = -9082,
	.reg_gmut_coef[0][2]                   = -1125,
	.reg_gmut_coef[1][0]                   = -1925,
	.reg_gmut_coef[1][1]                   = 17510,
	.reg_gmut_coef[1][2]                   = -128,
	.reg_gmut_coef[2][0]                   = -281,
	.reg_gmut_coef[2][1]                   = -1555,
	.reg_gmut_coef[2][2]                   = 17292,
	.reg_matrixi_en_ctrl                   = 1,
	.reg_matrixo_en_ctrl                   = 1,
	.reg_vcbus_rd_idx                      = 0,
	.reg_gclk_ctrl0                        = 0,
	.reg_piecewise_mode                    = 0,
	.reg_hist_win_mode                     = 1,
	.reg_maxRGB_rshift                     = 0,
	.reg_maxRGB_sel                        = 0,
	.reg_hdr2_gm_comp_en                   = 0,
	.reg_hdr_comp_ofst_r                   = 85900,
	.reg_hdr_comp_ofst_g                   = 85900,
	.reg_hdr_comp_ofst_b                   = 85900,
	.reg_hdr_comp_min_r                    = 510025,
	.reg_hdr_comp_min_g                    = 472965,
	.reg_hdr_comp_min_b                    = 467019,
	.reg_hdr_comp_rat_r                    = 152108,
	.reg_hdr_comp_rat_g                    = 472965,
	.reg_hdr_comp_rat_b                    = 467019,
	.reg_omax_sync_gain_sft                = 0,
	.reg_omax_sync_gain                    = 100,
	.reg_cgain_pos                         = 1,
	.reg_ogain_inser                       = 0
};

static void vid_cmpr_hdr2_mtrix(int only_matrix, int rgb2yuv_in, int hdr2_fmt,
	int out_matrix_fmt)
{
	int rgb2yuvpre[3]	= {0, 0, 0};
	int rgb2yuvpos[3]	= {64, 512, 512};
	int yuv2rgbpre[3]	= {-64, -512, -512};
	int yuv2rgbpos[3]	= {0, 0, 0};
	int i;
	int mat_conv_en = 0;
	int pre_offset[3] = {0};
	int post_offset[3] = {0};
	int mat_coef[15] = {0};
	//int clip_enable[3]	 = {0,0,0};
	//int hilt_color[3]	 = {0,0,0};
	int yuv2rgb_in = 0;

	yuv2rgb_in = rgb2yuv_in == 0;

	if (yuv2rgb_in) {
		mat_conv_en = 1;
		for (i = 0; i < 3; i++) {
			pre_offset[i] = yuv2rgbpre[i];
			post_offset[i] = yuv2rgbpos[i];
		}
		for (i = 0; i < 15; i++) {
			//mat_coef[i] = ycbcr2rgb[i];
			mat_coef[i] = only_matrix ? ycbcr2rgb[i] :
				((hdr2_fmt == 2) ? yuv2rgbmat[i] : ycbcr2rgb_ncl2020[i]);
		}
	} else if (rgb2yuv_in) {
		mat_conv_en = 1;
		for (i = 0; i < 3; i++) {
			pre_offset[i] = rgb2yuvpre[i];
			post_offset[i] = rgb2yuvpos[i];
		}

		for (i = 0; i < 15; i++)
			mat_coef[i] = rgb2ycbcr[i];
	}

	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_COEF00_01,
		(mat_coef[0 * 3 + 0] << 16) | (mat_coef[0 * 3 + 1] & 0x1FFF));
	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_COEF02_10,
		(mat_coef[0 * 3 + 2] << 16) | (mat_coef[1 * 3 + 0] & 0x1FFF));
	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_COEF11_12,
		(mat_coef[1 * 3 + 1] << 16) | (mat_coef[1 * 3 + 2] & 0x1FFF));
	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_COEF20_21,
		(mat_coef[2 * 3 + 0] << 16) | (mat_coef[2 * 3 + 1] & 0x1FFF));
	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_COEF22, mat_coef[2 * 3 + 2]);
	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_OFFSET0_1,
		(post_offset[0] << 16) | (post_offset[1] & 0xFFF));
	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_OFFSET2,  post_offset[2]);
	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_PRE_OFFSET0_1,
		(pre_offset[0] << 16) | (pre_offset[1] & 0xFFF));
	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_PRE_OFFSET2, pre_offset[2]);
	write_vicp_reg(VID_CMPR_HDR2_MATRIXI_EN_CTRL, mat_conv_en);
	// Wr_reg_bits(VID_CMPR_HDR2_CTRL,mat_conv_en,14,1);//in matrix en

	if (only_matrix == 0) {
		if (out_matrix_fmt == 0) {
			mat_conv_en = 1;
			for (i = 0; i < 3; i++) {
				pre_offset[i] = rgb2yuvpre[i];
				post_offset[i] = rgb2yuvpos[i];
			}

			for (i = 0; i < 15; i++) {
				if (hdr2_fmt == 0)
					mat_coef[i] = rgb2ycbcr_ncl2020[i];
				else
					mat_coef[i] = rgb2ycbcr_709[i];
			}
		} else if (out_matrix_fmt == 1) {
			mat_conv_en = 0;
		}

		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_COEF00_01,
		(mat_coef[0 * 3 + 0] << 16) | (mat_coef[0 * 3 + 1] & 0x1FFF));
		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_COEF02_10,
			(mat_coef[0 * 3 + 2] << 16) | (mat_coef[1 * 3 + 0] & 0x1FFF));
		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_COEF11_12,
			(mat_coef[1 * 3 + 1] << 16) | (mat_coef[1 * 3 + 2] & 0x1FFF));
		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_COEF20_21,
			(mat_coef[2 * 3 + 0] << 16) | (mat_coef[2 * 3 + 1] & 0x1FFF));
		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_COEF22, mat_coef[2 * 3 + 2]);
		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_OFFSET0_1,
			(post_offset[0] << 16) | (post_offset[1] & 0xFFF));
		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_OFFSET2, post_offset[2]);
		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_PRE_OFFSET0_1,
			(pre_offset[0] << 16) | (pre_offset[1] & 0xFFF));
		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_PRE_OFFSET2,  pre_offset[2]);
		write_vicp_reg(VID_CMPR_HDR2_CGAIN_OFFT, (post_offset[2] << 16) | post_offset[1]);
		write_vicp_reg(VID_CMPR_HDR2_MATRIXO_EN_CTRL, mat_conv_en);
		//Wr_reg_bits(VID_CMPR_HDR2_CTRL,mat_conv_en,15,1);// out matrix en
	}
	vicp_reg_set_bits(VID_CMPR_HDR2_CTRL, only_matrix, 16, 1);// hdr2 used as matrix
}

void vid_cmpr_hdr2(int hdr2_top_en, int is_hdr_10bit, int hdr2_only_mat, int hdr2_fmt_cfg,
	int in_fmt, int rgb_out_en)
{
	struct aml_vicp_hdr_reg_s aml_vicp_hdr_reg;
	int *eotf_lut = NULL;
	int *oetf_lut = NULL;
	int *ogain_lut = NULL;
	int *ogain_lut1 = NULL;
	int *cgain_lut = NULL;
	int i = 0;
	int c_gain_lim_coef[3] = {0};
	int adpscl_mode = 0;
	int adpscl1_mode = 5;
	int adpscl_max =  0;
	int adpscl1_sft = 1;
	int adpscl_ogain_blend = 0;
	int only_matrix = hdr2_only_mat;
	u32 HDR2_10BIT = is_hdr_10bit;
	u32 reg_data	 = 0;
	int din_swap	 = 0;
	int mtrxo_en	 = 1;
	int mtrxi_en	 = 1;
	int cgain_mode	 = 1;
	int gmut_mode	 = 1;
	int eo_enable	 = 1;
	int oe_enable	 = 1;
	int ogain_enable = 1;
	int cgain_enable = 1;
	//int reg_ergb_sel_mode = 0;
	int gmut_coef[3][3] = {0};
	int gmut_shift = 0;
	int adpscl_enable[3] = {0};
	int adpscl_alpha[3] = {0};
	int adpscl_shift[3] = {0};
	int adpscl_ys_coef[3] = {0};
	int adpscl_beta[3] = {0};
	int adpscl_beta_s[3] = {0};
	//int proc_dw;

	if (hdr2_only_mat) {
		vicp_print(VICP_INFO, "%s: hdr2_only_mat.\n", __func__);
		vid_cmpr_hdr2_mtrix(1, !in_fmt, in_fmt, 0);
		write_vicp_reg_bits(VID_CMPR_HDR2_CTRL, only_matrix, 16, 1);
		write_vicp_reg_bits(VID_CMPR_HDR2_CTRL, hdr2_top_en, 13, 1);
		return;
	} else if (!hdr2_top_en) {
		vicp_print(VICP_INFO, "%s: hdr disable.\n", __func__);
		write_vicp_reg_bits(VID_CMPR_HDR2_CTRL, only_matrix, 16, 1);
		write_vicp_reg_bits(VID_CMPR_HDR2_CTRL, hdr2_top_en, 13, 1);
		return;
	}

	only_matrix = 0;
	//(gamma -> pq)sdr to hdr
	if (hdr2_fmt_cfg == 0) {
		din_swap     = 0;
		mtrxo_en     = 1;
		mtrxi_en     = 1;
		eo_enable    = 1;
		oe_enable    = 1;
		ogain_enable = 1;
		cgain_enable = 0;

		if (HDR2_10BIT == 0) {
			eotf_lut = s2h_eotf_lut;
			oetf_lut = s2h_oetf_lut;
			ogain_lut = s2h_ogain_lut0;
			ogain_lut1 = s2h_ogain_lut1;
			cgain_lut = s2h_cgain_lut;
		} else if (HDR2_10BIT == 1) {
			eotf_lut = s2h_eotf_lut;
			oetf_lut  = s2h_oetf_lut;
			ogain_lut = s2h_ogain_lut0;
			ogain_lut1 = s2h_ogain_lut1;
			cgain_lut = s2h_cgain_lut;
		}
		//gmut
		gmut_mode = 1;
		for (i = 0; i < 9; i++)
			gmut_coef[i / 3][i % 3] = ncl_709_2020[i];
		gmut_shift = 11;
		// c gain
		cgain_mode = 1;
		for (i = 0; i < 3; i++)
			c_gain_lim_coef[i] = rgb2ycbcr_ncl2020[i] << 2;
		// oogain
		adpscl_mode = 1;// u2 : 0, nolinear input, 1, max linear, 2, adpscl mode
		adpscl_max = 24;
		for (i = 0; i < 3; i++) {
			adpscl_enable[i] = 0;
			adpscl_alpha[i] = 10000 * (1 << 12) / 1000;
			adpscl_shift[i] = 12;
			adpscl_ys_coef[i] = rgb2ycbcr_ncl2020[i] << 1;
			adpscl_beta_s[i] = 0;
			adpscl_beta[i] = FLTZERO;
		}
	} else if (hdr2_fmt_cfg == 1 ||
		hdr2_fmt_cfg == 3 ||
		hdr2_fmt_cfg == 4) {//hdr10 to gamma hdr to sdr , 3: hlg+,  4: hdr vivid
		din_swap     = 0;
		mtrxo_en     = 1;
		mtrxi_en     = 1;
		cgain_mode   = 1;
		gmut_mode    = 1;
		eo_enable    = 1;
		oe_enable    = 1;
		ogain_enable = 1;
		cgain_enable = 0;
		eotf_lut = h2s_eotf_lut;
		oetf_lut  = h2s_oetf_lut;
		ogain_lut = h2s_ogain_lut0;
		ogain_lut1 = h2s_ogain_lut1;
		cgain_lut = h2s_cgain_lut;
		//gmut
		gmut_mode = 1;
		for (i = 0; i < 9; i++)
			gmut_coef[i / 3][i % 3] = ncl_709_2020[i];//s16 : gammut coef
		gmut_shift = 11; // mult shift  means: if shift = 14, coef = 0x4000; gain = 1

		// c gain
		cgain_mode = 0;
		for (i = 0; i < 3; i++)
			c_gain_lim_coef[i] = rgb2ycbcr_ncl2020[i] << 2;
		// oogain
		adpscl_mode = 1;// u2 : 0, nolinear input, 1, max linear, 2, adpscl mode
		adpscl_max = 24;
		for (i = 0; i < 3; i++) {
			adpscl_enable[i] = 0;
			adpscl_alpha[i] = 1000 * (1 << 12) / 10000;
			adpscl_shift[i] = 12;
			adpscl_ys_coef[i] = rgb2ycbcr_ncl2020[i] << 1;
			adpscl_beta_s[i] = 0;
			adpscl_beta[i] = FLTZERO;
		}
	} else if (hdr2_fmt_cfg == 2) {
		din_swap     = 0;
		mtrxo_en     = 1;
		mtrxi_en     = 1;
		cgain_mode   = 0;
		gmut_mode    = 1;
		eo_enable    = 1;
		oe_enable    = 1;
		ogain_enable = 1;
		cgain_enable = 1;
	} else if (hdr2_fmt_cfg == 5) {
		din_swap     = 0;
		mtrxo_en     = 1;
		mtrxi_en     = 1;
		cgain_mode   = 1;
		gmut_mode    = 1;
		eo_enable    = 1;
		oe_enable    = 1;
		ogain_enable = 1;
		cgain_enable = 0;
		if (HDR2_10BIT == 0) {
			eotf_lut = s2h_eotf_lut;
			oetf_lut  = s2h_oetf_lut;
			ogain_lut = s2h_ogain_lut0;
			ogain_lut1 = s2h_ogain_lut1;
			cgain_lut = s2h_cgain_lut;
		} else if (HDR2_10BIT == 1) {
			eotf_lut = s2h_eotf_lut;
			oetf_lut = s2h_oetf_lut;
			ogain_lut = s2h_ogain_lut0;
			ogain_lut1 = s2h_ogain_lut1;
			cgain_lut = s2h_cgain_lut;
		}
	} else if (hdr2_fmt_cfg ==  6) {
		din_swap     = 0;
		mtrxo_en     = 1;
		mtrxi_en     = 1;
		cgain_mode   = 1;
		gmut_mode    = 2;
		eo_enable    = 1;
		oe_enable    = 1;
		ogain_enable = 1;
		cgain_enable = 0;
		if (HDR2_10BIT == 0) {
			eotf_lut = h2s_eotf_lut;
			oetf_lut = h2s_oetf_lut;
			ogain_lut = h2s_ogain_lut0;
			ogain_lut1 = h2s_ogain_lut1;
			cgain_lut = h2s_cgain_lut;
		} else if (HDR2_10BIT == 1) {
			eotf_lut = h2s_eotf_lut;
			oetf_lut = h2s_oetf_lut;
			ogain_lut = h2s_ogain_lut0;
			ogain_lut1 = h2s_ogain_lut1;
			cgain_lut = h2s_cgain_lut;
		}
	} else {
		vicp_print(VICP_HDR2, "vicp hdr: invalid case.\n");
		return;
	}

	if (!eotf_lut || !oetf_lut || !ogain_lut || !ogain_lut1 || !cgain_lut) {
		vicp_print(VICP_ERROR, "NULL param.\n");
		return;
	}

	if (hdr2_fmt_cfg == 4) {
		cgain_mode   = 1;
		gmut_mode    = 2;
		ogain_enable = 1;
		cgain_enable = 1;
	}

	write_vicp_reg(VID_CMPR_HDR2_CTRL, 0 << 24 | //ergb_sel_mode
			din_swap	 << 18 |
			rgb_out_en	 << 17 |
			0		 << 16 |
			mtrxo_en	 << 15 |
			mtrxi_en	 << 14 |
			hdr2_top_en	 << 13 |
			cgain_mode	 << 12 |
			gmut_mode	 << 6 |
			in_fmt		 << 4 |
			eo_enable	 << 3 |
			oe_enable	 << 2 |
			ogain_enable << 1 |
			cgain_enable << 0);

	vid_cmpr_hdr2_mtrix(0, !in_fmt, in_fmt, rgb_out_en);

	// config gmut coef
	write_vicp_reg(VID_CMPR_HDR2_GMUT_CTRL, gmut_shift);
	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF0, gmut_coef[0][1] << 16 | gmut_coef[0][0]);
	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF1, gmut_coef[1][0] << 16 | gmut_coef[0][2]);
	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF2, gmut_coef[1][2] << 16 | gmut_coef[1][1]);
	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF3, gmut_coef[2][1] << 16 | gmut_coef[2][0]);
	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF4, gmut_coef[2][2]);

	// config c gain
	write_vicp_reg(VID_CMPR_HDR2_CGAIN_COEF0, c_gain_lim_coef[1] << 16 | c_gain_lim_coef[0]);
	write_vicp_reg(VID_CMPR_HDR2_CGAIN_COEF1, 1 << 31 |
						((1 << (OE_BW + 16)) - 1) << 16 |
						c_gain_lim_coef[2]);

	// config adaptive scaler
	write_vicp_reg(VID_CMPR_HDR2_ADPS_CTRL, adpscl1_sft << 20 |
						adpscl_ogain_blend << 17 |
						1 << 16 |
						adpscl_max << 8 |
						//adpscl_clip_en <<7 |
						adpscl_enable[2] << 6 |
						adpscl_enable[1] << 5 |
						adpscl_enable[0] << 4 |
						adpscl1_mode << 2 |
						adpscl_mode);
	write_vicp_reg(VID_CMPR_HDR2_ADPS_ALPHA0, adpscl_alpha[1] << 16 | adpscl_alpha[0]);
	write_vicp_reg(VID_CMPR_HDR2_ADPS_ALPHA1, adpscl_shift[0] << 28 |
						adpscl_shift[1] << 20 |
						adpscl_shift[2] << 16 |
						adpscl_alpha[2]);
	write_vicp_reg(VID_CMPR_HDR2_ADPS_BETA0, adpscl_beta_s[0] << 20 | adpscl_beta[0]);
	write_vicp_reg(VID_CMPR_HDR2_ADPS_BETA1, adpscl_beta_s[1] << 20 | adpscl_beta[1]);
	write_vicp_reg(VID_CMPR_HDR2_ADPS_BETA2, adpscl_beta_s[2] << 20 | adpscl_beta[2]);
	write_vicp_reg(VID_CMPR_HDR2_ADPS_COEF0, adpscl_ys_coef[1] << 16 | adpscl_ys_coef[0]);
	write_vicp_reg(VID_CMPR_HDR2_ADPS_COEF1, adpscl_ys_coef[2]);

	// config eotf lut
	write_vicp_reg(VID_CMPR_HDR2_EOTF_LUT_ADDR_PORT, 0x0);
	for (i = 0; i < 148; i++)
		write_vicp_reg(VID_CMPR_HDR2_EOTF_LUT_DATA_PORT, eotf_lut[i]);

	// config oetf lut
	write_vicp_reg(VID_CMPR_HDR2_OETF_LUT_ADDR_PORT, 0x0);
	for (i = 0; i < 74; i++) {
		if (HDR2_10BIT)
			write_vicp_reg(VID_CMPR_HDR2_OETF_LUT_DATA_PORT,
				((oetf_lut[i * 2 + 1] >> 2) << 16) + (oetf_lut[i * 2] >> 2));
		else
			write_vicp_reg(VID_CMPR_HDR2_OETF_LUT_DATA_PORT,
				(oetf_lut[i * 2 + 1] << 16) + oetf_lut[i * 2]);
	}
	write_vicp_reg(VID_CMPR_HDR2_OETF_LUT_DATA_PORT, oetf_lut[148]);

	// config ogain lut
	write_vicp_reg(VID_CMPR_HDR2_OGAIN_LUT_ADDR_PORT, 0x0);
	for (i = 0; i < 74; i++)
		write_vicp_reg(VID_CMPR_HDR2_OGAIN_LUT_DATA_PORT,
			(ogain_lut[i * 2 + 1] << 16) + ogain_lut[i * 2]);
	write_vicp_reg(VID_CMPR_HDR2_OGAIN_LUT_DATA_PORT, ogain_lut[148]);

	// config ogain lut
	write_vicp_reg(VID_CMPR_HDR2_OGAIN_LUT1_ADDR_PORT, 0x0);
	for (i = 0; i < 149; i++)
		write_vicp_reg(VID_CMPR_HDR2_OGAIN_LUT1_DATA_PORT, ogain_lut1[i]);

	// config cgain lut
	write_vicp_reg(VID_CMPR_HDR2_CGAIN_LUT_ADDR_PORT, 0x0);
	for (i = 0;  i < 32; i++)
		write_vicp_reg(VID_CMPR_HDR2_CGAIN_LUT_DATA_PORT,
			(cgain_lut[i * 2 + 1] << 16) + cgain_lut[i * 2]);
	write_vicp_reg(VID_CMPR_HDR2_CGAIN_LUT_DATA_PORT, cgain_lut[64]);

	if (hdr2_fmt_cfg == 0) {  //sdr to hdr
		memcpy(&aml_vicp_hdr_reg, &sdr2hdr_reg, sizeof(aml_vicp_hdr_reg));
	} else if (hdr2_fmt_cfg == 1 || hdr2_fmt_cfg == 3) { //hdr to sdr,  hlg+
		memcpy(&aml_vicp_hdr_reg, &hdr2sdr_reg, sizeof(aml_vicp_hdr_reg));
		if (hdr2_fmt_cfg == 3) {  //hlg+
			aml_vicp_hdr_reg.reg_adpscl1_sft = (HDR2_10BIT == 1) ? 9 : 10;
			aml_vicp_hdr_reg.reg_ogain_blend = 1;//use ogain lut1
		}
	} else if (hdr2_fmt_cfg == 4) {
		memcpy(&aml_vicp_hdr_reg, &hdr2vivid_reg, sizeof(aml_vicp_hdr_reg));
	} else if (hdr2_fmt_cfg == 5) {
		memcpy(&aml_vicp_hdr_reg, &hdr2gm0_reg, sizeof(aml_vicp_hdr_reg));
	} else if (hdr2_fmt_cfg == 6) {
		memcpy(&aml_vicp_hdr_reg, &hdr2gm1_reg, sizeof(aml_vicp_hdr_reg));
	}

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_c_gain_lim_coef[1] & ((1L << (27 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_c_gain_lim_coef[0] & ((1L << (11 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_CGAIN_COEF0, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_sel_opt & ((1L << (31 - 31 + 1)) - 1)) << 31;
	reg_data |= (aml_vicp_hdr_reg.reg_c_gain_lim_maxrgb & ((1L << (27 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_c_gain_lim_coef[2] & ((1L << (11 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_CGAIN_COEF1, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl1_sft & ((1L << (23 - 20 + 1)) - 1)) << 20;
	reg_data |= (aml_vicp_hdr_reg.reg_ogain_blend & ((1L << (17 - 17 + 1)) - 1)) << 17;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_sel_opt & ((1L << (16 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_max & ((1L << (13 - 8 + 1)) - 1)) << 8;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_clip_en & ((1L << (7 - 7 + 1)) - 1)) << 7;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_bypass[2] & ((1L << (6 - 6 + 1)) - 1)) << 6;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_bypass[1] & ((1L << (5 - 5 + 1)) - 1)) << 5;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_bypass[0] & ((1L << (4 - 4 + 1)) - 1)) << 4;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl1_mode & ((1L << (3 - 2 + 1)) - 1)) << 2;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_mode & ((1L << (1 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_ADPS_CTRL, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_alpha[1] & ((1L << (29 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_alpha[0] & ((1L << (13 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_ADPS_ALPHA0, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_shift0 & ((1L << (31 - 28 + 1)) - 1)) << 28;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_shift1 & ((1L << (24 - 20 + 1)) - 1)) << 20;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_shift2[2] & ((1L << (19 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_alpha[2] & ((1L << (13 - 0 + 1)) - 1))  << 0;

	write_vicp_reg(VID_CMPR_HDR2_ADPS_ALPHA1, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_beta_s[0] & ((1L << (20 - 20 + 1)) - 1)) << 20;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_beta[0] & ((1L << (19 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_ADPS_BETA0, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_beta_s[1] & ((1L << (20 - 20 + 1)) - 1)) << 20;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_beta[1] & ((1L << (19 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_ADPS_BETA1, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_beta_s[2] & ((1L << (20 - 20 + 1)) - 1)) << 20;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_beta[2] & ((1L << (19 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_ADPS_BETA2, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_ys_coef[1] & ((1L << (27 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_ys_coef[0] & ((1L << (11 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_ADPS_COEF0, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_adpscl_ys_coef[2] & ((1L << (11 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_ADPS_COEF1, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_new_mode & ((1L << (4 - 4 + 1)) - 1)) << 4;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_shift & ((1L << (3 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_CTRL, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_coef[0][1] & ((1L << (31 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_coef[0][0] & ((1L << (15 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF0, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_coef[1][0] & ((1L << (31 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_coef[0][2] & ((1L << (15 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF1, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_coef[1][2] & ((1L << (31 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_coef[1][1] & ((1L << (15 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF2, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_coef[2][1] & ((1L << (31 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_coef[2][0] & ((1L << (15 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF3, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_gmut_coef[2][2] & ((1L << (15 - 0 + 1)) - 1)) << 0;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COEF4, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr2_gm_comp_en & 0x1) << 31;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr_comp_ofst_r & 0xfffff) << 8;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COMP0, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr_comp_ofst_g & 0xfffff) << 8;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COMP1, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr_comp_ofst_b & 0xfffff) << 8;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COMP2, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr_comp_min_r & 0xfffff) << 8;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COMP3, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr_comp_min_g & 0xfffff) << 8;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COMP4, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr_comp_min_b & 0xfffff) << 8;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COMP5, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr_comp_rat_r & 0x3fffff) << 8;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COMP6, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr_comp_rat_g & 0x3fffff) << 8;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COMP7, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_hdr_comp_rat_b & 0x3fffff) << 8;

	write_vicp_reg(VID_CMPR_HDR2_GMUT_COMP8, reg_data);

	reg_data = 0;
	reg_data |= (aml_vicp_hdr_reg.reg_omax_sync_gain_sft & ((1L << (29 - 26 + 1)) - 1)) << 26;
	reg_data |= (aml_vicp_hdr_reg.reg_omax_sync_gain & ((1L << (25 - 16 + 1)) - 1)) << 16;
	reg_data |= (aml_vicp_hdr_reg.reg_cgain_pos & ((1L << (3 - 2 + 1)) - 1)) << 2;
	reg_data |= (aml_vicp_hdr_reg.reg_ogain_inser & ((1L << (1 - 1 + 1)) - 1)) << 1;
	write_vicp_reg(VID_CMPR_HDR2_CGAIN_VIVID, reg_data);

	write_vicp_reg_bits(VID_CMPR_HDR2_CTRL, only_matrix, 16, 1);
	write_vicp_reg_bits(VID_CMPR_HDR2_CTRL, hdr2_top_en, 13, 1);
}
