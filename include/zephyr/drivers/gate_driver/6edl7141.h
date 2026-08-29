/*
 * Copyright (c) 2026 YI JIN <jinyi_2001@foxmail.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Infineon MOTIX 6EDL7141 three-phase gate driver — Zephyr driver API.
 */

#ifndef ZEPHYR_INCLUDE_DRIVERS_GATE_DRIVER_6EDL7141_H_
#define ZEPHYR_INCLUDE_DRIVERS_GATE_DRIVER_6EDL7141_H_

#include <stdbool.h>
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

/** Physical current-sense amplifier gains supported by 6EDL7141. */
enum edl7141_cs_gain_vv {
	EDL7141_CS_GAIN_VV_4 = 4,
	EDL7141_CS_GAIN_VV_8 = 8,
	EDL7141_CS_GAIN_VV_12 = 12,
	EDL7141_CS_GAIN_VV_16 = 16,
	EDL7141_CS_GAIN_VV_20 = 20,
	EDL7141_CS_GAIN_VV_24 = 24,
	EDL7141_CS_GAIN_VV_32 = 32,
	EDL7141_CS_GAIN_VV_64 = 64,
};

/** Dead-time values for the 6EDL7141 PWM unit, in nanoseconds. */
struct edl7141_deadtime_cfg {
	uint32_t rise_ns;
	uint32_t fall_ns;
};

/** Gate-drive source/sink and pre-charge settings in physical units. */
struct edl7141_gate_drive_cfg {
	uint16_t hs_source_ma;
	uint16_t hs_sink_ma;
	uint16_t ls_source_ma;
	uint16_t ls_sink_ma;
	bool precharge_enabled;
	uint16_t precharge_source_ma;
	uint16_t precharge_sink_ma;
	uint32_t tdrive1_ns;
	uint32_t tdrive2_ns;
	uint32_t tdrive3_ns;
	uint32_t tdrive4_ns;
};

/** PWM commutation modes supported by the device. */
enum edl7141_pwm_mode {
	EDL7141_PWM_MODE_6_PWM = 0,
	EDL7141_PWM_MODE_3_PWM,
	EDL7141_PWM_MODE_1_PWM,
	EDL7141_PWM_MODE_1_PWM_HALL,
};

enum edl7141_freewheel_mode {
	EDL7141_FREEWHEEL_ACTIVE = 0,
	EDL7141_FREEWHEEL_DIODE,
};

enum edl7141_brake_mode {
	EDL7141_BRAKE_LOW_SIDE = 0,
	EDL7141_BRAKE_HIGH_SIDE,
	EDL7141_BRAKE_HIGH_Z,
	EDL7141_BRAKE_TOGGLE,
};

/** PWM output strategy. This does not start the MCU PWM peripheral. */
struct edl7141_pwm_cfg {
	enum edl7141_pwm_mode mode;
	enum edl7141_freewheel_mode freewheel;
	enum edl7141_brake_mode brake;
	bool alternate_recirculation;
};

/** Current-sense channel enable bits for CSAMP_CFG.CS_EN. */
#define EDL7141_CS_CHANNEL_A BIT(0)
#define EDL7141_CS_CHANNEL_B BIT(1)
#define EDL7141_CS_CHANNEL_C BIT(2)
#define EDL7141_CS_CHANNEL_MASK \
	(EDL7141_CS_CHANNEL_A | EDL7141_CS_CHANNEL_B | EDL7141_CS_CHANNEL_C)

enum edl7141_cs_mode {
	EDL7141_CS_MODE_SHUNT = 0,
	EDL7141_CS_MODE_RDSON,
};

enum edl7141_ocp_trigger {
	EDL7141_OCP_TRIGGER_COUNT_8 = 0,
	EDL7141_OCP_TRIGGER_COUNT_16,
	EDL7141_OCP_TRIGGER_ALL,
	EDL7141_OCP_TRIGGER_NONE,
};

enum edl7141_cs_autozero {
	EDL7141_CS_AUTOZERO_INTERNAL = 0,
	EDL7141_CS_AUTOZERO_DISABLED,
	EDL7141_CS_AUTOZERO_EXTERNAL,
	EDL7141_CS_AUTOZERO_EXTERNAL_CP_GATE,
};

enum edl7141_cs_timing_mode {
	EDL7141_CS_TIMING_LOW_SWITCH_HIGH = 0,
	EDL7141_CS_TIMING_HIGH_SWITCH_LOW,
	EDL7141_CS_TIMING_ALWAYS,
};

/** Current-sense amplifier and input-referred OCP configuration. */
struct edl7141_current_sense_cfg {
	enum edl7141_cs_gain_vv gain_vv;
	uint8_t enabled_channels;
	enum edl7141_cs_mode mode;
	uint32_t blanking_ns;
	uint16_t ocp_positive_mv;
	uint16_t ocp_negative_mv;
	uint32_t ocp_deglitch_us;
	enum edl7141_ocp_trigger trigger;
	bool ocp_latch;
	bool ocp_brake;
	bool pwm_truncation;
	bool negative_ocp;
	enum edl7141_cs_autozero autozero;
	enum edl7141_cs_timing_mode timing_mode;
	bool external_reference;
};

