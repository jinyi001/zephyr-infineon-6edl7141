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
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Configuration registers to write during edl7141_configure().
 *
 * Caller fills in each field using the EDL7141_* constants from
 * 6edl7141_regs.h. Status registers (0x00-0x07), FAULTS_CLR, and OTP_PROG
 * are not included here. The driver never writes OTP_PROG.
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
typedef void (*edl7141_fault_cb_t)(const struct device *dev,
				   uint16_t fault_flags,
				   void *user_data);

/**
 * @brief Probe the 6EDL7141 without enabling the gate driver.
 *
 * Sequence:
 *   1. Keep EN_DRV low.
 *   2. Read and validate DEVICE_ID (0x0006).
 *   3. Read FAULT_ST and reject a reported device fault.
 *
 * No configuration register is written by this operation.
 *
 * @param dev Device handle (obtained via DEVICE_DT_GET).
 * @return 0 on success, negative errno on failure. EN_DRV is left low.
 */
int edl7141_probe(const struct device *dev);

/**
 * @brief Write and verify the volatile 6EDL7141 configuration.
 *
 * A successful edl7141_probe() is required first. EN_DRV must be low; the
 * driver rejects configuration while the gate driver is enabled. Every
 * configuration register write is followed by a read-back comparison.
 * OTP_PROG is never part of this operation.
 *
 * @param dev Device handle (obtained via DEVICE_DT_GET).
 * @param cfg Desired volatile configuration register values.
 * @return 0 on success, negative errno on failure. EN_DRV is left low.
 */
int edl7141_configure(const struct device *dev,
			      const struct edl7141_cfg *cfg);

/**
 * @brief Set the volatile synchronous buck switching frequency.
 *
 * The operation is allowed before edl7141_probe() so a board using the
 * 10-uH inductor can select 1 MHz before the initial FAULT_ST check. It
 * preserves all other SUPPLY_CFG bits, verifies the write by read-back, and
 * never writes OTP_PROG. EN_DRV must remain low.
 * If the device tree provides buck-frequency, the driver performs the same
 * operation during device initialization; this API remains available for
 * explicit test or runtime use while the device is disabled.
 *
 * @param dev Device handle (obtained via DEVICE_DT_GET).
 * @param frequency EDL7141_BK_FREQ_500K or EDL7141_BK_FREQ_1M.
 * @return 0 on success, negative errno on failure. EN_DRV is left low.
 */
int edl7141_buck_set_frequency(const struct device *dev, uint8_t frequency);

/**
 * @brief Explicitly assert EN_DRV (enable gate drive outputs).
 *
 * This operation does not start a PWM peripheral. A successful probe and
 * configure are required first. The call is synchronous and must be made
 * from thread context. It keeps EN_DRV high only after both charge-pump
 * supply UVLO status bits report ready and FAULT_ST is clear. The timeout
 * must be selected for the board's PVDD, PVCC, and charge-pump capacitors;
 * the datasheet quotes up to 250 us (PVDD >= 10 V) or 1 ms (PVDD < 10 V)
 * under its stated test conditions.
 *
 * On timeout, SPI error, or a reported fault, EN_DRV is driven low before
 * the error is returned.
 */
int edl7141_enable(const struct device *dev, k_timeout_t timeout);

/**
 * @brief De-assert EN_DRV (disable gate drive outputs).
 */
int edl7141_disable(const struct device *dev);

/**
 * @brief Read a single register directly from the device.
 */
int edl7141_read_reg(const struct device *dev, uint8_t addr, uint16_t *val);

/**
 * @brief Write a single volatile register to the device.
 *
 * Writes to EDL7141_REG_OTP_PROG are always rejected with -EPERM. Callers
 * must keep EN_DRV low before issuing raw configuration writes.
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
 * @brief Clear fault latches while EN_DRV is low.
 *
 * Writes FAULTS_CLR = CLR_FLTS | CLR_LATCH, verifies FAULT_ST is clear, and
 * releases the driver's software fault latch only after that verification.
 * The operation is rejected while enabled and never writes OTP_PROG.
 */
int edl7141_fault_clear(const struct device *dev);

/**
 * @brief Register a fault callback.
 *
 * Called from edl7141_update() in the caller's thread context when a fault is
 * detected, or from the system workqueue after the nFAULT GPIO interrupt if
 * the fault GPIO is configured. The callback is never called in the GPIO ISR
 * itself. The driver disables EN_DRV and latches the software fault before
 * calling it. This driver cannot guarantee CPU-independent inverter
 * shutdown; the device's own protection and the product's TMU/eTMR or
 * power-stage hardware path provide that guarantee.
 */
void edl7141_fault_cb_register(const struct device *dev,
				edl7141_fault_cb_t cb, void *user_data);

/**
 * @brief Periodic update — call every ~1 ms from thread context.
 *
 * - Reads FAULT_ST; invokes fault callback if non-zero.
 * - Round-robins through remaining status registers (0x01-0x07).
 * - Does not access OTP_PROG.
 *
 * This performs synchronous SPI and GPIO operations and is not ISR-safe.
 * In particular, it must not be called from a k_timer expiry callback.
 * Schedule a k_work item from a timer callback and call this function from
 * the workqueue thread instead. The function returns -EWOULDBLOCK without
 * touching the bus when called from ISR context.
 */
int edl7141_update(const struct device *dev);

/**
 * @brief Read the cached shadow copy of a register (no SPI traffic).
 *
 * Valid after edl7141_probe() for status registers, after
 * edl7141_configure() for config registers, and after at least
 * one edl7141_update() cycle for each status register.
 */
uint16_t edl7141_shadow_read(const struct device *dev, uint8_t addr);

#ifdef __cplusplus
}
#endif

#endif /* ZEPHYR_INCLUDE_DRIVERS_GATE_DRIVER_6EDL7141_H_ */
