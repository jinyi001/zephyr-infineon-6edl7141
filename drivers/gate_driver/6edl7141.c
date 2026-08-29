/*
 * Copyright (c) 2026 YI JIN <jinyi_2001@foxmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT infineon_6edl7141

#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/util.h>

#include <zephyr/drivers/gate_driver/6edl7141.h>
#include <zephyr/drivers/gate_driver/6edl7141_regs.h>

LOG_MODULE_REGISTER(6edl7141, CONFIG_6EDL7141_LOG_LEVEL);

/* ---------- private structs ---------- */

struct edl7141_dt_config {
	bool deadtime_valid;
	struct edl7141_deadtime_cfg deadtime;
	bool gate_drive_valid;
	struct edl7141_gate_drive_cfg gate_drive;
	bool pwm_valid;
	struct edl7141_pwm_cfg pwm;
	bool current_sense_valid;
	struct edl7141_current_sense_cfg current_sense;
	bool watchdog_valid;
	bool watchdog_complete;
	struct edl7141_watchdog_cfg watchdog;
	bool complete;
};

struct edl7141_drv_config {
	struct spi_dt_spec spi;
	struct gpio_dt_spec en_gpio;
	struct gpio_dt_spec fault_gpio; /* optional */
	bool cs_gain_valid;
	uint8_t cs_gain_vv;
	bool buck_frequency_valid;
	uint8_t buck_frequency;
	struct edl7141_dt_config dt;
};

struct edl7141_drv_data {
	uint16_t shadow[EDL7141_REG_TABLE_SIZE];
	edl7141_fault_cb_t fault_cb;
	void *fault_cb_data;
	struct gpio_callback fault_gpio_cb;
	struct k_work fault_work;    /* deferred from ISR → thread context */
	const struct device *self;
	uint8_t st_rr_idx;           /* round-robin index for status regs 1-7 */
	bool probed;
	bool configured;
	bool enabled;
	atomic_t fault_pending;
	atomic_t fault_latched;
	atomic_t fault_transport_error;
};

static uint16_t edl7141_reg_write_mask(uint8_t addr)
{
	switch (addr) {
	case EDL7141_REG_FAULTS_CLR:
		return EDL7141_FAULTS_CLR_WRITE_Msk;
	case EDL7141_REG_SUPPLY_CFG:
		return EDL7141_SUPPLY_CFG_WRITE_Msk;
	case EDL7141_REG_ADC_CFG:
		return EDL7141_ADC_CFG_WRITE_Msk;
	case EDL7141_REG_PWM_CFG:
		return EDL7141_PWM_CFG_WRITE_Msk;
	case EDL7141_REG_SENSOR_CFG:
		return EDL7141_SENSOR_CFG_WRITE_Msk;
	case EDL7141_REG_WD_CFG:
		return EDL7141_WD_CFG_WRITE_Msk;
	case EDL7141_REG_WD_CFG2:
		return EDL7141_WD_CFG2_WRITE_Msk;
	case EDL7141_REG_IDRIVE_CFG:
		return EDL7141_IDRIVE_CFG_WRITE_Msk;
	case EDL7141_REG_IDRIVE_PRE_CFG:
		return EDL7141_IDRIVE_PRE_CFG_WRITE_Msk;
	case EDL7141_REG_TDRIVE_SRC_CFG:
		return EDL7141_TDRIVE_SRC_CFG_WRITE_Msk;
	case EDL7141_REG_TDRIVE_SINK_CFG:
		return EDL7141_TDRIVE_SINK_CFG_WRITE_Msk;
	case EDL7141_REG_DT_CFG:
		return EDL7141_DT_CFG_WRITE_Msk;
	case EDL7141_REG_CP_CFG:
		return EDL7141_CP_CFG_WRITE_Msk;
	case EDL7141_REG_CSAMP_CFG:
		return EDL7141_CSAMP_CFG_WRITE_Msk;
	case EDL7141_REG_CSAMP_CFG2:
		return EDL7141_CSAMP_CFG2_WRITE_Msk;
	default:
		return 0U;
	}
}

static uint16_t edl7141_reg_readback_mask(uint8_t addr)
{
	switch (addr) {
	case EDL7141_REG_SUPPLY_CFG:
		return EDL7141_SUPPLY_CFG_READBACK_Msk;
	case EDL7141_REG_ADC_CFG:
		return EDL7141_ADC_CFG_READBACK_Msk;
	case EDL7141_REG_PWM_CFG:
		return EDL7141_PWM_CFG_READBACK_Msk;
	case EDL7141_REG_SENSOR_CFG:
		return EDL7141_SENSOR_CFG_READBACK_Msk;
	case EDL7141_REG_WD_CFG:
		return EDL7141_WD_CFG_READBACK_Msk;
	case EDL7141_REG_WD_CFG2:
		return EDL7141_WD_CFG2_READBACK_Msk;
	case EDL7141_REG_IDRIVE_CFG:
		return EDL7141_IDRIVE_CFG_READBACK_Msk;
	case EDL7141_REG_IDRIVE_PRE_CFG:
		return EDL7141_IDRIVE_PRE_CFG_READBACK_Msk;
	case EDL7141_REG_TDRIVE_SRC_CFG:
		return EDL7141_TDRIVE_SRC_CFG_READBACK_Msk;
	case EDL7141_REG_TDRIVE_SINK_CFG:
		return EDL7141_TDRIVE_SINK_CFG_READBACK_Msk;
	case EDL7141_REG_DT_CFG:
		return EDL7141_DT_CFG_READBACK_Msk;
	case EDL7141_REG_CP_CFG:
		return EDL7141_CP_CFG_READBACK_Msk;
	case EDL7141_REG_CSAMP_CFG:
		return EDL7141_CSAMP_CFG_READBACK_Msk;
	case EDL7141_REG_CSAMP_CFG2:
		return EDL7141_CSAMP_CFG2_READBACK_Msk;
	default:
		return 0U;
	}
}

static int edl7141_validate_reg_value(uint8_t addr, uint16_t value)
{
	uint16_t write_mask = edl7141_reg_write_mask(addr);

	if (write_mask == 0U || (value & (uint16_t)~write_mask) != 0U) {
		return -EINVAL;
	}

	switch (addr) {
	case EDL7141_REG_ADC_CFG:
		/* ADC_OD_INSEL=3 is reserved by the device. */
		if (FIELD_GET(EDL7141_ADC_CFG_ADC_OD_INSEL_Msk, value) == 3U) {
			return -EINVAL;
		}
		break;
	case EDL7141_REG_PWM_CFG:
		/* PWM_MODE=4-7 are reserved by the device. */
		if (FIELD_GET(EDL7141_PWM_CFG_PWM_MODE_Msk, value) >
		    EDL7141_PWM_MODE_1HALL) {
			return -EINVAL;
		}
		break;
	case EDL7141_REG_SENSOR_CFG:
		/* CS_TMODE=3 is reserved by the device. */
		if (FIELD_GET(EDL7141_SENSOR_CFG_CS_TMODE_Msk, value) == 3U) {
			return -EINVAL;
		}
		break;
	case EDL7141_REG_WD_CFG:
		/* WD_INSEL=1 and 5-7 are reserved by the device. */
		switch (FIELD_GET(EDL7141_WD_CFG_WD_INSEL_Msk, value)) {
		case EDL7141_WDIN_DRV:
		case EDL7141_WDIN_DVDD:
		case EDL7141_WDIN_CPUMP:
		case EDL7141_WDIN_RDREG:
			break;
		default:
			return -EINVAL;
		}
		break;
	case EDL7141_REG_WD_CFG2:
		/* WD_BK_DIS is OTP-only and must never be exposed by this driver. */
		if ((value & EDL7141_WD_CFG2_WD_BK_DIS_Msk) != 0U) {
			return -EPERM;
		}
		break;
	case EDL7141_REG_DT_CFG:
		if (FIELD_GET(EDL7141_DT_CFG_DT_RISE_Msk, value) >
			    EDL7141_DT_MAX_CODE ||
		    FIELD_GET(EDL7141_DT_CFG_DT_FALL_Msk, value) >
			    EDL7141_DT_MAX_CODE) {
			return -EINVAL;
		}
		break;
	default:
		break;
	}

	return 0;
}

