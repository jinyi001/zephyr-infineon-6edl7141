/*
 * Copyright (c) 2026 YI JIN <jinyi_2001@foxmail.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Infineon MOTIX 6EDL7141 — DT-binding-safe constants.
 * Contains only field positions, value enumerations, and pure-arithmetic
 * helper macros.  Safe to #include from DTS files (no GENMASK/BIT).
 *
 * C drivers should include <zephyr/drivers/gate_driver/6edl7141_regs.h>
 * which pulls in this header and adds mask definitions.
 */

#ifndef ZEPHYR_INCLUDE_DT_BINDINGS_GATE_DRIVER_6EDL7141_H_
#define ZEPHYR_INCLUDE_DT_BINDINGS_GATE_DRIVER_6EDL7141_H_

/* ---- SUPPLY_CFG (0x11) ---- */
#define EDL7141_SUPPLY_CFG_PVCC_SETPT_Pos       0
#define EDL7141_PVCC_12V        0
#define EDL7141_PVCC_15V        1
#define EDL7141_PVCC_10V        2
#define EDL7141_PVCC_7V         3

#define EDL7141_SUPPLY_CFG_CS_REF_CFG_Pos        2
#define EDL7141_VREF_DVDD_1_2   0
#define EDL7141_VREF_DVDD_5_12  1
#define EDL7141_VREF_DVDD_1_3   2
#define EDL7141_VREF_DVDD_1_4   3

#define EDL7141_SUPPLY_CFG_DVDD_OCP_CFG_Pos      4
#define EDL7141_OCP_THR_450     0
#define EDL7141_OCP_THR_300     1
#define EDL7141_OCP_THR_150     2
#define EDL7141_OCP_THR_50      3

#define EDL7141_SUPPLY_CFG_DVDD_SFTSTRT_Pos      6

#define EDL7141_SUPPLY_CFG_DVDD_SETPT_Pos        10
#define EDL7141_DVDD_VSENSE     0
#define EDL7141_DVDD_3_3        2
#define EDL7141_DVDD_5          3

#define EDL7141_SUPPLY_CFG_BK_FREQ_Pos           12
#define EDL7141_BK_FREQ_500K    0
#define EDL7141_BK_FREQ_1M      1

#define EDL7141_SUPPLY_CFG_DVDD_TON_DELAY_Pos    13
#define EDL7141_SUPPLY_CFG_CP_PRECHARGE_EN_Pos   15

/* ---- PWM_CFG (0x13) ---- */
#define EDL7141_PWM_CFG_PWM_MODE_Pos        0
#define EDL7141_PWM_MODE_6      0
#define EDL7141_PWM_MODE_3      1
#define EDL7141_PWM_MODE_1      2
#define EDL7141_PWM_MODE_1HALL  3

#define EDL7141_PWM_CFG_FREEW_CFG_Pos       3
#define EDL7141_FREEW_ACTIVE    0
#define EDL7141_FREEW_DIODE     1

#define EDL7141_PWM_CFG_BRAKE_CFG_Pos       4
#define EDL7141_BRAKE_LOW       0
#define EDL7141_BRAKE_HIGH      1
#define EDL7141_BRAKE_HIGHZ     2
#define EDL7141_BRAKE_HIGH_LOW  3

#define EDL7141_PWM_CFG_RECIRC_Pos          6

/* ---- SENSOR_CFG (0x14) ---- */
#define EDL7141_SENSOR_CFG_HALL_DEGLITCH_Pos    0
#define EDL7141_HALL_DEGLITCH_0ns       0
#define EDL7141_HALL_DEGLITCH_640ns     1
#define EDL7141_HALL_DEGLITCH_1280ns    2
#define EDL7141_HALL_DEGLITCH_1920ns    3

#define EDL7141_SENSOR_CFG_OTS_DIS_Pos      4
#define EDL7141_OTS_EN          0
#define EDL7141_OTS_DIS         1

#define EDL7141_SENSOR_CFG_CS_TMODE_Pos     5
#define EDL7141_CS_ACTIVE_GLx_H     0
#define EDL7141_CS_ACTIVE_GHx_H     1
#define EDL7141_CS_ACTIVE_ALWAYS    2

