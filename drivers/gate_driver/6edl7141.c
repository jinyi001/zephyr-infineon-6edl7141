/*
 * Copyright (c) 2026 YI JIN <jinyi_2001@foxmail.com>
 * SPDX-License-Identifier: Apache-2.0
 */

#define DT_DRV_COMPAT infineon_6edl7141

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
	struct edl7141_cfg hw_cfg;      /* register values from DTS */
};

struct edl7141_drv_data {
	uint16_t shadow[EDL7141_REG_TABLE_SIZE];
	edl7141_fault_cb_t fault_cb;
	void *fault_cb_data;
	struct gpio_callback fault_gpio_cb;
	struct k_work fault_work;    /* deferred from ISR → thread context */
	const struct device *self;
	uint8_t st_rr_idx;           /* round-robin index for status regs 1-7 */
	bool fault_pending;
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

	return spi_write_dt(&cfg->spi, &tx_set);
}

/* ---------- public API ---------- */

int edl7141_read_reg(const struct device *dev, uint8_t addr, uint16_t *val)
{
	return edl7141_spi_read(dev, addr, val);
}

int edl7141_write_reg(const struct device *dev, uint8_t addr, uint16_t val)
{
	return edl7141_spi_write(dev, addr, val);
}

uint16_t edl7141_shadow_read(const struct device *dev, uint8_t addr)
{
	const struct edl7141_drv_data *data = dev->data;

	if (addr >= EDL7141_REG_TABLE_SIZE) {
		return 0;
	}
	return data->shadow[addr];
}

int edl7141_enable(const struct device *dev)
{
	const struct edl7141_drv_config *cfg = dev->config;

	return gpio_pin_set_dt(&cfg->en_gpio, 1);
}

int edl7141_disable(const struct device *dev)
{
	const struct edl7141_drv_config *cfg = dev->config;

	return gpio_pin_set_dt(&cfg->en_gpio, 0);
}

int edl7141_fault_get(const struct device *dev, uint16_t *fault_st)
{
	struct edl7141_drv_data *data = dev->data;
	int ret;

	ret = edl7141_spi_read(dev, EDL7141_REG_FAULT_ST, fault_st);
	if (ret == 0) {
		data->shadow[EDL7141_REG_FAULT_ST] = *fault_st;
	}
	return ret;
}

int edl7141_fault_clear(const struct device *dev)
{
	return edl7141_spi_write(dev, EDL7141_REG_FAULTS_CLR,
				 EDL7141_FAULTS_CLR_CLR_FLTS |
				 EDL7141_FAULTS_CLR_CLR_LATCH);
}

void edl7141_fault_cb_register(const struct device *dev,
				edl7141_fault_cb_t cb, void *user_data)
{
	struct edl7141_drv_data *data = dev->data;

	data->fault_cb = cb;
	data->fault_cb_data = user_data;
}

int edl7141_init(const struct device *dev, const struct edl7141_cfg *user_cfg)
{
	const struct edl7141_drv_config *cfg = dev->config;
	struct edl7141_drv_data *data = dev->data;
	uint16_t fault_st;
	uint16_t otp;
	int ret;

	/* Step 1: EN_DRV low — safe state before any config */
	ret = gpio_pin_set_dt(&cfg->en_gpio, 0);
	if (ret < 0) {
		LOG_ERR("EN_DRV GPIO set low failed: %d", ret);
		return ret;
	}
	k_msleep(2);

	/* Step 2: Write all config registers */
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
			return ret;
		}
		data->shadow[cfg_writes[i].addr] = cfg_writes[i].val;
	}

	/* Step 3: Clear faults */
	ret = edl7141_fault_clear(dev);
	if (ret < 0) {
		LOG_ERR("fault clear failed: %d", ret);
		return ret;
	}

	/* Step 4: Write USER_ID magic for chip-reset detection */
	otp = (EDL7141_OTP_USER_ID_MAGIC << EDL7141_OTP_PROG_USER_ID_Pos);
	ret = edl7141_spi_write(dev, EDL7141_REG_OTP_PROG, otp);
	if (ret < 0) {
		LOG_ERR("OTP_PROG USER_ID write failed: %d", ret);
		return ret;
	}
	data->shadow[EDL7141_REG_OTP_PROG] = otp;

	/* Step 5: EN_DRV high */
	ret = gpio_pin_set_dt(&cfg->en_gpio, 1);
	if (ret < 0) {
		LOG_ERR("EN_DRV GPIO set high failed: %d", ret);
		return ret;
	}
	k_msleep(5);

	/* Step 6: Verify no latching fault */
	ret = edl7141_spi_read(dev, EDL7141_REG_FAULT_ST, &fault_st);
	if (ret < 0) {
		return ret;
	}
	data->shadow[EDL7141_REG_FAULT_ST] = fault_st;

	if (fault_st & EDL7141_FAULT_ST_ANY_Msk) {
		LOG_ERR("init complete but FAULT_ST=0x%04x", fault_st);
		return -EIO;
	}

	LOG_INF("init OK");
	return 0;
}