static int edl7141_cs_gain_to_code(enum edl7141_cs_gain_vv gain_vv,
					   uint8_t *code)
{
	if (code == NULL) {
		return -EINVAL;
	}

	switch (gain_vv) {
	case EDL7141_CS_GAIN_VV_4:
		*code = EDL7141_CS_GAIN_4VV;
		break;
	case EDL7141_CS_GAIN_VV_8:
		*code = EDL7141_CS_GAIN_8VV;
		break;
	case EDL7141_CS_GAIN_VV_12:
		*code = EDL7141_CS_GAIN_12VV;
		break;
	case EDL7141_CS_GAIN_VV_16:
		*code = EDL7141_CS_GAIN_16VV;
		break;
	case EDL7141_CS_GAIN_VV_20:
		*code = EDL7141_CS_GAIN_20VV;
		break;
	case EDL7141_CS_GAIN_VV_24:
		*code = EDL7141_CS_GAIN_24VV;
		break;
	case EDL7141_CS_GAIN_VV_32:
		*code = EDL7141_CS_GAIN_32VV;
		break;
	case EDL7141_CS_GAIN_VV_64:
		*code = EDL7141_CS_GAIN_64VV;
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static int edl7141_lookup_u16(const uint16_t *values, size_t count,
			      uint16_t value, uint8_t *code)
{
	if (code == NULL) {
		return -EINVAL;
	}

	for (size_t i = 0; i < count; i++) {
		if (values[i] == value) {
			*code = (uint8_t)i;
			return 0;
		}
	}

	return -EINVAL;
}

static int edl7141_lookup_u32(const uint32_t *values, size_t count,
			      uint32_t value, uint8_t *code)
{
	if (code == NULL) {
		return -EINVAL;
	}

	for (size_t i = 0; i < count; i++) {
		if (values[i] == value) {
			*code = (uint8_t)i;
			return 0;
		}
	}

	return -EINVAL;
}

static int edl7141_encode_deadtime(uint32_t ns, uint8_t *code)
{
	if (code == NULL || ns < EDL7141_DT_MIN_NS ||
	    ns > (EDL7141_DT_MIN_NS +
		   EDL7141_DT_MAX_CODE * EDL7141_DT_STEP_NS) ||
	    ((ns - EDL7141_DT_MIN_NS) % EDL7141_DT_STEP_NS) != 0U) {
		return -EINVAL;
	}

	*code = (uint8_t)((ns - EDL7141_DT_MIN_NS) / EDL7141_DT_STEP_NS);
	return 0;
}

static int edl7141_encode_tdrive13(uint32_t ns, uint8_t *code)
{
	if (code == NULL) {
		return -EINVAL;
	}

	if (ns == 0U) {
		*code = 0U;
		return 0;
	}

	if (ns < 50U || ns > 2590U || ((ns - 50U) % 10U) != 0U) {
		return -EINVAL;
	}

	*code = (uint8_t)((ns - 40U) / 10U);
	return 0;
}

static int edl7141_encode_tdrive24(uint32_t ns, uint8_t *code)
{
	if (code == NULL || ns > 2550U || (ns % 10U) != 0U) {
		return -EINVAL;
	}

	*code = (uint8_t)(ns / 10U);
	return 0;
}

static int edl7141_encode_gate_current(uint16_t ma, uint8_t *code)
{
	static const uint16_t currents_ma[] = {
		10U, 20U, 30U, 40U, 50U, 60U, 80U, 100U,
		125U, 150U, 175U, 200U, 250U, 300U, 400U, 500U,
	};

	return edl7141_lookup_u16(currents_ma, ARRAY_SIZE(currents_ma), ma, code);
}

static int edl7141_encode_blanking(uint32_t ns, uint8_t *code)
{
	static const uint32_t blanking_ns[] = {
		0U, 50U, 100U, 200U, 300U, 400U, 500U, 600U,
		700U, 800U, 900U, 1000U, 2000U, 4000U, 6000U, 8000U,
	};

	return edl7141_lookup_u32(blanking_ns, ARRAY_SIZE(blanking_ns), ns, code);
}

static int edl7141_encode_ocp_threshold(uint16_t mv, uint8_t *code)
{
	static const uint16_t threshold_mv[] = {
		300U, 250U, 225U, 200U, 175U, 150U, 125U, 100U,
		90U, 80U, 70U, 60U, 50U, 40U, 30U, 20U,
	};

	return edl7141_lookup_u16(threshold_mv, ARRAY_SIZE(threshold_mv), mv,
					code);
}

static int edl7141_encode_ocp_deglitch(uint32_t us, uint8_t *code)
{
	static const uint32_t deglitch_us[] = { 0U, 2U, 4U, 8U };

	return edl7141_lookup_u32(deglitch_us, ARRAY_SIZE(deglitch_us), us, code);
}

static int edl7141_validate_deadtime_cfg(
		const struct edl7141_deadtime_cfg *cfg)
{
	uint8_t code;

	if (cfg == NULL) {
		return -EINVAL;
	}

	if (edl7141_encode_deadtime(cfg->rise_ns, &code) < 0 ||
	    edl7141_encode_deadtime(cfg->fall_ns, &code) < 0) {
		return -EINVAL;
	}

	return 0;
}

static int edl7141_validate_gate_drive_cfg(
		const struct edl7141_gate_drive_cfg *cfg)
{
	uint8_t code;

	if (cfg == NULL || edl7141_encode_gate_current(cfg->hs_source_ma, &code) < 0 ||
	    edl7141_encode_gate_current(cfg->hs_sink_ma, &code) < 0 ||
	    edl7141_encode_gate_current(cfg->ls_source_ma, &code) < 0 ||
	    edl7141_encode_gate_current(cfg->ls_sink_ma, &code) < 0 ||
	    edl7141_encode_gate_current(cfg->precharge_source_ma, &code) < 0 ||
	    edl7141_encode_gate_current(cfg->precharge_sink_ma, &code) < 0 ||
	    edl7141_encode_tdrive13(cfg->tdrive1_ns, &code) < 0 ||
	    edl7141_encode_tdrive24(cfg->tdrive2_ns, &code) < 0 ||
	    edl7141_encode_tdrive13(cfg->tdrive3_ns, &code) < 0 ||
	    edl7141_encode_tdrive24(cfg->tdrive4_ns, &code) < 0) {
		return -EINVAL;
	}

	return 0;
}

static int edl7141_validate_pwm_cfg(const struct edl7141_pwm_cfg *cfg)
{
	if (cfg == NULL || cfg->mode > EDL7141_PWM_MODE_1_PWM_HALL ||
	    cfg->freewheel > EDL7141_FREEWHEEL_DIODE ||
	    cfg->brake > EDL7141_BRAKE_TOGGLE) {
		return -EINVAL;
	}

	if (cfg->alternate_recirculation &&
	    cfg->mode != EDL7141_PWM_MODE_1_PWM_HALL) {
		return -EINVAL;
	}

	return 0;
}

static int edl7141_validate_current_sense_cfg(
		const struct edl7141_current_sense_cfg *cfg)
{
	uint8_t code;

	if (cfg == NULL || edl7141_cs_gain_to_code(cfg->gain_vv, &code) < 0 ||
	    cfg->enabled_channels == 0U ||
	    (cfg->enabled_channels & (uint8_t)~EDL7141_CS_CHANNEL_MASK) != 0U ||
	    cfg->mode > EDL7141_CS_MODE_RDSON ||
	    edl7141_encode_blanking(cfg->blanking_ns, &code) < 0 ||
	    edl7141_encode_ocp_threshold(cfg->ocp_positive_mv, &code) < 0 ||
	    edl7141_encode_ocp_threshold(cfg->ocp_negative_mv, &code) < 0 ||
	    edl7141_encode_ocp_deglitch(cfg->ocp_deglitch_us, &code) < 0 ||
	    cfg->trigger > EDL7141_OCP_TRIGGER_NONE ||
	    cfg->autozero > EDL7141_CS_AUTOZERO_EXTERNAL_CP_GATE ||
	    cfg->timing_mode > EDL7141_CS_TIMING_ALWAYS) {
		return -EINVAL;
	}

	/* The device forces this timing for RDS(on) sensing. */
	if (cfg->mode == EDL7141_CS_MODE_RDSON &&
	    cfg->timing_mode != EDL7141_CS_TIMING_LOW_SWITCH_HIGH) {
		return -EINVAL;
	}

	/* Brake on OCP is defined by the device as a latched fault. */
	if (cfg->ocp_brake && !cfg->ocp_latch) {
		return -EINVAL;
	}

	/* A no-fault-trigger policy cannot also request fault-only actions. */
	if (cfg->trigger == EDL7141_OCP_TRIGGER_NONE &&
	    (cfg->ocp_latch || cfg->ocp_brake)) {
		return -EINVAL;
	}

	return 0;
}

static int edl7141_validate_watchdog_cfg(
		const struct edl7141_watchdog_cfg *cfg)
{
	if (cfg == NULL || cfg->input > EDL7141_WATCHDOG_INPUT_STATUS_READ ||
	    cfg->timeout_us < 100U || cfg->timeout_us > 102400U ||
	    (cfg->timeout_us % 100U) != 0U ||
	    (cfg->brake_on_fault && !cfg->latch)) {
		return -EINVAL;
	}

	return 0;
}

static uint8_t edl7141_watchdog_input_code(enum edl7141_watchdog_input input)
{
	switch (input) {
	case EDL7141_WATCHDOG_INPUT_EN_DRV:
		return EDL7141_WDIN_DRV;
	case EDL7141_WATCHDOG_INPUT_DVDD:
		return EDL7141_WDIN_DVDD;
	case EDL7141_WATCHDOG_INPUT_CHARGE_PUMP:
		return EDL7141_WDIN_CPUMP;
	case EDL7141_WATCHDOG_INPUT_STATUS_READ:
		return EDL7141_WDIN_RDREG;
	default:
		return 0U;
	}
}

/* ---------- SPI helpers ---------- */

static int edl7141_spi_read(const struct device *dev, uint8_t addr, uint16_t *val)
{
	const struct edl7141_drv_config *cfg = dev->config;
	uint8_t tx[3] = { EDL7141_SPI_READ(addr), 0xFF, 0xFF };
	uint8_t rx[3] = { 0 };
	const struct spi_buf tx_buf = { .buf = tx, .len = sizeof(tx) };
	const struct spi_buf rx_buf = { .buf = rx, .len = sizeof(rx) };
	const struct spi_buf_set tx_set = { .buffers = &tx_buf, .count = 1 };
	const struct spi_buf_set rx_set = { .buffers = &rx_buf, .count = 1 };
	int ret;

	if (val == NULL || addr >= EDL7141_REG_TABLE_SIZE) {
		return -EINVAL;
	}

	ret = spi_transceive_dt(&cfg->spi, &tx_set, &rx_set);
	if (ret == 0) {
		*val = ((uint16_t)rx[1] << 8) | rx[2];
	}
	return ret;
}

static int edl7141_spi_write(const struct device *dev, uint8_t addr, uint16_t val)
{
	const struct edl7141_drv_config *cfg = dev->config;
	uint8_t tx[3];
	struct spi_buf tx_buf;
	struct spi_buf_set tx_set;
	int ret;

	if (addr == EDL7141_REG_OTP_PROG) {
		return -EPERM;
	}

	ret = edl7141_validate_reg_value(addr, val);
	if (ret < 0) {
		return ret;
	}

	tx[0] = EDL7141_SPI_WRITE(addr);
	tx[1] = val >> 8;
	tx[2] = val & 0xFFU;
	tx_buf.buf = tx;
	tx_buf.len = sizeof(tx);
	tx_set.buffers = &tx_buf;
	tx_set.count = 1;

	return spi_write_dt(&cfg->spi, &tx_set);
}

static int edl7141_set_enabled(const struct device *dev, bool enabled)
{
	const struct edl7141_drv_config *cfg = dev->config;
	struct edl7141_drv_data *data = dev->data;
	int ret;

	ret = gpio_pin_set_dt(&cfg->en_gpio, enabled ? 1 : 0);
	if (ret == 0) {
		data->enabled = enabled;
	}

	return ret;
}

/* Preserve the original error while making a best-effort safe transition. */
static int edl7141_fail_safe(const struct device *dev, int error)
{
	struct edl7141_drv_data *data = dev->data;
	int disable_ret;

	atomic_set(&data->fault_latched, 1);
	disable_ret = edl7141_set_enabled(dev, false);
	if (disable_ret < 0) {
		LOG_ERR("failed to force EN_DRV low: %d", disable_ret);
	}

	return error;
}

static int edl7141_require_disabled(const struct device *dev)
{
	const struct edl7141_drv_data *data = dev->data;
	int ret;

	if (data->enabled) {
		return edl7141_fail_safe(dev, -EBUSY);
	}

	ret = edl7141_set_enabled(dev, false);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	return 0;
}

static int edl7141_require_config_context(const struct device *dev)
{
	struct edl7141_drv_data *data = dev->data;
	int ret;

	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	if (!data->probed) {
		return edl7141_fail_safe(dev, -EACCES);
	}

	ret = edl7141_require_disabled(dev);
	if (ret < 0) {
		return ret;
	}

	return 0;
}

/* Read-modify-write one field group and verify only the requested bits. */
static int edl7141_update_reg_fields(const struct device *dev, uint8_t addr,
				     uint16_t mask, uint16_t fields)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t current;
	uint16_t readback;
	int ret;

	ret = edl7141_require_config_context(dev);
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_spi_read(dev, addr, &current);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	current = (current & (uint16_t)~mask) | (fields & mask);
	ret = edl7141_spi_write(dev, addr, current);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	ret = edl7141_spi_read(dev, addr, &readback);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	if ((readback & mask) != (current & mask)) {
		LOG_ERR("read-back reg 0x%02x mismatch: requested 0x%04x, read 0x%04x, mask 0x%04x",
			addr, current, readback, mask);
		return edl7141_fail_safe(dev, -EIO);
	}

	data->shadow[addr] = readback;
	return 0;
}

/* ---------- public API ---------- */

int edl7141_read_reg(const struct device *dev, uint8_t addr, uint16_t *val)
{
	int ret;

	if (val == NULL) {
		return -EINVAL;
	}

	ret = edl7141_spi_read(dev, addr, val);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	return 0;
}

int edl7141_write_reg(const struct device *dev, uint8_t addr, uint16_t val)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t readback_mask;
	uint16_t readback;
	int ret;

	if (addr == EDL7141_REG_OTP_PROG) {
		return data->enabled ? edl7141_fail_safe(dev, -EPERM) : -EPERM;
	}

	ret = edl7141_require_config_context(dev);
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_spi_write(dev, addr, val);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	readback_mask = edl7141_reg_readback_mask(addr);
	if (readback_mask == 0U) {
		return 0;
	}

	ret = edl7141_spi_read(dev, addr, &readback);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	if ((readback & readback_mask) != (val & readback_mask)) {
		LOG_ERR("raw write read-back mismatch: reg 0x%02x wrote 0x%04x, read 0x%04x",
			addr, val, readback);
		return edl7141_fail_safe(dev, -EIO);
	}

	data->shadow[addr] = readback;

	return 0;
}