/* ---- WD_CFG (0x15) ---- */
#define EDL7141_WD_CFG_WD_EN_Pos        0
#define EDL7141_WD_DIS          0
#define EDL7141_WD_EN           1

#define EDL7141_WD_CFG_WD_INSEL_Pos     1
#define EDL7141_WDIN_DRV        0
#define EDL7141_WDIN_DVDD       2
#define EDL7141_WDIN_CPUMP      3
#define EDL7141_WDIN_RDREG      4

#define EDL7141_WD_CFG_WD_FLTCFG_Pos    4
#define EDL7141_WD_CFG_WD_TIMER_T_Pos   5

/* ---- IDRIVE_CFG (0x17) ---- */
#define EDL7141_IDRIVE_CFG_IHS_SRC_Pos      0
#define EDL7141_IDRIVE_CFG_IHS_SINK_Pos     4
#define EDL7141_IDRIVE_CFG_ILS_SRC_Pos      8
#define EDL7141_IDRIVE_CFG_ILS_SINK_Pos     12
#define EDL7141_IDRIVE_10mA     0
#define EDL7141_IDRIVE_20mA     1
#define EDL7141_IDRIVE_30mA     2
#define EDL7141_IDRIVE_40mA     3
#define EDL7141_IDRIVE_50mA     4
#define EDL7141_IDRIVE_60mA     5
#define EDL7141_IDRIVE_80mA     6
#define EDL7141_IDRIVE_100mA    7
#define EDL7141_IDRIVE_125mA    8
#define EDL7141_IDRIVE_150mA    9
#define EDL7141_IDRIVE_175mA    10
#define EDL7141_IDRIVE_200mA    11
#define EDL7141_IDRIVE_250mA    12
#define EDL7141_IDRIVE_300mA    13
#define EDL7141_IDRIVE_400mA    14
#define EDL7141_IDRIVE_500mA    15

/* ---- IDRIVE_PRE_CFG (0x18) ---- */
#define EDL7141_IDRIVE_PRE_CFG_I_PRE_SRC_Pos   0
#define EDL7141_IDRIVE_PRE_CFG_I_PRE_SINK_Pos  4
#define EDL7141_IDRIVE_PRE_CFG_I_PRE_EN_Pos    8
#define EDL7141_PRE_10mA        0
#define EDL7141_PRE_20mA        1
#define EDL7141_PRE_30mA        2
#define EDL7141_PRE_40mA        3
#define EDL7141_PRE_50mA        4
#define EDL7141_PRE_60mA        5
#define EDL7141_PRE_80mA        6
#define EDL7141_PRE_100mA       7
#define EDL7141_PRE_125mA       8
#define EDL7141_PRE_150mA       9
#define EDL7141_PRE_175mA       10
#define EDL7141_PRE_200mA       11
#define EDL7141_PRE_250mA       12
#define EDL7141_PRE_300mA       13
#define EDL7141_PRE_400mA       14
#define EDL7141_PRE_500mA       15

/* ---- TDRIVE_SRC_CFG (0x19) / TDRIVE_SINK_CFG (0x1A) ---- */
#define EDL7141_TDRIVE_SRC_TDRIVE1_Pos  0
#define EDL7141_TDRIVE_SRC_TDRIVE2_Pos  8
#define EDL7141_TDRIVE_SINK_TDRIVE3_Pos 0
#define EDL7141_TDRIVE_SINK_TDRIVE4_Pos 8
/*
 * TDRIVE2/TDRIVE4: code 0 = 0 ns, then 10 ns steps up to 2550 ns.
 * TDRIVE1/TDRIVE3 use a different first step: code 0 = 0 ns, code 1 =
 * 50 ns, then 10 ns steps up to 2590 ns.  Callers must provide one of the
 * encodable values; these pure-arithmetic helpers intentionally do not
 * diagnose invalid values in a DTS expression.
 */
#define EDL7141_TDRIVE2_4_NS(ns) ((ns) / 10U)
#define EDL7141_TDRIVE1_3_NS(ns) \
	(((ns) == 0U) ? 0U : (((ns) - 40U) / 10U))
#define EDL7141_TDRIVE_NS(ns)    EDL7141_TDRIVE2_4_NS(ns)

