/*
 * Copyright (c) 2026 YI JIN <jinyi_2001@foxmail.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Infineon MOTIX 6EDL7141 three-phase gate driver — Zephyr driver API.
 */

#ifndef ZEPHYR_INCLUDE_DRIVERS_GATE_DRIVER_6EDL7141_H_
#define ZEPHYR_INCLUDE_DRIVERS_GATE_DRIVER_6EDL7141_H_

#include <stdint.h>
#include <zephyr/device.h>
#include <zephyr/sys/util.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Configuration registers to write during edl7141_init().
 *
 * Caller fills in each field using the EDL7141_* constants from
 * 6edl7141_regs.h.  Status registers (0x00-0x07) and FAULTS_CLR / OTP_PROG
 * are not included here — the driver manages those itself.
 */
struct edl7141_cfg {
	uint16_t supply_cfg;
	uint16_t adc_cfg;
	uint16_t pwm_cfg;
	uint16_t sensor_cfg;
	uint16_t wd_cfg;
	uint16_t wd_cfg2;
	uint16_t idrive_cfg;
	uint16_t idrive_pre_cfg;
	uint16_t tdrive_src_cfg;
	uint16_t tdrive_sink_cfg;
	uint16_t dt_cfg;
	uint16_t cp_cfg;
	uint16_t csamp_cfg;
	uint16_t csamp_cfg2;
};

/** Fault flags passed to the on_fault callback (mirrors FAULT_ST bits). */
#define EDL7141_CB_FAULT_CS_OCP_Msk     GENMASK(2, 0)
#define EDL7141_CB_FAULT_CP             BIT(3)
#define EDL7141_CB_FAULT_DVDD_OCP       BIT(4)
#define EDL7141_CB_FAULT_DVDD_UV        BIT(5)
#define EDL7141_CB_FAULT_DVDD_OV        BIT(6)
#define EDL7141_CB_FAULT_BK_OCP         BIT(7)
#define EDL7141_CB_FAULT_OTS            BIT(8)
#define EDL7141_CB_FAULT_OTW            BIT(9)
#define EDL7141_CB_FAULT_RLOCK          BIT(10)
#define EDL7141_CB_FAULT_WD             BIT(11)
#define EDL7141_CB_FAULT_OTP            BIT(12)
/** Pseudo-fault: chip unexpected reset detected via OTP USER_ID magic. */
#define EDL7141_CB_FAULT_CHIP_RESET     BIT(15)

typedef void (*edl7141_fault_cb_t)(const struct device *dev,
				   uint16_t fault_flags,
				   void *user_data);

/**
 * @brief Initialize the 6EDL7141 and write configuration registers.
 *
 * Sequence:
 *   1. Assert EN_DRV low.
 *   2. Write all cfg registers (SUPPLY_CFG … CSAMP_CFG2).
 *   3. Clear faults (FAULTS_CLR).
 *   4. Write OTP_PROG USER_ID magic for reset-detection.
 *   5. De-assert EN_DRV high.
 *   6. Read FAULT_ST and return -EIO if any latching fault remains.
 *
 * @param dev   Device handle (obtained via DEVICE_DT_GET).
 * @param cfg   Desired configuration register values.
 * @return 0 on success, negative errno on failure.
 */
int edl7141_init(const struct device *dev, const struct edl7141_cfg *cfg);

/**
 * @brief Assert EN_DRV (enable gate drive outputs).
 */
int edl7141_enable(const struct device *dev);

/**
 * @brief De-assert EN_DRV (disable gate drive outputs).
 */
int edl7141_disable(const struct device *dev);

/**
 * @brief Read a single register directly from the device.
 */
int edl7141_read_reg(const struct device *dev, uint8_t addr, uint16_t *val);

/**
 * @brief Write a single register to the device.
 */
int edl7141_write_reg(const struct device *dev, uint8_t addr, uint16_t val);

/**
 * @brief Read FAULT_ST register.
 *
 * Does not clear any latches.
 *
 * @param fault_st  Output: raw FAULT_ST value (0 = no fault).
 */
int edl7141_fault_get(const struct device *dev, uint16_t *fault_st);

/**
 * @brief Clear fault latches (writes FAULTS_CLR = CLR_FLTS | CLR_LATCH).
 */
int edl7141_fault_clear(const struct device *dev);

/**
 * @brief Register a fault callback.
 *
 * Called from edl7141_update() when a fault is detected, or immediately
 * from the nFAULT GPIO ISR if the fault GPIO is configured.
 */
void edl7141_fault_cb_register(const struct device *dev,
				edl7141_fault_cb_t cb, void *user_data);

/**
 * @brief Periodic update — call every ~1 ms.
 *
 * - Reads FAULT_ST; invokes fault callback if non-zero.
 * - Round-robins through remaining status registers (0x01-0x07).
 * - Detects unexpected chip reset via OTP USER_ID magic.
 *
 * Safe to call from a k_timer callback or a low-priority thread.
 */
void edl7141_update(const struct device *dev);

/**
 * @brief Read the cached shadow copy of a register (no SPI traffic).
 *
 * Valid after edl7141_init() for config registers and after at least
 * one edl7141_update() cycle for each status register.
 */
uint16_t edl7141_shadow_read(const struct device *dev, uint8_t addr);

#ifdef __cplusplus
}
#endif

#endif /* ZEPHYR_INCLUDE_DRIVERS_GATE_DRIVER_6EDL7141_H_ */