int edl7141_buck_set_frequency(const struct device *dev, uint8_t frequency)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t supply_cfg;
	uint16_t readback;
	uint16_t requested_bit;
	int ret;

	if (frequency > EDL7141_BK_FREQ_1M) {
		return -EINVAL;
	}

	ret = edl7141_require_disabled(dev);
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_spi_read(dev, EDL7141_REG_SUPPLY_CFG, &supply_cfg);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	requested_bit = ((uint16_t)frequency << EDL7141_SUPPLY_CFG_BK_FREQ_Pos) &
			EDL7141_SUPPLY_CFG_BK_FREQ_Msk;
	supply_cfg = (supply_cfg & ~EDL7141_SUPPLY_CFG_BK_FREQ_Msk) |
			requested_bit;

	ret = edl7141_spi_write(dev, EDL7141_REG_SUPPLY_CFG, supply_cfg);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	ret = edl7141_spi_read(dev, EDL7141_REG_SUPPLY_CFG, &readback);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	/* Verify every bit, not only BK_FREQ. This is a read-modify-write, so a
	 * link that returns wrong data makes the driver write wrong data back
	 * into the writable neighbours (PVCC_SETPT, CS_REF_CFG, DVDD_OCP_CFG,
	 * CP_PRE_CHARGE_EN). A BK_FREQ-only check cannot see that.
	 */
	if ((readback & EDL7141_SUPPLY_CFG_READBACK_Msk) !=
	    (supply_cfg & EDL7141_SUPPLY_CFG_READBACK_Msk)) {
		LOG_ERR("SUPPLY_CFG read-back mismatch: requested buck frequency %u, "
			"wrote 0x%04x, read 0x%04x", frequency, supply_cfg, readback);
		return edl7141_fail_safe(dev, -EIO);
	}

	data->shadow[EDL7141_REG_SUPPLY_CFG] = readback;
	return 0;
}

int edl7141_set_current_sense_gain(const struct device *dev,
					   enum edl7141_cs_gain_vv gain_vv)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t csamp_cfg;
	uint16_t readback;
	uint16_t requested_fields;
	uint8_t gain_code;
	const uint16_t gain_mask = EDL7141_CSAMP_CFG_CS_GAIN_Msk |
					   EDL7141_CSAMP_CFG_CS_GAIN_ANA_Msk;
	int ret;

	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	ret = edl7141_cs_gain_to_code(gain_vv, &gain_code);
	if (ret < 0) {
		return ret;
	}

	if (!data->probed) {
		return edl7141_fail_safe(dev, -EACCES);
	}

	ret = edl7141_require_disabled(dev);
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_spi_read(dev, EDL7141_REG_CSAMP_CFG, &csamp_cfg);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	/* Select digital programming so the requested CS_GAIN code is effective. */
	requested_fields = FIELD_PREP(EDL7141_CSAMP_CFG_CS_GAIN_Msk, gain_code) |
			   FIELD_PREP(EDL7141_CSAMP_CFG_CS_GAIN_ANA_Msk,
				      EDL7141_CS_GAIN_PROG_DIG);
	csamp_cfg = (csamp_cfg & ~gain_mask) | requested_fields;

	ret = edl7141_spi_write(dev, EDL7141_REG_CSAMP_CFG, csamp_cfg);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	ret = edl7141_spi_read(dev, EDL7141_REG_CSAMP_CFG, &readback);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	if ((readback & gain_mask) != requested_fields) {
		LOG_ERR("current-sense gain read-back mismatch: requested 0x%04x, "
			"CSAMP_CFG=0x%04x", requested_fields, readback);
		return edl7141_fail_safe(dev, -EIO);
	}

	data->shadow[EDL7141_REG_CSAMP_CFG] = readback;
	return 0;
}

int edl7141_apply_dt_current_sense_gain(const struct device *dev)
{
	const struct edl7141_drv_config *cfg = dev->config;

	if (!cfg->cs_gain_valid) {
		return 0;
	}

	return edl7141_set_current_sense_gain(
		dev, (enum edl7141_cs_gain_vv)cfg->cs_gain_vv);
}

int edl7141_set_deadtime(const struct device *dev,
			const struct edl7141_deadtime_cfg *cfg)
{
	uint8_t rise_code = 0U;
	uint8_t fall_code = 0U;
	int ret;

	ret = edl7141_validate_deadtime_cfg(cfg);
	if (ret < 0) {
		return ret;
	}

	(void)edl7141_encode_deadtime(cfg->rise_ns, &rise_code);
	(void)edl7141_encode_deadtime(cfg->fall_ns, &fall_code);

	return edl7141_update_reg_fields(
		dev, EDL7141_REG_DT_CFG, EDL7141_DT_CFG_WRITE_Msk,
		FIELD_PREP(EDL7141_DT_CFG_DT_RISE_Msk, rise_code) |
		FIELD_PREP(EDL7141_DT_CFG_DT_FALL_Msk, fall_code));
}