/* ---- DT_CFG (0x1B) ---- */
#define EDL7141_DT_CFG_DT_RISE_Pos  0
#define EDL7141_DT_CFG_DT_FALL_Pos  8
/* dt_reg = (ns - 120 ns) / 80 ns  (range: 120 ns … 12040 ns) */
#define EDL7141_DT_MIN_NS        120U
#define EDL7141_DT_STEP_NS       80U
#define EDL7141_DT_MAX_CODE      0x95U
#define EDL7141_DT_NS(ns)        (((ns) - EDL7141_DT_MIN_NS) / \
					 EDL7141_DT_STEP_NS)

/* ---- CP_CFG (0x1C) ---- */
#define EDL7141_CP_CFG_CP_CLK_CFG_Pos       0
#define EDL7141_CP_CLK_781K     0
#define EDL7141_CP_CLK_390K     1
#define EDL7141_CP_CLK_195K     2
#define EDL7141_CP_CLK_1M562K   3

#define EDL7141_CP_CFG_CP_CLK_SS_DIS_Pos    2

/* ---- CSAMP_CFG (0x1D) ---- */
#define EDL7141_CSAMP_CFG_CS_GAIN_Pos           0
#define EDL7141_CS_GAIN_4VV      0
#define EDL7141_CS_GAIN_8VV      1
#define EDL7141_CS_GAIN_12VV     2
#define EDL7141_CS_GAIN_16VV     3
#define EDL7141_CS_GAIN_20VV     4
#define EDL7141_CS_GAIN_24VV     5
#define EDL7141_CS_GAIN_32VV     6
#define EDL7141_CS_GAIN_64VV     7

#define EDL7141_CSAMP_CFG_CS_GAIN_ANA_Pos       3
#define EDL7141_CS_GAIN_PROG_DIG    0
#define EDL7141_CS_GAIN_PROG_ANA    1

#define EDL7141_CSAMP_CFG_CS_EN_Pos             4
#define EDL7141_CSAMP_CFG_CS_BLANK_Pos          7
#define EDL7141_CSAMP_CFG_CS_EN_DCCAL_Pos       11
#define EDL7141_CSAMP_CFG_CS_OCP_DEGLITCH_Pos   12
#define EDL7141_CS_DEGLITCH_0us     0
#define EDL7141_CS_DEGLITCH_2us     1
#define EDL7141_CS_DEGLITCH_4us     2
#define EDL7141_CS_DEGLITCH_8us     3

#define EDL7141_CSAMP_CFG_CS_OCPFLT_CFG_Pos     14
#define EDL7141_OCP_FLT_COUNT_8    0
#define EDL7141_OCP_FLT_COUNT_16   1
#define EDL7141_OCP_FLT_ALL        2
#define EDL7141_OCP_FLT_NONE       3

/* ---- CSAMP_CFG2 (0x1E) ---- */
#define EDL7141_CSAMP_CFG2_CS_OCP_PTHR_Pos      0
#define EDL7141_CSAMP_CFG2_CS_OCP_NTHR_Pos      4
#define EDL7141_CSAMP_CFG2_CS_OCP_LATCH_Pos     8
#define EDL7141_CSAMP_CFG2_CS_MODE_Pos          9
#define EDL7141_CS_MODE_SHUNT_RES   0
#define EDL7141_CS_MODE_RDSON       1
#define EDL7141_CSAMP_CFG2_CS_OCP_BRAKE_Pos     10
#define EDL7141_CSAMP_CFG2_CS_TRUNC_DIS_Pos     11
#define EDL7141_CSAMP_CFG2_VREF_INSEL_Pos       12
#define EDL7141_CSAMP_CFG2_CS_NEG_OCP_DIS_Pos   13
#define EDL7141_CSAMP_CFG2_CS_AZ_CFG_Pos        14
#define EDL7141_CS_AUTOZERO_INT     0
#define EDL7141_CS_AUTOZERO_DIS     1
#define EDL7141_CS_AUTOZERO_EXT     2
#define EDL7141_CS_AUTOZERO_EXT_CPGATE 3

#endif /* ZEPHYR_INCLUDE_DT_BINDINGS_GATE_DRIVER_6EDL7141_H_ */
