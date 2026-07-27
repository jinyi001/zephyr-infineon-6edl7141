/*
 * Copyright (c) 2026 YI JIN <jinyi_2001@foxmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT infineon_6edl7141

#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include <zephyr/drivers/gate_driver/6edl7141.h>
#include <zephyr/drivers/gate_driver/6edl7141_regs.h>

LOG_MODULE_REGISTER(6edl7141, CONFIG_6EDL7141_LOG_LEVEL);

/* ---------- private structs ---------- */

struct edl7141_drv_config {
	struct spi_dt_spec spi;
	struct gpio_dt_spec en_gpio;
	struct gpio_dt_spec fault_gpio; /* optional */
	bool buck_frequency_valid;
	uint8_t buck_frequency;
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
	bool fault_latched;
};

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

	ret = spi_transceive_dt(&cfg->spi, &tx_set, &rx_set);
	if (ret == 0) {
		*val = ((uint16_t)rx[1] << 8) | rx[2];
	}
	return ret;
}

static int edl7141_spi_write(const struct device *dev, uint8_t addr, uint16_t val)
{
	const struct edl7141_drv_config *cfg = dev->config;
	uint8_t tx[3] = { EDL7141_SPI_WRITE(addr), val >> 8, val & 0xFF };
	const struct spi_buf tx_buf = { .buf = tx, .len = sizeof(tx) };
	const struct spi_buf_set tx_set = { .buffers = &tx_buf, .count = 1 };

	if (addr == EDL7141_REG_OTP_PROG) {
		return -EPERM;
	}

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

	data->fault_latched = true;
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
	int ret;

	if (addr == EDL7141_REG_OTP_PROG) {
		return data->enabled ? edl7141_fail_safe(dev, -EPERM) : -EPERM;
	}

	if (data->enabled) {
		return edl7141_fail_safe(dev, -EBUSY);
	}

	ret = edl7141_spi_write(dev, addr, val);
	if (ret < 0) {
		return edl7141_fail_safe(dev, ret);
	}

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

	if ((readback & EDL7141_SUPPLY_CFG_BK_FREQ_Msk) != requested_bit) {
		LOG_ERR("buck frequency read-back mismatch: requested %u, SUPPLY_CFG=0x%04x",
			frequency, readback);
		return edl7141_fail_safe(dev, -EIO);
	}

	data->shadow[EDL7141_REG_SUPPLY_CFG] = readback;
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
	if (data->fault_latched) {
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
		data->fault_latched = true;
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

	ret = edl7141_spi_read(dev, EDL7141_REG_FAULT_ST, fault_st);
	if (ret == 0) {
		data->shadow[EDL7141_REG_FAULT_ST] = *fault_st;
	} else {
		return edl7141_fail_safe(dev, ret);
	}
	return ret;
}

int edl7141_fault_clear(const struct device *dev)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t fault_st;
	int ret;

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
	data->fault_latched = false;

	return 0;
}

void edl7141_fault_cb_register(const struct device *dev,
				edl7141_fault_cb_t cb, void *user_data)
{
	struct edl7141_drv_data *data = dev->data;

	data->fault_cb = cb;
	data->fault_cb_data = user_data;
}