int edl7141_configure_gate_drive(
		const struct device *dev, const struct edl7141_gate_drive_cfg *cfg)
{
	uint8_t hs_source_code = 0U;
	uint8_t hs_sink_code = 0U;
	uint8_t ls_source_code = 0U;
	uint8_t ls_sink_code = 0U;
	uint8_t precharge_source_code = 0U;
	uint8_t precharge_sink_code = 0U;
	uint8_t tdrive1_code = 0U;
	uint8_t tdrive2_code = 0U;
	uint8_t tdrive3_code = 0U;
	uint8_t tdrive4_code = 0U;
	int ret;

	ret = edl7141_validate_gate_drive_cfg(cfg);
	if (ret < 0) {
		return ret;
	}

	(void)edl7141_encode_gate_current(cfg->hs_source_ma, &hs_source_code);
	(void)edl7141_encode_gate_current(cfg->hs_sink_ma, &hs_sink_code);
	(void)edl7141_encode_gate_current(cfg->ls_source_ma, &ls_source_code);
	(void)edl7141_encode_gate_current(cfg->ls_sink_ma, &ls_sink_code);
	(void)edl7141_encode_gate_current(cfg->precharge_source_ma,
					 &precharge_source_code);
	(void)edl7141_encode_gate_current(cfg->precharge_sink_ma,
					 &precharge_sink_code);
	(void)edl7141_encode_tdrive13(cfg->tdrive1_ns, &tdrive1_code);
	(void)edl7141_encode_tdrive24(cfg->tdrive2_ns, &tdrive2_code);
	(void)edl7141_encode_tdrive13(cfg->tdrive3_ns, &tdrive3_code);
	(void)edl7141_encode_tdrive24(cfg->tdrive4_ns, &tdrive4_code);

	ret = edl7141_update_reg_fields(
		dev, EDL7141_REG_IDRIVE_CFG, EDL7141_IDRIVE_CFG_WRITE_Msk,
		FIELD_PREP(EDL7141_IDRIVE_CFG_IHS_SRC_Msk, hs_source_code) |
		FIELD_PREP(EDL7141_IDRIVE_CFG_IHS_SINK_Msk, hs_sink_code) |
		FIELD_PREP(EDL7141_IDRIVE_CFG_ILS_SRC_Msk, ls_source_code) |
		FIELD_PREP(EDL7141_IDRIVE_CFG_ILS_SINK_Msk, ls_sink_code));
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_update_reg_fields(
		dev, EDL7141_REG_IDRIVE_PRE_CFG,
		EDL7141_IDRIVE_PRE_CFG_WRITE_Msk,
		FIELD_PREP(EDL7141_IDRIVE_PRE_CFG_I_PRE_SRC_Msk,
			   precharge_source_code) |
		FIELD_PREP(EDL7141_IDRIVE_PRE_CFG_I_PRE_SINK_Msk,
			   precharge_sink_code) |
		(cfg->precharge_enabled ? EDL7141_IDRIVE_PRE_CFG_I_PRE_EN_Msk : 0U));
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_update_reg_fields(
		dev, EDL7141_REG_TDRIVE_SRC_CFG,
		EDL7141_TDRIVE_SRC_CFG_WRITE_Msk,
		FIELD_PREP(EDL7141_TDRIVE_SRC_TDRIVE1_Msk, tdrive1_code) |
		FIELD_PREP(EDL7141_TDRIVE_SRC_TDRIVE2_Msk, tdrive2_code));
	if (ret < 0) {
		return ret;
	}

	return edl7141_update_reg_fields(
		dev, EDL7141_REG_TDRIVE_SINK_CFG,
		EDL7141_TDRIVE_SINK_CFG_WRITE_Msk,
		FIELD_PREP(EDL7141_TDRIVE_SINK_TDRIVE3_Msk, tdrive3_code) |
		FIELD_PREP(EDL7141_TDRIVE_SINK_TDRIVE4_Msk, tdrive4_code));
}

int edl7141_configure_pwm(const struct device *dev,
			  const struct edl7141_pwm_cfg *cfg)
{
	uint16_t fields;
	int ret;

	ret = edl7141_validate_pwm_cfg(cfg);
	if (ret < 0) {
		return ret;
	}

	fields = FIELD_PREP(EDL7141_PWM_CFG_PWM_MODE_Msk, cfg->mode) |
		FIELD_PREP(EDL7141_PWM_CFG_FREEW_CFG_Msk, cfg->freewheel) |
		FIELD_PREP(EDL7141_PWM_CFG_BRAKE_CFG_Msk, cfg->brake) |
		(cfg->alternate_recirculation ? EDL7141_PWM_CFG_RECIRC_Msk : 0U);

	return edl7141_update_reg_fields(dev, EDL7141_REG_PWM_CFG,
					EDL7141_PWM_CFG_WRITE_Msk, fields);
}

int edl7141_configure_current_sense(
		const struct device *dev,
		const struct edl7141_current_sense_cfg *cfg)
{
	uint8_t gain_code = 0U;
	uint8_t blanking_code = 0U;
	uint8_t positive_code = 0U;
	uint8_t negative_code = 0U;
	uint8_t deglitch_code = 0U;
	uint16_t csamp_fields;
	uint16_t csamp2_fields;
	int ret;

	ret = edl7141_validate_current_sense_cfg(cfg);
	if (ret < 0) {
		return ret;
	}

	(void)edl7141_cs_gain_to_code(cfg->gain_vv, &gain_code);
	(void)edl7141_encode_blanking(cfg->blanking_ns, &blanking_code);
	(void)edl7141_encode_ocp_threshold(cfg->ocp_positive_mv, &positive_code);
	(void)edl7141_encode_ocp_threshold(cfg->ocp_negative_mv, &negative_code);
	(void)edl7141_encode_ocp_deglitch(cfg->ocp_deglitch_us, &deglitch_code);

	csamp_fields = FIELD_PREP(EDL7141_CSAMP_CFG_CS_GAIN_Msk, gain_code) |
		FIELD_PREP(EDL7141_CSAMP_CFG_CS_GAIN_ANA_Msk,
			   EDL7141_CS_GAIN_PROG_DIG) |
		FIELD_PREP(EDL7141_CSAMP_CFG_CS_EN_Msk, cfg->enabled_channels) |
		FIELD_PREP(EDL7141_CSAMP_CFG_CS_BLANK_Msk, blanking_code) |
		FIELD_PREP(EDL7141_CSAMP_CFG_CS_OCP_DEGLITCH_Msk, deglitch_code) |
		FIELD_PREP(EDL7141_CSAMP_CFG_CS_OCPFLT_CFG_Msk, cfg->trigger);

	csamp2_fields = FIELD_PREP(EDL7141_CSAMP_CFG2_CS_OCP_PTHR_Msk,
					positive_code) |
		FIELD_PREP(EDL7141_CSAMP_CFG2_CS_OCP_NTHR_Msk, negative_code) |
		(cfg->ocp_latch ? EDL7141_CSAMP_CFG2_CS_OCP_LATCH_Msk : 0U) |
		FIELD_PREP(EDL7141_CSAMP_CFG2_CS_MODE_Msk, cfg->mode) |
		(cfg->ocp_brake ? EDL7141_CSAMP_CFG2_CS_OCP_BRAKE_Msk : 0U) |
		(cfg->pwm_truncation ? 0U : EDL7141_CSAMP_CFG2_CS_TRUNC_DIS_Msk) |
		(cfg->external_reference ? EDL7141_CSAMP_CFG2_VREF_INSEL_Msk : 0U) |
		(cfg->negative_ocp ? 0U : EDL7141_CSAMP_CFG2_CS_NEG_OCP_DIS_Msk) |
		FIELD_PREP(EDL7141_CSAMP_CFG2_CS_AZ_CFG_Msk, cfg->autozero);

	ret = edl7141_update_reg_fields(dev, EDL7141_REG_CSAMP_CFG,
					EDL7141_CSAMP_CFG_WRITE_Msk, csamp_fields);
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_update_reg_fields(dev, EDL7141_REG_CSAMP_CFG2,
					EDL7141_CSAMP_CFG2_WRITE_Msk, csamp2_fields);
	if (ret < 0) {
		return ret;
	}

	return edl7141_update_reg_fields(
		dev, EDL7141_REG_SENSOR_CFG, EDL7141_SENSOR_CFG_CS_TMODE_Msk,
		FIELD_PREP(EDL7141_SENSOR_CFG_CS_TMODE_Msk, cfg->timing_mode));
}

int edl7141_set_current_sense_dccal(const struct device *dev, bool enabled)
{
	return edl7141_update_reg_fields(
		dev, EDL7141_REG_CSAMP_CFG,
		EDL7141_CSAMP_CFG_CS_EN_DCCAL_Msk,
		enabled ? EDL7141_CSAMP_CFG_CS_EN_DCCAL_Msk : 0U);
}

int edl7141_configure_watchdog(
		const struct device *dev, const struct edl7141_watchdog_cfg *cfg)
{
	uint16_t wd_cfg;
	uint16_t wd_cfg2;
	uint16_t wd_cfg2_mask = EDL7141_WD_CFG2_WD_BRAKE_Msk |
		EDL7141_WD_CFG2_WD_EN_LATCH_Msk;
	uint8_t input_code;
	int ret;

	ret = edl7141_validate_watchdog_cfg(cfg);
	if (ret < 0) {
		return ret;
	}
	input_code = edl7141_watchdog_input_code(cfg->input);

	wd_cfg = (cfg->general_enabled ? EDL7141_WD_CFG_WD_EN_Msk : 0U) |
		FIELD_PREP(EDL7141_WD_CFG_WD_INSEL_Msk, input_code) |
		(cfg->fault_to_nfault ? EDL7141_WD_CFG_WD_FLTCFG_Msk : 0U) |
		FIELD_PREP(EDL7141_WD_CFG_WD_TIMER_T_Msk,
			   (cfg->timeout_us / 100U) - 1U);
	wd_cfg2 = (cfg->brake_on_fault ? EDL7141_WD_CFG2_WD_BRAKE_Msk : 0U) |
		(cfg->latch ? EDL7141_WD_CFG2_WD_EN_LATCH_Msk : 0U);

	ret = edl7141_update_reg_fields(dev, EDL7141_REG_WD_CFG,
					EDL7141_WD_CFG_WRITE_Msk, wd_cfg);
	if (ret < 0) {
		return ret;
	}

	return edl7141_update_reg_fields(dev, EDL7141_REG_WD_CFG2,
					wd_cfg2_mask, wd_cfg2);
}