void edl7141_update(const struct device *dev)
{
	struct edl7141_drv_data *data = dev->data;
	uint16_t fault_st;
	uint16_t otp;
	uint16_t val;
	uint8_t user_id;

	/* Always read FAULT_ST first */
	if (edl7141_spi_read(dev, EDL7141_REG_FAULT_ST, &fault_st) == 0) {
		data->shadow[EDL7141_REG_FAULT_ST] = fault_st;

		if ((fault_st & EDL7141_FAULT_ST_ANY_Msk) && data->fault_cb) {
			data->fault_cb(dev, fault_st, data->fault_cb_data);
		}
	}

	/* Round-robin through status regs 0x01-0x07 */
	data->st_rr_idx++;
	if (data->st_rr_idx > EDL7141_ST_ADDR_MAX) {
		data->st_rr_idx = 1;
	}
	if (edl7141_spi_read(dev, data->st_rr_idx, &val) == 0) {
		data->shadow[data->st_rr_idx] = val;
	}

	/* Chip-reset detection via OTP USER_ID magic */
	if (edl7141_spi_read(dev, EDL7141_REG_OTP_PROG, &otp) == 0) {
		user_id = (otp >> EDL7141_OTP_PROG_USER_ID_Pos) & 0xFU;
		if (user_id != EDL7141_OTP_USER_ID_MAGIC) {
			LOG_WRN("chip reset detected (USER_ID=0x%x)", user_id);
			if (data->fault_cb) {
				data->fault_cb(dev, EDL7141_CB_FAULT_CHIP_RESET,
					       data->fault_cb_data);
			}
		}
	}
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
			data->fault_cb(data->self, fault_st, data->fault_cb_data);
		}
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
		return ret;
	}

	if (cfg->fault_gpio.port != NULL) {
		if (!gpio_is_ready_dt(&cfg->fault_gpio)) {
			LOG_ERR("nFAULT GPIO not ready");
			return -ENODEV;
		}
		ret = gpio_pin_configure_dt(&cfg->fault_gpio, GPIO_INPUT);
		if (ret < 0) {
			LOG_ERR("nFAULT GPIO configure failed: %d", ret);
			return ret;
		}
		gpio_init_callback(&data->fault_gpio_cb, fault_gpio_isr,
				   BIT(cfg->fault_gpio.pin));
		gpio_add_callback(cfg->fault_gpio.port, &data->fault_gpio_cb);
		ret = gpio_pin_interrupt_configure_dt(&cfg->fault_gpio,
						      GPIO_INT_EDGE_FALLING);
		if (ret < 0) {
			LOG_ERR("nFAULT GPIO interrupt configure failed: %d", ret);
			return ret;
		}
		LOG_DBG("nFAULT interrupt enabled");
	}

	return edl7141_init(dev, &cfg->hw_cfg);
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
				SPI_OP_MODE_MASTER | SPI_MODE_CPHA, 0), \
		.en_gpio    = GPIO_DT_SPEC_INST_GET(n, en_gpios), \
		.fault_gpio = EDL7141_FAULT_GPIO_INIT(n), \
		.hw_cfg = { \
			.supply_cfg      = DT_INST_PROP(n, supply_cfg), \
			.adc_cfg         = DT_INST_PROP(n, adc_cfg), \
			.pwm_cfg         = DT_INST_PROP(n, pwm_cfg), \
			.sensor_cfg      = DT_INST_PROP(n, sensor_cfg), \
			.wd_cfg          = DT_INST_PROP(n, wd_cfg), \
			.wd_cfg2         = DT_INST_PROP(n, wd_cfg2), \
			.idrive_cfg      = DT_INST_PROP(n, idrive_cfg), \
			.idrive_pre_cfg  = DT_INST_PROP(n, idrive_pre_cfg), \
			.tdrive_src_cfg  = DT_INST_PROP(n, tdrive_src_cfg), \
			.tdrive_sink_cfg = DT_INST_PROP(n, tdrive_sink_cfg), \
			.dt_cfg          = DT_INST_PROP(n, dt_cfg), \
			.cp_cfg          = DT_INST_PROP(n, cp_cfg), \
			.csamp_cfg       = DT_INST_PROP(n, csamp_cfg), \
			.csamp_cfg2      = DT_INST_PROP(n, csamp_cfg2), \
		}, \
	}; \
	DEVICE_DT_INST_DEFINE(n, edl7141_device_init, NULL, \
			      &edl7141_data_##n, &edl7141_config_##n, \
			      POST_KERNEL, CONFIG_6EDL7141_INIT_PRIORITY, NULL);

DT_INST_FOREACH_STATUS_OKAY(EDL7141_DEFINE)