int edl7141_probe(const struct device *dev)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t device_id;
	uint16_t fault_st;
	int ret;

	data->probed = false;
	data->configured = false;
	data->fault_latched = false;

	ret = edl7141_require_disabled(dev);
	if (ret < 0) {
		return ret;
	}

	ret = edl7141_spi_read(dev, EDL7141_REG_DEVICE_ID, &device_id);
	if (ret < 0) {
		LOG_ERR("DEVICE_ID read failed: %d", ret);
		return edl7141_fail_safe(dev, ret);
	}
	data->shadow[EDL7141_REG_DEVICE_ID] = device_id;

	if (device_id != EDL7141_DEVICE_ID_EXPECTED) {
		LOG_ERR("unexpected DEVICE_ID=0x%04x (expected 0x%04x)",
			device_id, EDL7141_DEVICE_ID_EXPECTED);
		return edl7141_fail_safe(dev, -ENODEV);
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
	} cfg_writes[] = {
		{ EDL7141_REG_SUPPLY_CFG,      user_cfg->supply_cfg },
		{ EDL7141_REG_ADC_CFG,         user_cfg->adc_cfg },
		{ EDL7141_REG_PWM_CFG,         user_cfg->pwm_cfg },
		{ EDL7141_REG_SENSOR_CFG,      user_cfg->sensor_cfg },
		{ EDL7141_REG_WD_CFG,          user_cfg->wd_cfg },
		{ EDL7141_REG_WD_CFG2,         user_cfg->wd_cfg2 },
		{ EDL7141_REG_IDRIVE_CFG,      user_cfg->idrive_cfg },
		{ EDL7141_REG_IDRIVE_PRE_CFG,  user_cfg->idrive_pre_cfg },
		{ EDL7141_REG_TDRIVE_SRC_CFG,  user_cfg->tdrive_src_cfg },
		{ EDL7141_REG_TDRIVE_SINK_CFG, user_cfg->tdrive_sink_cfg },
		{ EDL7141_REG_DT_CFG,          user_cfg->dt_cfg },
		{ EDL7141_REG_CP_CFG,          user_cfg->cp_cfg },
		{ EDL7141_REG_CSAMP_CFG,       user_cfg->csamp_cfg },
		{ EDL7141_REG_CSAMP_CFG2,      user_cfg->csamp_cfg2 },
	};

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

		if (readback != cfg_writes[i].val) {
			LOG_ERR("read-back reg 0x%02x mismatch: wrote 0x%04x, read 0x%04x",
				cfg_writes[i].addr, cfg_writes[i].val, readback);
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

static void fault_work_handler(struct k_work *work)
{
	struct edl7141_drv_data *data =
		CONTAINER_OF(work, struct edl7141_drv_data, fault_work);
	uint16_t fault_st;

	if (edl7141_spi_read(data->self, EDL7141_REG_FAULT_ST, &fault_st) == 0) {
		data->shadow[EDL7141_REG_FAULT_ST] = fault_st;
		if (data->fault_cb && (fault_st & EDL7141_FAULT_ST_ANY_Msk)) {
			(void)edl7141_fail_safe(data->self, -EIO);
			data->fault_cb(data->self, fault_st, data->fault_cb_data);
		} else if (fault_st & EDL7141_FAULT_ST_ANY_Msk) {
			(void)edl7141_fail_safe(data->self, -EIO);
		}
	} else {
		(void)edl7141_fail_safe(data->self, -EIO);
	}
}

static void fault_gpio_isr(const struct device *port, struct gpio_callback *cb,
			   uint32_t pins)
{
	struct edl7141_drv_data *data =
		CONTAINER_OF(cb, struct edl7141_drv_data, fault_gpio_cb);

	ARG_UNUSED(port);
	ARG_UNUSED(pins);

	/* SPI must not be called from ISR; defer to system workqueue */
	k_work_submit(&data->fault_work);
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
	data->fault_latched = false;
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
	LOG_INF("probe, configure, and enable remain explicit operations");
	return 0;
}

/* ---------- DT instance expansion ---------- */

#define EDL7141_FAULT_GPIO_INIT(n) \
	COND_CODE_1(DT_INST_NODE_HAS_PROP(n, fault_gpios), \
		    (GPIO_DT_SPEC_INST_GET(n, fault_gpios)), \
		    ({.port = NULL}))

#define EDL7141_DEFINE(n) \
	static struct edl7141_drv_data edl7141_data_##n; \
	static const struct edl7141_drv_config edl7141_config_##n = { \
		.spi        = SPI_DT_SPEC_INST_GET(n, \
				SPI_WORD_SET(8) | SPI_TRANSFER_MSB | \
				SPI_OP_MODE_MASTER | SPI_MODE_CPHA), \
		.en_gpio    = GPIO_DT_SPEC_INST_GET(n, en_gpios), \
		.fault_gpio = EDL7141_FAULT_GPIO_INIT(n), \
		.buck_frequency_valid = DT_INST_NODE_HAS_PROP(n, buck_frequency), \
		.buck_frequency = DT_INST_PROP_OR(n, buck_frequency, \
				EDL7141_BK_FREQ_500K), \
	}; \
	DEVICE_DT_INST_DEFINE(n, edl7141_device_init, NULL, \
			      &edl7141_data_##n, &edl7141_config_##n, \
			      POST_KERNEL, CONFIG_6EDL7141_INIT_PRIORITY, NULL);

DT_INST_FOREACH_STATUS_OKAY(EDL7141_DEFINE)