int edl7141_apply_dt_config(const struct device *dev)
{
	const struct edl7141_drv_config *cfg = dev->config;
	struct edl7141_drv_data *data = dev->data;
	int ret;

	if (!cfg->dt.complete ||
	    (cfg->dt.watchdog_valid && !cfg->dt.watchdog_complete)) {
		return -ENODATA;
	}

	/* Validate every group before the first SPI transfer. */
	ret = edl7141_validate_deadtime_cfg(&cfg->dt.deadtime);
	if (ret < 0) {
		LOG_ERR("invalid DTS dead-time configuration: %d", ret);
		return ret;
	}
	ret = edl7141_validate_gate_drive_cfg(&cfg->dt.gate_drive);
	if (ret < 0) {
		LOG_ERR("invalid DTS gate-drive configuration: %d", ret);
		return ret;
	}
	ret = edl7141_validate_pwm_cfg(&cfg->dt.pwm);
	if (ret < 0) {
		LOG_ERR("invalid DTS PWM configuration: mode=%d freewheel=%d brake=%d recirc=%d ret=%d",
			cfg->dt.pwm.mode, cfg->dt.pwm.freewheel, cfg->dt.pwm.brake,
			cfg->dt.pwm.alternate_recirculation, ret);
		return ret;
	}
	ret = edl7141_validate_current_sense_cfg(&cfg->dt.current_sense);
	if (ret < 0) {
		LOG_ERR("invalid DTS current-sense configuration: %d", ret);
		return ret;
	}
	if (cfg->dt.watchdog_valid) {
		ret = edl7141_validate_watchdog_cfg(&cfg->dt.watchdog);
		if (ret < 0) {
			LOG_ERR("invalid DTS watchdog configuration: %d", ret);
			return ret;
		}
	}

	data->configured = false;
	ret = edl7141_set_deadtime(dev, &cfg->dt.deadtime);
	if (ret < 0) {
		return ret;
	}
	ret = edl7141_configure_gate_drive(dev, &cfg->dt.gate_drive);
	if (ret < 0) {
		return ret;
	}
	ret = edl7141_configure_pwm(dev, &cfg->dt.pwm);
	if (ret < 0) {
		return ret;
	}
	ret = edl7141_configure_current_sense(dev, &cfg->dt.current_sense);
	if (ret < 0) {
		return ret;
	}
	if (cfg->dt.watchdog_valid) {
		ret = edl7141_configure_watchdog(dev, &cfg->dt.watchdog);
		if (ret < 0) {
			return ret;
		}
	}

	data->configured = true;
	return 0;
}

int edl7141_read_config(const struct device *dev, struct edl7141_cfg *cfg)
{
	struct edl7141_drv_data *data = dev->data;
	int ret;

	if (cfg == NULL) {
		return -EINVAL;
	}

	const struct {
		uint8_t addr;
		uint16_t *value;
		uint16_t readback_mask;
	} config_reads[] = {
		{ EDL7141_REG_SUPPLY_CFG, &cfg->supply_cfg,
		  EDL7141_SUPPLY_CFG_READBACK_Msk },
		{ EDL7141_REG_ADC_CFG, &cfg->adc_cfg,
		  EDL7141_ADC_CFG_READBACK_Msk },
		{ EDL7141_REG_PWM_CFG, &cfg->pwm_cfg,
		  EDL7141_PWM_CFG_READBACK_Msk },
		{ EDL7141_REG_SENSOR_CFG, &cfg->sensor_cfg,
		  EDL7141_SENSOR_CFG_READBACK_Msk },
		{ EDL7141_REG_WD_CFG, &cfg->wd_cfg,
		  EDL7141_WD_CFG_READBACK_Msk },
		{ EDL7141_REG_WD_CFG2, &cfg->wd_cfg2,
		  EDL7141_WD_CFG2_READBACK_Msk },
		{ EDL7141_REG_IDRIVE_CFG, &cfg->idrive_cfg,
		  EDL7141_IDRIVE_CFG_READBACK_Msk },
		{ EDL7141_REG_IDRIVE_PRE_CFG, &cfg->idrive_pre_cfg,
		  EDL7141_IDRIVE_PRE_CFG_READBACK_Msk },
		{ EDL7141_REG_TDRIVE_SRC_CFG, &cfg->tdrive_src_cfg,
		  EDL7141_TDRIVE_SRC_CFG_READBACK_Msk },
		{ EDL7141_REG_TDRIVE_SINK_CFG, &cfg->tdrive_sink_cfg,
		  EDL7141_TDRIVE_SINK_CFG_READBACK_Msk },
		{ EDL7141_REG_DT_CFG, &cfg->dt_cfg,
		  EDL7141_DT_CFG_READBACK_Msk },
		{ EDL7141_REG_CP_CFG, &cfg->cp_cfg,
		  EDL7141_CP_CFG_READBACK_Msk },
		{ EDL7141_REG_CSAMP_CFG, &cfg->csamp_cfg,
		  EDL7141_CSAMP_CFG_READBACK_Msk },
		{ EDL7141_REG_CSAMP_CFG2, &cfg->csamp_cfg2,
		  EDL7141_CSAMP_CFG2_READBACK_Msk },
	};

	ret = edl7141_require_config_context(dev);
	if (ret < 0) {
		return ret;
	}

	for (size_t i = 0; i < ARRAY_SIZE(config_reads); i++) {
		uint16_t readback;

		ret = edl7141_spi_read(dev, config_reads[i].addr, &readback);
		if (ret < 0) {
			return edl7141_fail_safe(dev, ret);
		}

		*config_reads[i].value = readback & config_reads[i].readback_mask;
		data->shadow[config_reads[i].addr] = readback;
	}

	return 0;
}

uint16_t edl7141_shadow_read(const struct device *dev, uint8_t addr)
{
	const struct edl7141_drv_data *data = dev->data;

	if (addr >= EDL7141_REG_TABLE_SIZE) {
		return 0;
	}
	return data->shadow[addr];
}

int edl7141_enable(const struct device *dev, k_timeout_t timeout)
{
	struct edl7141_drv_data *data = dev->data;
	k_ticks_t deadline;
	uint16_t supply_st;
	uint16_t fault_st;
	int ret;

	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	if (!data->probed || !data->configured) {
		return edl7141_fail_safe(dev, -EACCES);
	}
	if (atomic_get(&data->fault_latched) != 0) {
		return edl7141_fail_safe(dev, -EIO);
	}

	ret = edl7141_set_enabled(dev, true);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

	deadline = (timeout.ticks == K_TICKS_FOREVER) ? K_TICKS_FOREVER :
		k_uptime_ticks() + timeout.ticks;
	for (;;) {
		ret = edl7141_spi_read(dev, EDL7141_REG_SUPPLY_ST, &supply_st);
		if (ret < 0) {
			return edl7141_fail_safe(dev, ret);
		}
		data->shadow[EDL7141_REG_SUPPLY_ST] = supply_st;

		if ((supply_st & (EDL7141_SUPPLY_ST_VCCLS_READY |
				  EDL7141_SUPPLY_ST_VCCHS_READY)) ==
			(EDL7141_SUPPLY_ST_VCCLS_READY |
			 EDL7141_SUPPLY_ST_VCCHS_READY)) {
			break;
		}

		if (deadline != K_TICKS_FOREVER &&
		    k_uptime_ticks() >= deadline) {
			return edl7141_fail_safe(dev, -ETIMEDOUT);
		}
		k_sleep(K_USEC(50));
	}

	ret = edl7141_spi_read(dev, EDL7141_REG_FAULT_ST, &fault_st);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}
	data->shadow[EDL7141_REG_FAULT_ST] = fault_st;
	if (fault_st & EDL7141_FAULT_ST_ANY_Msk) {
		return edl7141_fail_safe(dev, -EIO);
	}

	data->enabled = true;
	return 0;
}

int edl7141_disable(const struct device *dev)
{
	struct edl7141_drv_data *data = dev->data;
	int ret = edl7141_set_enabled(dev, false);

	if (ret < 0) {
		atomic_set(&data->fault_latched, 1);
	}
	return ret;
}

int edl7141_fault_get(const struct device *dev, uint16_t *fault_st)
{
	struct edl7141_drv_data *data = dev->data;
	int ret;

	if (fault_st == NULL) {
		return -EINVAL;
	}
	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	ret = edl7141_spi_read(dev, EDL7141_REG_FAULT_ST, fault_st);
	if (ret == 0) {
		data->shadow[EDL7141_REG_FAULT_ST] = *fault_st;
	} else {
		return edl7141_fail_safe(dev, ret);
	}
	if ((*fault_st & EDL7141_FAULT_ST_ANY_Msk) != 0U) {
		return edl7141_fail_safe(dev, -EIO);
	}

	return ret;
}

int edl7141_fault_snapshot_get(const struct device *dev,
			       struct edl7141_fault_snapshot *snapshot)
{
	uint16_t fault_st = 0U;
	int ret;

	if (snapshot == NULL) {
		return -EINVAL;
	}
	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	ret = edl7141_fault_get(dev, &fault_st);
	snapshot->raw = fault_st;
	snapshot->current_sense_ocp =
		(uint8_t)FIELD_GET(EDL7141_FAULT_ST_CS_OCP_Msk, fault_st);
	snapshot->charge_pump = (fault_st & EDL7141_FAULT_ST_CP_FLT) != 0U;
	snapshot->dvdd_ocp = (fault_st & EDL7141_FAULT_ST_DVDD_OCP) != 0U;
	snapshot->dvdd_uv = (fault_st & EDL7141_FAULT_ST_DVDD_UV) != 0U;
	snapshot->dvdd_ov = (fault_st & EDL7141_FAULT_ST_DVDD_OV) != 0U;
	snapshot->buck_ocp = (fault_st & EDL7141_FAULT_ST_BK_OCP) != 0U;
	snapshot->over_temperature_shutdown =
		(fault_st & EDL7141_FAULT_ST_OTS) != 0U;
	snapshot->over_temperature_warning =
		(fault_st & EDL7141_FAULT_ST_OTW) != 0U;
	snapshot->locked_rotor = (fault_st & EDL7141_FAULT_ST_RLOCK) != 0U;
	snapshot->watchdog = (fault_st & EDL7141_FAULT_ST_WD) != 0U;
	snapshot->otp = (fault_st & EDL7141_FAULT_ST_OTP) != 0U;
	snapshot->latched = atomic_get(
		&((struct edl7141_drv_data *)dev->data)->fault_latched) != 0;

