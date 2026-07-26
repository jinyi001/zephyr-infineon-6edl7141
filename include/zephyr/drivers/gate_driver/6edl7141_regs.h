/*
 * Copyright (c) 2026 YI JIN <jinyi_2001@foxmail.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Infineon MOTIX 6EDL7141 register map — C driver header.
 * Includes the DT-bindings-safe constants (positions and value enumerations)
 * and adds register addresses, field masks (GENMASK/BIT), and SPI helpers.
 */

#ifndef ZEPHYR_INCLUDE_DRIVERS_GATE_DRIVER_6EDL7141_REGS_H_
#define ZEPHYR_INCLUDE_DRIVERS_GATE_DRIVER_6EDL7141_REGS_H_

#include <zephyr/sys/util.h>
#include <zephyr/dt-bindings/gate_driver/6edl7141.h>

/* ---- Register addresses ---- */

/* Status registers (read-only, 0x00-0x07) */
#define EDL7141_REG_FAULT_ST        0x00
#define EDL7141_REG_TEMP_ST         0x01
#define EDL7141_REG_SUPPLY_ST       0x02
#define EDL7141_REG_FUNCT_ST        0x03
#define EDL7141_REG_OTP_ST          0x04
#define EDL7141_REG_ADC_ST          0x05
#define EDL7141_REG_CP_ST           0x06
#define EDL7141_REG_DEVICE_ID       0x07
#define EDL7141_DEVICE_ID_EXPECTED  0x0006U

#define EDL7141_ST_ADDR_MIN         0x00
#define EDL7141_ST_ADDR_MAX         0x07

/* Config registers (read-write, 0x10-0x1F) */
#define EDL7141_REG_FAULTS_CLR      0x10
#define EDL7141_REG_SUPPLY_CFG      0x11
#define EDL7141_REG_ADC_CFG         0x12
#define EDL7141_REG_PWM_CFG         0x13
#define EDL7141_REG_SENSOR_CFG      0x14
#define EDL7141_REG_WD_CFG          0x15
#define EDL7141_REG_WD_CFG2         0x16
#define EDL7141_REG_IDRIVE_CFG      0x17
#define EDL7141_REG_IDRIVE_PRE_CFG  0x18
#define EDL7141_REG_TDRIVE_SRC_CFG  0x19
#define EDL7141_REG_TDRIVE_SINK_CFG 0x1A
#define EDL7141_REG_DT_CFG          0x1B
#define EDL7141_REG_CP_CFG          0x1C
#define EDL7141_REG_CSAMP_CFG       0x1D
#define EDL7141_REG_CSAMP_CFG2      0x1E
#define EDL7141_REG_OTP_PROG        0x1F

#define EDL7141_CFG_ADDR_MIN        0x10
#define EDL7141_CFG_ADDR_MAX        0x1F

/* Total shadow table size (indices 0x00-0x1F) */
#define EDL7141_REG_TABLE_SIZE      0x20

/* ---- Field masks ---- */

/* FAULT_ST (0x00) */
#define EDL7141_FAULT_ST_CS_OCP_Msk     GENMASK(2, 0)
#define EDL7141_FAULT_ST_CS_OCP_Pos     0
#define EDL7141_FAULT_ST_CP_FLT         BIT(3)
#define EDL7141_FAULT_ST_DVDD_OCP       BIT(4)
#define EDL7141_FAULT_ST_DVDD_UV        BIT(5)
#define EDL7141_FAULT_ST_DVDD_OV        BIT(6)
#define EDL7141_FAULT_ST_BK_OCP         BIT(7)
#define EDL7141_FAULT_ST_OTS            BIT(8)
#define EDL7141_FAULT_ST_OTW            BIT(9)
#define EDL7141_FAULT_ST_RLOCK          BIT(10)
#define EDL7141_FAULT_ST_WD             BIT(11)
#define EDL7141_FAULT_ST_OTP            BIT(12)
#define EDL7141_FAULT_ST_ANY_Msk        GENMASK(12, 0)

/* TEMP_ST (0x01) */
#define EDL7141_TEMP_ST_TEMP_VAL_Msk    GENMASK(6, 0)
#define EDL7141_TEMP_ST_TEMP_VAL_Pos    0

/* SUPPLY_ST (0x02) */
#define EDL7141_SUPPLY_ST_VCCLS_UV      BIT(0)
#define EDL7141_SUPPLY_ST_VCCHS_UV      BIT(1)
#define EDL7141_SUPPLY_ST_VCCLS_READY   EDL7141_SUPPLY_ST_VCCLS_UV
#define EDL7141_SUPPLY_ST_VCCHS_READY   EDL7141_SUPPLY_ST_VCCHS_UV
#define EDL7141_SUPPLY_ST_DVDD_UV       BIT(2)
#define EDL7141_SUPPLY_ST_DVDD_OV       BIT(3)
#define EDL7141_SUPPLY_ST_VDDB_UV       BIT(4)
#define EDL7141_SUPPLY_ST_VDDB_OV       BIT(5)
#define EDL7141_SUPPLY_ST_PVDD_Msk      GENMASK(12, 6)
#define EDL7141_SUPPLY_ST_PVDD_Pos      6

/* FAULTS_CLR (0x10) */
#define EDL7141_FAULTS_CLR_CLR_FLTS     BIT(0)
#define EDL7141_FAULTS_CLR_CLR_LATCH    BIT(1)