enum edl7141_watchdog_input {
	EDL7141_WATCHDOG_INPUT_EN_DRV = 0,
	EDL7141_WATCHDOG_INPUT_DVDD,
	EDL7141_WATCHDOG_INPUT_CHARGE_PUMP,
	EDL7141_WATCHDOG_INPUT_STATUS_READ,
};

/** General-purpose watchdog configuration. Timeout is in microseconds. */
struct edl7141_watchdog_cfg {
	bool general_enabled;
	enum edl7141_watchdog_input input;
	uint32_t timeout_us;
	bool fault_to_nfault;
	bool brake_on_fault;
	bool latch;
};

/** Structured status snapshot read from all status registers. */
struct edl7141_status {
	uint16_t fault_st;
	uint16_t temp_st;
	uint16_t supply_st;
	uint16_t funct_st;
	uint16_t otp_st;
	uint16_t adc_st;
	uint16_t cp_st;
	uint16_t device_id;
	bool en_drv;
	bool fault_latched;
};

/** Decoded FAULT_ST snapshot. Raw bits remain available for forward use. */
struct edl7141_fault_snapshot {
	uint16_t raw;
	uint8_t current_sense_ocp;
	bool charge_pump;
	bool dvdd_ocp;
	bool dvdd_uv;
	bool dvdd_ov;
	bool buck_ocp;
	bool over_temperature_shutdown;
	bool over_temperature_warning;
	bool locked_rotor;
	bool watchdog;
	bool otp;
	bool latched;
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
/* Set when nFAULT was asserted but FAULT_ST could not be resolved. */
#define EDL7141_CB_FAULT_UNRESOLVED     BIT(15)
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
 * @brief Validate that the SPI link to the device actually carries data.
 *
 * Reads DEVICE_ID and rejects anything other than the fixed reset value
 * (0x0006). A broken SDO line reads every register as 0x0000 while the SPI
 * transfer itself still completes successfully, so a transfer return code is
 * not on its own evidence that the device answered.
 *
 * Called by the driver during device initialisation, before any
 * read-modify-write, and again at the start of edl7141_probe().
 *
 * @param dev Device handle (obtained via DEVICE_DT_GET).
 * @return 0 on success, -ENODEV when DEVICE_ID does not match, or the
 *         transfer error. EN_DRV is left low on every failure.
 */
int edl7141_check_bus(const struct device *dev);


/**
 * @brief Write and verify the volatile 6EDL7141 configuration.
 *
 * A successful edl7141_probe() is required first. EN_DRV must be low; the
 * driver rejects configuration while the gate driver is enabled. Values are
 * checked against each register's writable bits before any SPI write. Every
 * configuration register write is followed by a read-back comparison of its
 * readable bits; reserved and write-only bits are excluded. OTP_PROG is
 * never part of this operation.
 *
 * @param dev Device handle (obtained via DEVICE_DT_GET).
 * @param cfg Desired volatile configuration register values.
 * @return 0 on success, negative errno on failure. EN_DRV is left low.
 */
int edl7141_configure(const struct device *dev,
			      const struct edl7141_cfg *cfg);

/**
 * @brief Read the current volatile configuration registers.
 *
 * This snapshots the fourteen writable configuration registers represented by
 * @ref edl7141_cfg, applies each register's readback mask, and updates the
 * driver's shadow cache. A successful probe is required first; EN_DRV must be
 * low and the call must run from thread context. The function performs no
 * writes and never enables the gate driver.
 *
 * The snapshot is suitable for dynamic configuration save/restore and for
 * inspecting the live device state before applying a DTS profile. Status
 * registers, FAULTS_CLR, and OTP_PROG are not part of the snapshot.
 *
 * @param dev Device handle (obtained via DEVICE_DT_GET).
 * @param cfg Output snapshot of the current volatile configuration.
 * @return 0 on success, negative errno on failure.
 */
int edl7141_read_config(const struct device *dev, struct edl7141_cfg *cfg);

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
 * @brief Set the current-sense amplifier gain through the digital register.
 *
 * Requires a successful edl7141_probe() and EN_DRV low. The operation
 * switches CS_GAIN_ANA to digital programming and updates only the gain
 * fields in CSAMP_CFG, preserving all other CSAMP_CFG bits. It does not
 * replace edl7141_configure() and does not enable the gate driver.
 *
 * The API is thread-context only and leaves EN_DRV low on every failure.
 * Switching from analog to digital gain programming is supported; selecting
 * analog gain programming is an OTP/power-cycle operation and is not exposed
 * by this API.
 *
 * @param dev Device handle (obtained via DEVICE_DT_GET).
 * @param gain_vv Desired current-sense gain in V/V.
 * @return 0 on success, negative errno on failure. EN_DRV is left low.
 */
int edl7141_set_current_sense_gain(const struct device *dev,
				   enum edl7141_cs_gain_vv gain_vv);

/**
 * @brief Apply the optional current-sense gain declared in device tree.
 *
 * The property is intentionally not applied during device initialization.
 * Call this after edl7141_probe() and before edl7141_enable(). If the
 * property is absent, the function returns 0 without touching SPI.
 *
 * @param dev Device handle (obtained via DEVICE_DT_GET).
 * @return 0 on success, negative errno on failure. EN_DRV is left low.
 */
int edl7141_apply_dt_current_sense_gain(const struct device *dev);

/**
 * @brief Set independent PWM dead-time values.
 *
 * Values must be exactly encodable by DT_CFG (120..12040 ns in 80 ns
 * steps). This is the gate-driver dead-time; the MCU timer still needs its
 * own complementary dead-time configuration. PWM must be stopped and EN_DRV
 * must be low. The operation is thread-context only.
 */
int edl7141_set_deadtime(const struct device *dev,
			 const struct edl7141_deadtime_cfg *cfg);

/**
 * @brief Configure gate-drive currents, pre-charge and TDRIVE timings.
 *
 * Currents and timings must exactly match one of the device's discrete
 * encodings. No rounding is performed. EN_DRV remains low.
 */
int edl7141_configure_gate_drive(
		const struct device *dev,
		const struct edl7141_gate_drive_cfg *cfg);

/**
 * @brief Configure PWM mode and gate-driver output strategy.
 *
 * This only configures 6EDL7141.PWM_CFG; it never starts an MCU PWM
 * peripheral and does not imply that the power stage is safe to run.
 */
int edl7141_configure_pwm(const struct device *dev,
			  const struct edl7141_pwm_cfg *cfg);

/**
 * @brief Configure current-sense channels and hardware OCP.
 *
 * OCP thresholds are input-referred amplifier millivolts, not phase current
 * values. The shunt/RDS(on) choice, channel mask and timing mode must be
 * consistent with the board and the product ADC sampling plan.
 */
int edl7141_configure_current_sense(
		const struct device *dev,
		const struct edl7141_current_sense_cfg *cfg);

/**
 * @brief Preset or clear the current-sense DC-calibration request.
 *
 * This changes only CSAMP_CFG.CS_EN_DCCAL and never asserts EN_DRV. The
 * operation is valid only after probe, from thread context, and while EN_DRV
 * is low. The caller must preset the bit before entering ACTIVE and clear it
 * after returning to STANDBY; the driver does not perform either state
 * transition. OTP is never touched.
 */
int edl7141_set_current_sense_dccal(const struct device *dev, bool enabled);

/**
 * @brief Configure the general-purpose watchdog.
 *
 * Timeout must be 100..102400 us in 100 us steps. With STATUS_READ input,
 * edl7141_update() performs the synchronous status read that services the
 * watchdog; the caller remains responsible for scheduling it periodically.
 * Buck and locked-rotor watchdog OTP/Hall configuration is not exposed.
 */
int edl7141_configure_watchdog(
		const struct device *dev,
		const struct edl7141_watchdog_cfg *cfg);

/**
 * @brief Apply a complete typed configuration declared in device tree.
 *
 * The required P0 groups (dead-time, gate-drive, PWM and current-sense) must
 * all be present. Watchdog properties are optional; when present they are
 * validated and applied as one typed group. The operation never enables
 * EN_DRV. It returns -ENODATA for an incomplete node so a partial DTS cannot
 * accidentally satisfy edl7141_enable().
 */
int edl7141_apply_dt_config(const struct device *dev);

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
 * A successful probe is required first; the call is thread-context only and
 * requires EN_DRV low. Configuration registers are read back and verified,
 * with the driver's shadow cache updated on success. Writes to
 * EDL7141_REG_OTP_PROG are always rejected with -EPERM.
 */
int edl7141_write_reg(const struct device *dev, uint8_t addr, uint16_t val);

/**
 * @brief Read FAULT_ST register.
 *
 * Does not clear any device latches. If an active fault is reported, the
 * driver forces EN_DRV low, latches its software fault state, and returns
 * -EIO after retaining the raw value.
 *
 * @param fault_st  Output: raw FAULT_ST value (0 = no fault).
 */
int edl7141_fault_get(const struct device *dev, uint16_t *fault_st);

/**
 * @brief Read and decode FAULT_ST, latching and disabling on an active fault.
 */
int edl7141_fault_snapshot_get(const struct device *dev,
			       struct edl7141_fault_snapshot *snapshot);

/**
 * @brief Query the software fault latch without SPI traffic.
 */
int edl7141_fault_latched_get(const struct device *dev, bool *latched);

/**
 * @brief Read the last nFAULT workqueue transport error without SPI traffic.
 *
 * Returns 0 when the most recent deferred nFAULT read completed. A negative
 * errno is retained when that read failed; the software fault latch remains
 * set until edl7141_fault_clear() verifies FAULT_ST is clear.
 */
int edl7141_fault_transport_error_get(const struct device *dev, int *error);

/**
 * @brief Read all device status registers into one coherent software snapshot.
 *
 * This is a synchronous thread-context operation and does not clear faults.
 * If FAULT_ST is non-zero, the driver first forces EN_DRV low and returns
 * -EIO while retaining the snapshot for diagnostics.
 */
int edl7141_status_get(const struct device *dev,
		       struct edl7141_status *status);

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