	return ret;
}

int edl7141_fault_latched_get(const struct device *dev, bool *latched)
{
	if (latched == NULL) {
		return -EINVAL;
	}

	*latched = atomic_get(
		&((const struct edl7141_drv_data *)dev->data)->fault_latched) != 0;
	return 0;
}

int edl7141_fault_transport_error_get(const struct device *dev, int *error)
{
	if (error == NULL) {
		return -EINVAL;
	}

	*error = (int)atomic_get(
		&((const struct edl7141_drv_data *)dev->data)->fault_transport_error);
	return 0;
}

int edl7141_status_get(const struct device *dev,
		       struct edl7141_status *status)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t values[EDL7141_REG_DEVICE_ID + 1U];
	int ret;

	if (status == NULL) {
		return -EINVAL;
	}
	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	for (uint8_t addr = EDL7141_REG_FAULT_ST;
	     addr <= EDL7141_REG_DEVICE_ID; addr++) {
		ret = edl7141_spi_read(dev, addr, &values[addr]);
		if (ret < 0) {
			return edl7141_fail_safe(dev, ret);
		}
		data->shadow[addr] = values[addr];
	}

	status->fault_st = values[EDL7141_REG_FAULT_ST];
	status->temp_st = values[EDL7141_REG_TEMP_ST];
	status->supply_st = values[EDL7141_REG_SUPPLY_ST];
	status->funct_st = values[EDL7141_REG_FUNCT_ST];
	status->otp_st = values[EDL7141_REG_OTP_ST];
	status->adc_st = values[EDL7141_REG_ADC_ST];
	status->cp_st = values[EDL7141_REG_CP_ST];
	status->device_id = values[EDL7141_REG_DEVICE_ID];

	if ((status->fault_st & EDL7141_FAULT_ST_ANY_Msk) != 0U) {
		ret = edl7141_fail_safe(dev, -EIO);
	} else {
		ret = 0;
	}

	status->en_drv = data->enabled;
	status->fault_latched = atomic_get(&data->fault_latched) != 0;
	return ret;
}

int edl7141_fault_clear(const struct device *dev)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t fault_st;
	int ret;

	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	if (data->enabled) {
		return edl7141_fail_safe(dev, -EBUSY);
	}

	ret = edl7141_spi_write(dev, EDL7141_REG_FAULTS_CLR,
				EDL7141_FAULTS_CLR_CLR_FLTS |
				EDL7141_FAULTS_CLR_CLR_LATCH);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}
	ret = edl7141_spi_read(dev, EDL7141_REG_FAULT_ST, &fault_st);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}
	data->shadow[EDL7141_REG_FAULT_ST] = fault_st;
	if (fault_st != 0U) {
		return -EIO;
	}
	atomic_set(&data->fault_latched, 0);
	atomic_set(&data->fault_transport_error, 0);

	return 0;
}

void edl7141_fault_cb_register(const struct device *dev,
				edl7141_fault_cb_t cb, void *user_data)
{
	struct edl7141_drv_data *data = dev->data;

	data->fault_cb = cb;
	data->fault_cb_data = user_data;
}

int edl7141_check_bus(const struct device *dev)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t device_id;
	int ret;

	ret = edl7141_spi_read(dev, EDL7141_REG_DEVICE_ID, &device_id);
	if (ret < 0) {
		LOG_ERR("DEVICE_ID read failed: %d", ret);
		return edl7141_fail_safe(dev, ret);
	}
	data->shadow[EDL7141_REG_DEVICE_ID] = device_id;

	/* DEVICE_ID is read-only with a fixed reset value, so it doubles as the
	 * link check: an all-zero or all-one response is what a stuck-low or
	 * stuck-high SDO line produces, and the SPI transfer itself still
	 * reports success in that case.
	 */
	if (device_id != EDL7141_DEVICE_ID_EXPECTED) {
		LOG_ERR("unexpected DEVICE_ID=0x%04x (expected 0x%04x)",
			device_id, EDL7141_DEVICE_ID_EXPECTED);
		return edl7141_fail_safe(dev, -ENODEV);
	}

	return 0;
}

int edl7141_probe(const struct device *dev)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t fault_st;
	int ret;

	data->probed = false;
	data->configured = false;
	atomic_set(&data->fault_latched, 0);
	atomic_set(&data->fault_transport_error, 0);

	ret = edl7141_require_disabled(dev);
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_check_bus(dev);
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_spi_read(dev, EDL7141_REG_FAULT_ST, &fault_st);
	if (ret < 0) {
		LOG_ERR("FAULT_ST read failed: %d", ret);
		return edl7141_fail_safe(dev, ret);
	}
	data->shadow[EDL7141_REG_FAULT_ST] = fault_st;

	if (fault_st & EDL7141_FAULT_ST_ANY_Msk) {
		LOG_ERR("probe found FAULT_ST=0x%04x", fault_st);
		return edl7141_fail_safe(dev, -EIO);
	}

	data->probed = true;
	LOG_INF("probe OK, EN_DRV remains inactive");
	return 0;
}

int edl7141_configure(const struct device *dev,
			      const struct edl7141_cfg *user_cfg)
{
	struct edl7141_drv_data *data = dev->data;
	int ret;

	if (user_cfg == NULL) {
		return edl7141_fail_safe(dev, -EINVAL);
	}

	data->configured = false;

	if (!data->probed) {
		return edl7141_fail_safe(dev, -EACCES);
	}

	ret = edl7141_require_disabled(dev);
	if (ret < 0) {
		return ret;
	}

	const struct {
		uint8_t addr;
		uint16_t val;
		uint16_t readback_mask;
	} cfg_writes[] = {
		{ EDL7141_REG_SUPPLY_CFG,      user_cfg->supply_cfg,
		  EDL7141_SUPPLY_CFG_READBACK_Msk },
		{ EDL7141_REG_ADC_CFG,         user_cfg->adc_cfg,
		  EDL7141_ADC_CFG_READBACK_Msk },
		{ EDL7141_REG_PWM_CFG,         user_cfg->pwm_cfg,
		  EDL7141_PWM_CFG_READBACK_Msk },
		{ EDL7141_REG_SENSOR_CFG,      user_cfg->sensor_cfg,
		  EDL7141_SENSOR_CFG_READBACK_Msk },
		{ EDL7141_REG_WD_CFG,          user_cfg->wd_cfg,
		  EDL7141_WD_CFG_READBACK_Msk },
		{ EDL7141_REG_WD_CFG2,         user_cfg->wd_cfg2,
		  EDL7141_WD_CFG2_READBACK_Msk },
		{ EDL7141_REG_IDRIVE_CFG,      user_cfg->idrive_cfg,
		  EDL7141_IDRIVE_CFG_READBACK_Msk },
		{ EDL7141_REG_IDRIVE_PRE_CFG,  user_cfg->idrive_pre_cfg,
		  EDL7141_IDRIVE_PRE_CFG_READBACK_Msk },
		{ EDL7141_REG_TDRIVE_SRC_CFG,  user_cfg->tdrive_src_cfg,
		  EDL7141_TDRIVE_SRC_CFG_READBACK_Msk },
		{ EDL7141_REG_TDRIVE_SINK_CFG, user_cfg->tdrive_sink_cfg,
		  EDL7141_TDRIVE_SINK_CFG_READBACK_Msk },
		{ EDL7141_REG_DT_CFG,          user_cfg->dt_cfg,
		  EDL7141_DT_CFG_READBACK_Msk },
		{ EDL7141_REG_CP_CFG,          user_cfg->cp_cfg,
		  EDL7141_CP_CFG_READBACK_Msk },
		{ EDL7141_REG_CSAMP_CFG,       user_cfg->csamp_cfg,
		  EDL7141_CSAMP_CFG_READBACK_Msk },
		{ EDL7141_REG_CSAMP_CFG2,      user_cfg->csamp_cfg2,
		  EDL7141_CSAMP_CFG2_READBACK_Msk },
	};

	for (size_t i = 0; i < ARRAY_SIZE(cfg_writes); i++) {
		ret = edl7141_validate_reg_value(cfg_writes[i].addr,
						 cfg_writes[i].val);
		if (ret < 0) {
			LOG_ERR("invalid value 0x%04x for reg 0x%02x",
				cfg_writes[i].val, cfg_writes[i].addr);
			return ret;
		}
	}

	for (size_t i = 0; i < ARRAY_SIZE(cfg_writes); i++) {
		ret = edl7141_spi_write(dev, cfg_writes[i].addr, cfg_writes[i].val);
		if (ret < 0) {
			LOG_ERR("write reg 0x%02x failed: %d", cfg_writes[i].addr, ret);
			return edl7141_fail_safe(dev, ret);
		}

		uint16_t readback;
		ret = edl7141_spi_read(dev, cfg_writes[i].addr, &readback);
		if (ret < 0) {
			LOG_ERR("read-back reg 0x%02x failed: %d",
				cfg_writes[i].addr, ret);
			return edl7141_fail_safe(dev, ret);
		}

		if ((readback & cfg_writes[i].readback_mask) !=
		    (cfg_writes[i].val & cfg_writes[i].readback_mask)) {
			LOG_ERR("read-back reg 0x%02x mismatch: wrote 0x%04x, read 0x%04x, mask 0x%04x",
				cfg_writes[i].addr, cfg_writes[i].val, readback,
				cfg_writes[i].readback_mask);
			return edl7141_fail_safe(dev, -EIO);
		}

		data->shadow[cfg_writes[i].addr] = readback;
	}

	data->configured = true;
	LOG_INF("configuration OK, EN_DRV remains inactive");
	return 0;
}