/* SUPPLY_CFG (0x11) */
#define EDL7141_SUPPLY_CFG_PVCC_SETPT_Msk       GENMASK(1, 0)
#define EDL7141_SUPPLY_CFG_CS_REF_CFG_Msk        GENMASK(3, 2)
#define EDL7141_SUPPLY_CFG_DVDD_OCP_CFG_Msk      GENMASK(5, 4)
#define EDL7141_SUPPLY_CFG_DVDD_SFTSTRT_Msk      GENMASK(9, 6)
#define EDL7141_SUPPLY_CFG_DVDD_SETPT_Msk        GENMASK(11, 10)
#define EDL7141_SUPPLY_CFG_BK_FREQ_Msk           BIT(12)
#define EDL7141_SUPPLY_CFG_DVDD_TON_DELAY_Msk    GENMASK(14, 13)
#define EDL7141_SUPPLY_CFG_CP_PRECHARGE_EN_Msk   BIT(15)

/* PWM_CFG (0x13) */
#define EDL7141_PWM_CFG_PWM_MODE_Msk        GENMASK(2, 0)
#define EDL7141_PWM_CFG_FREEW_CFG_Msk       BIT(3)
#define EDL7141_PWM_CFG_BRAKE_CFG_Msk       GENMASK(5, 4)
#define EDL7141_PWM_CFG_RECIRC_Msk          BIT(6)

/* SENSOR_CFG (0x14) */
#define EDL7141_SENSOR_CFG_HALL_DEGLITCH_Msk    GENMASK(3, 0)
#define EDL7141_SENSOR_CFG_OTS_DIS_Msk          BIT(4)
#define EDL7141_SENSOR_CFG_CS_TMODE_Msk         GENMASK(6, 5)

/* WD_CFG (0x15) */
#define EDL7141_WD_CFG_WD_EN_Msk        BIT(0)
#define EDL7141_WD_CFG_WD_INSEL_Msk     GENMASK(3, 1)
#define EDL7141_WD_CFG_WD_FLTCFG_Msk    BIT(4)
#define EDL7141_WD_CFG_WD_TIMER_T_Msk   GENMASK(14, 5)

/* IDRIVE_CFG (0x17) */
#define EDL7141_IDRIVE_CFG_IHS_SRC_Msk      GENMASK(3, 0)
#define EDL7141_IDRIVE_CFG_IHS_SINK_Msk     GENMASK(7, 4)
#define EDL7141_IDRIVE_CFG_ILS_SRC_Msk      GENMASK(11, 8)
#define EDL7141_IDRIVE_CFG_ILS_SINK_Msk     GENMASK(15, 12)

/* IDRIVE_PRE_CFG (0x18) */
#define EDL7141_IDRIVE_PRE_CFG_I_PRE_SRC_Msk   GENMASK(3, 0)
#define EDL7141_IDRIVE_PRE_CFG_I_PRE_SINK_Msk  GENMASK(7, 4)
#define EDL7141_IDRIVE_PRE_CFG_I_PRE_EN_Msk    BIT(8)

/* TDRIVE_SRC_CFG (0x19) / TDRIVE_SINK_CFG (0x1A) */
#define EDL7141_TDRIVE_SRC_TDRIVE1_Msk  GENMASK(7, 0)
#define EDL7141_TDRIVE_SRC_TDRIVE2_Msk  GENMASK(15, 8)
#define EDL7141_TDRIVE_SINK_TDRIVE3_Msk GENMASK(7, 0)
#define EDL7141_TDRIVE_SINK_TDRIVE4_Msk GENMASK(15, 8)

/* DT_CFG (0x1B) */
#define EDL7141_DT_CFG_DT_RISE_Msk  GENMASK(7, 0)
#define EDL7141_DT_CFG_DT_FALL_Msk  GENMASK(15, 8)

/* CP_CFG (0x1C) */
#define EDL7141_CP_CFG_CP_CLK_CFG_Msk       GENMASK(1, 0)
#define EDL7141_CP_CFG_CP_CLK_SS_DIS_Msk    BIT(2)

/* CSAMP_CFG (0x1D) */
#define EDL7141_CSAMP_CFG_CS_GAIN_Msk           GENMASK(2, 0)
#define EDL7141_CSAMP_CFG_CS_GAIN_ANA_Msk       BIT(3)
#define EDL7141_CSAMP_CFG_CS_EN_Msk             GENMASK(6, 4)
#define EDL7141_CSAMP_CFG_CS_BLANK_Msk          GENMASK(10, 7)
#define EDL7141_CSAMP_CFG_CS_EN_DCCAL_Msk       BIT(11)
#define EDL7141_CSAMP_CFG_CS_OCP_DEGLITCH_Msk   GENMASK(13, 12)
#define EDL7141_CSAMP_CFG_CS_OCPFLT_CFG_Msk     GENMASK(15, 14)

/* CSAMP_CFG2 (0x1E) */
#define EDL7141_CSAMP_CFG2_CS_OCP_PTHR_Msk      GENMASK(3, 0)
#define EDL7141_CSAMP_CFG2_CS_OCP_NTHR_Msk      GENMASK(7, 4)
#define EDL7141_CSAMP_CFG2_CS_OCP_LATCH_Msk     BIT(8)
#define EDL7141_CSAMP_CFG2_CS_MODE_Msk          BIT(9)
#define EDL7141_CSAMP_CFG2_CS_AZ_CFG_Msk        GENMASK(15, 14)

/* OTP_PROG (0x1F) */
#define EDL7141_OTP_PROG_OTP_PROG_Pos   0
#define EDL7141_OTP_PROG_USER_ID_Pos    1
#define EDL7141_OTP_PROG_USER_ID_Msk    GENMASK(4, 1)

/* ---- SPI frame helpers ---- */
#define EDL7141_SPI_READ(addr)          ((addr) & 0x7FU)
#define EDL7141_SPI_WRITE(addr)         (0x80U | (addr))

#endif /* ZEPHYR_INCLUDE_DRIVERS_GATE_DRIVER_6EDL7141_REGS_H_ */