int edl7141_update(const struct device *dev)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t fault_st;
	uint16_t val;
	int ret;

	if (k_is_in_isr()) {
		return -EWOULDBLOCK;
	}

	/* Always read FAULT_ST first */
	ret = edl7141_spi_read(dev, EDL7141_REG_FAULT_ST, &fault_st);
	if (ret == 0) {
		data->shadow[EDL7141_REG_FAULT_ST] = fault_st;

		if (fault_st & EDL7141_FAULT_ST_ANY_Msk) {
			(void)edl7141_fail_safe(dev, -EIO);
			if (data->fault_cb) {
				data->fault_cb(dev, fault_st, data->fault_cb_data);
			}
			return -EIO;
		}
	} else {
		(void)edl7141_fail_safe(dev, -EIO);
		return ret;
	}

	/* Round-robin through status regs 0x01-0x07 */
	data->st_rr_idx++;
	if (data->st_rr_idx > EDL7141_ST_ADDR_MAX) {
		data->st_rr_idx = 1;
	}
	ret = edl7141_spi_read(dev, data->st_rr_idx, &val);
	if (ret == 0) {
		data->shadow[data->st_rr_idx] = val;
	} else {
		(void)edl7141_fail_safe(dev, -EIO);
		return ret;
	}

	return 0;
}

/* ---------- nFAULT GPIO interrupt ---------- */

/*
 * This is intentionally smaller than edl7141_fail_safe(): it runs in the
 * GPIO ISR and must not log, sleep, or touch SPI. The GPIO write is the
 * software-side backup for the device/hardware PWM kill path.
 */
static void edl7141_fault_isr_trip(const struct device *dev)
{
	const struct edl7141_drv_config *cfg = dev->config;
	struct edl7141_drv_data *data = dev->data;

	(void)gpio_pin_set_dt(&cfg->en_gpio, 0);
	data->enabled = false;
	atomic_set(&data->fault_latched, 1);
}

static void fault_work_handler(struct k_work *work)
{
	struct edl7141_drv_data *data =
		CONTAINER_OF(work, struct edl7141_drv_data, fault_work);
	uint16_t fault_st;
	int ret;

	ret = edl7141_spi_read(data->self, EDL7141_REG_FAULT_ST, &fault_st);
	if (ret == 0) {
		atomic_set(&data->fault_transport_error, 0);
		data->shadow[EDL7141_REG_FAULT_ST] = fault_st;
		if (fault_st & EDL7141_FAULT_ST_ANY_Msk) {
			(void)edl7141_fail_safe(data->self, -EIO);
			if (data->fault_cb != NULL) {
				data->fault_cb(data->self, fault_st, data->fault_cb_data);
			}
		} else if (data->fault_cb != NULL) {
			/* nFAULT asserted but no decodable bit was returned. */
			data->fault_cb(data->self, EDL7141_CB_FAULT_UNRESOLVED,
				       data->fault_cb_data);
		}
	} else {
		atomic_set(&data->fault_transport_error, ret);
		(void)edl7141_fail_safe(data->self, ret);
		if (data->fault_cb != NULL) {
			data->fault_cb(data->self, EDL7141_CB_FAULT_UNRESOLVED,
				       data->fault_cb_data);
		}
	}

	atomic_set(&data->fault_pending, 0);
}

static void fault_gpio_isr(const struct device *port, struct gpio_callback *cb,
			   uint32_t pins)
{
	struct edl7141_drv_data *data =
		CONTAINER_OF(cb, struct edl7141_drv_data, fault_gpio_cb);

	ARG_UNUSED(port);
	ARG_UNUSED(pins);

	edl7141_fault_isr_trip(data->self);

	/* SPI must not be called from ISR; defer to system workqueue once. */
	if (atomic_cas(&data->fault_pending, 0, 1)) {
		(void)k_work_submit(&data->fault_work);
	}
}

/* ---------- Zephyr device init ---------- */

static int edl7141_device_init(const struct device *dev)
{
	const struct edl7141_drv_config *cfg = dev->config;
	struct edl7141_drv_data *data = dev->data;
	int ret;

	data->self = dev;
	data->st_rr_idx = 1;
	data->probed = false;
	data->configured = false;
	data->enabled = false;
	atomic_set(&data->fault_latched, 0);
	atomic_set(&data->fault_pending, 0);
	atomic_set(&data->fault_transport_error, 0);
	k_work_init(&data->fault_work, fault_work_handler);

	if (!spi_is_ready_dt(&cfg->spi)) {
		LOG_ERR("SPI bus not ready");
		return -ENODEV;
	}

	if (!gpio_is_ready_dt(&cfg->en_gpio)) {
		LOG_ERR("EN_DRV GPIO not ready");
		return -ENODEV;
	}

	ret = gpio_pin_configure_dt(&cfg->en_gpio, GPIO_OUTPUT_INACTIVE);
	if (ret < 0) {
		LOG_ERR("EN_DRV GPIO configure failed: %d", ret);
		(void)gpio_pin_set_dt(&cfg->en_gpio, 0);
		return ret;
	}

	ret = edl7141_set_enabled(dev, false);
	if (ret < 0) {
		LOG_ERR("EN_DRV GPIO set low failed: %d", ret);
		return ret;
	}

	/* Validate the SPI link before the first read-modify-write. Without this
	 * a dead SDO line reads every register as 0x0000, edl7141_spi_read()
	 * still reports success, and the driver silently writes that zero back.
	 */
	ret = edl7141_check_bus(dev);
	if (ret < 0) {
		LOG_ERR("SPI link check failed: %d", ret);
		return ret;
	}

	if (cfg->buck_frequency_valid) {
		ret = edl7141_buck_set_frequency(dev, cfg->buck_frequency);
		if (ret < 0) {
			LOG_ERR("DTS buck frequency %u configuration failed: %d",
				cfg->buck_frequency, ret);
			return ret;
		}
	}

	if (cfg->fault_gpio.port != NULL) {
		if (!gpio_is_ready_dt(&cfg->fault_gpio)) {
			LOG_ERR("nFAULT GPIO not ready");
			return edl7141_fail_safe(dev, -ENODEV);
		}
		ret = gpio_pin_configure_dt(&cfg->fault_gpio, GPIO_INPUT);
		if (ret < 0) {
			LOG_ERR("nFAULT GPIO configure failed: %d", ret);
			return edl7141_fail_safe(dev, ret);
		}
		gpio_init_callback(&data->fault_gpio_cb, fault_gpio_isr,
				   BIT(cfg->fault_gpio.pin));
		gpio_add_callback(cfg->fault_gpio.port, &data->fault_gpio_cb);
		ret = gpio_pin_interrupt_configure_dt(&cfg->fault_gpio,
						      GPIO_INT_EDGE_FALLING);
		if (ret < 0) {
			LOG_ERR("nFAULT GPIO interrupt configure failed: %d", ret);
			return edl7141_fail_safe(dev, ret);
		}
		LOG_DBG("nFAULT interrupt enabled");
	}

	if (cfg->buck_frequency_valid) {
		LOG_INF("ready; buck frequency %u configured from DTS",
			cfg->buck_frequency);
	}
	if (cfg->cs_gain_valid) {
		LOG_INF("DTS current-sense gain %u V/V available for explicit apply",
			cfg->cs_gain_vv);
	}
	LOG_INF("probe, configure, and enable remain explicit operations");
	return 0;
}

/* ---------- DT instance expansion ---------- */

#define EDL7141_FAULT_GPIO_INIT(n) \
	COND_CODE_1(DT_INST_NODE_HAS_PROP(n, fault_gpios), \
		    (GPIO_DT_SPEC_INST_GET(n, fault_gpios)), \
		    ({.port = NULL}))

#define EDL7141_DT_CONFIG_INIT(n) \
	{ \
		.deadtime_valid = DT_INST_NODE_HAS_PROP(n, deadtime_rise_ns) && \
			DT_INST_NODE_HAS_PROP(n, deadtime_fall_ns), \
		.deadtime = { \
			.rise_ns = DT_INST_PROP_OR(n, deadtime_rise_ns, 120U), \
			.fall_ns = DT_INST_PROP_OR(n, deadtime_fall_ns, 120U), \
		}, \
		.gate_drive_valid = \
			DT_INST_NODE_HAS_PROP(n, idrive_high_side_source_ma) && \
			DT_INST_NODE_HAS_PROP(n, idrive_high_side_sink_ma) && \
			DT_INST_NODE_HAS_PROP(n, idrive_low_side_source_ma) && \
			DT_INST_NODE_HAS_PROP(n, idrive_low_side_sink_ma) && \
			DT_INST_NODE_HAS_PROP(n, precharge_source_ma) && \
			DT_INST_NODE_HAS_PROP(n, precharge_sink_ma) && \
			DT_INST_NODE_HAS_PROP(n, tdrive1_ns) && \
			DT_INST_NODE_HAS_PROP(n, tdrive2_ns) && \
			DT_INST_NODE_HAS_PROP(n, tdrive3_ns) && \
			DT_INST_NODE_HAS_PROP(n, tdrive4_ns), \
		.gate_drive = { \
			.hs_source_ma = DT_INST_PROP_OR(n, idrive_high_side_source_ma, 10U), \
			.hs_sink_ma = DT_INST_PROP_OR(n, idrive_high_side_sink_ma, 10U), \
			.ls_source_ma = DT_INST_PROP_OR(n, idrive_low_side_source_ma, 10U), \
			.ls_sink_ma = DT_INST_PROP_OR(n, idrive_low_side_sink_ma, 10U), \
			.precharge_enabled = \
				DT_INST_PROP_OR(n, precharge_enabled, 0U), \
			.precharge_source_ma = DT_INST_PROP_OR(n, precharge_source_ma, 10U), \
			.precharge_sink_ma = DT_INST_PROP_OR(n, precharge_sink_ma, 10U), \
			.tdrive1_ns = DT_INST_PROP_OR(n, tdrive1_ns, 0U), \
			.tdrive2_ns = DT_INST_PROP_OR(n, tdrive2_ns, 0U), \
			.tdrive3_ns = DT_INST_PROP_OR(n, tdrive3_ns, 0U), \
			.tdrive4_ns = DT_INST_PROP_OR(n, tdrive4_ns, 0U), \
		}, \
		.pwm_valid = DT_INST_NODE_HAS_PROP(n, pwm_mode) && \
			DT_INST_NODE_HAS_PROP(n, freewheel_mode) && \
			DT_INST_NODE_HAS_PROP(n, brake_mode), \
		.pwm = { \
			.mode = DT_INST_ENUM_IDX_OR(n, pwm_mode, \
					EDL7141_PWM_MODE_6_PWM), \
			.freewheel = DT_INST_ENUM_IDX_OR(n, freewheel_mode, \
					EDL7141_FREEWHEEL_ACTIVE), \
			.brake = DT_INST_ENUM_IDX_OR(n, brake_mode, \
					EDL7141_BRAKE_LOW_SIDE), \
			.alternate_recirculation = \
				DT_INST_PROP_OR(n, alternate_recirculation, 0U), \
		}, \
		.current_sense_valid = \
			DT_INST_NODE_HAS_PROP(n, current_sense_gain_vv) && \
			DT_INST_NODE_HAS_PROP(n, current_sense_channel_mask) && \
			DT_INST_NODE_HAS_PROP(n, current_sense_mode) && \
			DT_INST_NODE_HAS_PROP(n, current_sense_blanking_ns) && \
			DT_INST_NODE_HAS_PROP(n, current_sense_ocp_positive_mv) && \
			DT_INST_NODE_HAS_PROP(n, current_sense_ocp_negative_mv) && \
			DT_INST_NODE_HAS_PROP(n, current_sense_ocp_deglitch_us) && \
			DT_INST_NODE_HAS_PROP(n, current_sense_ocp_trigger) && \
			DT_INST_NODE_HAS_PROP(n, current_sense_autozero) && \
			DT_INST_NODE_HAS_PROP(n, current_sense_timing_mode) && \
			DT_INST_PROP_OR(n, current_sense_negative_ocp, 0U), \
		.current_sense = { \
			.gain_vv = DT_INST_PROP_OR(n, current_sense_gain_vv, \
					EDL7141_CS_GAIN_VV_20), \
			.enabled_channels = DT_INST_PROP_OR(n, current_sense_channel_mask, \
					EDL7141_CS_CHANNEL_MASK), \
			.mode = DT_INST_ENUM_IDX_OR(n, current_sense_mode, \
					EDL7141_CS_MODE_SHUNT), \
			.blanking_ns = DT_INST_PROP_OR(n, current_sense_blanking_ns, 0U), \
			.ocp_positive_mv = DT_INST_PROP_OR(n, current_sense_ocp_positive_mv, \
					300U), \
			.ocp_negative_mv = DT_INST_PROP_OR(n, current_sense_ocp_negative_mv, \
					300U), \
			.ocp_deglitch_us = DT_INST_PROP_OR(n, current_sense_ocp_deglitch_us, 0U), \
			.trigger = DT_INST_ENUM_IDX_OR(n, current_sense_ocp_trigger, \
					EDL7141_OCP_TRIGGER_COUNT_8), \
			.ocp_latch = DT_INST_PROP_OR(n, current_sense_ocp_latch, 0U), \
			.ocp_brake = DT_INST_PROP_OR(n, current_sense_ocp_brake, 0U), \
			.pwm_truncation = \
				DT_INST_PROP_OR(n, current_sense_pwm_truncation, 0U), \
			.negative_ocp = \
				DT_INST_PROP_OR(n, current_sense_negative_ocp, 0U), \
			.autozero = DT_INST_ENUM_IDX_OR(n, current_sense_autozero, \
					EDL7141_CS_AUTOZERO_INTERNAL), \
			.timing_mode = DT_INST_ENUM_IDX_OR(n, current_sense_timing_mode, \
					EDL7141_CS_TIMING_LOW_SWITCH_HIGH), \
			.external_reference = \
				DT_INST_ENUM_IDX_OR(n, current_sense_reference, 0) != 0, \
		}, \
		.watchdog_valid = \
			DT_INST_PROP_OR(n, watchdog_general_enabled, 0U) || \
			DT_INST_NODE_HAS_PROP(n, watchdog_input) || \
			DT_INST_NODE_HAS_PROP(n, watchdog_timeout_us) || \
			DT_INST_PROP_OR(n, watchdog_fault_nfault, 0U) || \
			DT_INST_PROP_OR(n, watchdog_brake_on_fault, 0U) || \
			DT_INST_PROP_OR(n, watchdog_latch, 0U), \
		.watchdog_complete = \
			!(DT_INST_PROP_OR(n, watchdog_general_enabled, 0U) || \
			  DT_INST_NODE_HAS_PROP(n, watchdog_input) || \
			  DT_INST_NODE_HAS_PROP(n, watchdog_timeout_us) || \
			  DT_INST_PROP_OR(n, watchdog_fault_nfault, 0U) || \
			  DT_INST_PROP_OR(n, watchdog_brake_on_fault, 0U) || \
			  DT_INST_PROP_OR(n, watchdog_latch, 0U)) || \
			(DT_INST_PROP_OR(n, watchdog_general_enabled, 0U) && \
			 DT_INST_NODE_HAS_PROP(n, watchdog_input) && \
			 DT_INST_NODE_HAS_PROP(n, watchdog_timeout_us)), \
		.watchdog = { \
			.general_enabled = \
				DT_INST_PROP_OR(n, watchdog_general_enabled, 0U), \
			.input = DT_INST_ENUM_IDX_OR(n, watchdog_input, \
					EDL7141_WATCHDOG_INPUT_STATUS_READ), \
			.timeout_us = DT_INST_PROP_OR(n, watchdog_timeout_us, 100U), \
			.fault_to_nfault = \
				DT_INST_PROP_OR(n, watchdog_fault_nfault, 0U), \
			.brake_on_fault = \
				DT_INST_PROP_OR(n, watchdog_brake_on_fault, 0U), \
			.latch = DT_INST_PROP_OR(n, watchdog_latch, 0U), \
		}, \
		.complete = \
			(DT_INST_NODE_HAS_PROP(n, deadtime_rise_ns) && \
			 DT_INST_NODE_HAS_PROP(n, deadtime_fall_ns)) && \
			(DT_INST_NODE_HAS_PROP(n, idrive_high_side_source_ma) && \
			 DT_INST_NODE_HAS_PROP(n, idrive_high_side_sink_ma) && \
			 DT_INST_NODE_HAS_PROP(n, idrive_low_side_source_ma) && \
			 DT_INST_NODE_HAS_PROP(n, idrive_low_side_sink_ma) && \
			 DT_INST_NODE_HAS_PROP(n, precharge_source_ma) && \
			 DT_INST_NODE_HAS_PROP(n, precharge_sink_ma) && \
			 DT_INST_NODE_HAS_PROP(n, tdrive1_ns) && \
			 DT_INST_NODE_HAS_PROP(n, tdrive2_ns) && \
			 DT_INST_NODE_HAS_PROP(n, tdrive3_ns) && \
			 DT_INST_NODE_HAS_PROP(n, tdrive4_ns)) && \
			(DT_INST_NODE_HAS_PROP(n, pwm_mode) && \
			 DT_INST_NODE_HAS_PROP(n, freewheel_mode) && \
			 DT_INST_NODE_HAS_PROP(n, brake_mode)) && \
			(DT_INST_NODE_HAS_PROP(n, current_sense_gain_vv) && \
			 DT_INST_NODE_HAS_PROP(n, current_sense_channel_mask) && \
			 DT_INST_NODE_HAS_PROP(n, current_sense_mode) && \
			 DT_INST_NODE_HAS_PROP(n, current_sense_blanking_ns) && \
			 DT_INST_NODE_HAS_PROP(n, current_sense_ocp_positive_mv) && \
			 DT_INST_NODE_HAS_PROP(n, current_sense_ocp_negative_mv) && \
			 DT_INST_NODE_HAS_PROP(n, current_sense_ocp_deglitch_us) && \
			 DT_INST_NODE_HAS_PROP(n, current_sense_ocp_trigger) && \
			 DT_INST_NODE_HAS_PROP(n, current_sense_autozero) && \
			 DT_INST_NODE_HAS_PROP(n, current_sense_timing_mode) && \
			 DT_INST_PROP_OR(n, current_sense_negative_ocp, 0U)), \
	}

#define EDL7141_DEFINE(n) \
	static struct edl7141_drv_data edl7141_data_##n; \
	static const struct edl7141_drv_config edl7141_config_##n = { \
		.spi        = SPI_DT_SPEC_INST_GET(n, \
				SPI_WORD_SET(8) | SPI_TRANSFER_MSB | \
				SPI_OP_MODE_MASTER | SPI_MODE_CPHA), \
		.en_gpio    = GPIO_DT_SPEC_INST_GET(n, en_gpios), \
		.fault_gpio = EDL7141_FAULT_GPIO_INIT(n), \
		.cs_gain_valid = DT_INST_NODE_HAS_PROP(n, current_sense_gain_vv), \
		.cs_gain_vv = DT_INST_PROP_OR(n, current_sense_gain_vv, \
				EDL7141_CS_GAIN_VV_20), \
		.buck_frequency_valid = DT_INST_NODE_HAS_PROP(n, buck_frequency), \
		.buck_frequency = DT_INST_PROP_OR(n, buck_frequency, \
				EDL7141_BK_FREQ_500K), \
		.dt = EDL7141_DT_CONFIG_INIT(n), \
	}; \
	DEVICE_DT_INST_DEFINE(n, edl7141_device_init, NULL, \
			      &edl7141_data_##n, &edl7141_config_##n, \
			      POST_KERNEL, CONFIG_6EDL7141_INIT_PRIORITY, NULL);

DT_INST_FOREACH_STATUS_OKAY(EDL7141_DEFINE)
