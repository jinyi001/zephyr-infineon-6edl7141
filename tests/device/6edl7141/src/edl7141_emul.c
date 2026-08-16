/* SPDX-License-Identifier: Apache-2.0 */

#define DT_DRV_COMPAT infineon_6edl7141

#include <errno.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/emul.h>
#include <zephyr/drivers/gate_driver/6edl7141_regs.h>
#include <zephyr/drivers/spi_emul.h>
#include <zephyr/sys/util.h>

#include "edl7141_emul.h"

struct edl7141_test_emul_data {
	uint16_t regs[EDL7141_REG_TABLE_SIZE];
	int fail_next;
	uint8_t mismatch_addr;
	uint16_t mismatch_mask;
	bool mismatch_enabled;
	unsigned int transfer_count;
	unsigned int read_count;
	unsigned int write_count;
};

static struct edl7141_test_emul_data edl7141_emul_data;

static uint16_t edl7141_test_readback_mask(uint8_t addr)
{
	switch (addr) {
	case EDL7141_REG_FAULTS_CLR:
		return 0U;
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
		return GENMASK(15, 0);
	}
}

static int copy_tx(const struct spi_buf_set *set, uint8_t tx[3])
{
	size_t copied = 0;

	if (set == NULL || set->buffers == NULL) {
		return -EINVAL;
	}

	for (size_t i = 0; i < set->count && copied < 3; i++) {
		size_t len = MIN(set->buffers[i].len, 3 - copied);

		if (set->buffers[i].buf == NULL) {
			return -EINVAL;
		}
		memcpy(&tx[copied], set->buffers[i].buf, len);
		copied += len;
	}

	return copied == 3 ? 0 : -EINVAL;
}

static void copy_rx(const struct spi_buf_set *set, const uint8_t rx[3])
{
	size_t copied = 0;

	if (set == NULL || set->buffers == NULL) {
		return;
	}

	for (size_t i = 0; i < set->count && copied < 3; i++) {
		size_t len = MIN(set->buffers[i].len, 3 - copied);

		if (set->buffers[i].buf != NULL) {
			memcpy(set->buffers[i].buf, &rx[copied], len);
		}
		copied += len;
	}
}

static int edl7141_test_spi_io(const struct emul *target,
				       const struct spi_config *config,
				       const struct spi_buf_set *tx_bufs,
				       const struct spi_buf_set *rx_bufs)
{
	struct edl7141_test_emul_data *data = target->data;
	uint8_t tx[3] = { 0 };
	uint8_t rx[3] = { 0 };
	uint8_t addr;
	uint16_t value;
	int ret;

	ARG_UNUSED(config);

	ret = copy_tx(tx_bufs, tx);
	if (ret < 0) {
		return ret;
	}

	data->transfer_count++;
	if (data->fail_next != 0) {
		ret = data->fail_next;
		data->fail_next = 0;
		return ret;
	}

	addr = tx[0] & 0x7FU;
	if (addr >= EDL7141_REG_TABLE_SIZE) {
		return -EINVAL;
	}

	if ((tx[0] & BIT(7)) != 0U) {
		value = ((uint16_t)tx[1] << 8) | tx[2];
		data->regs[addr] = value;
		data->write_count++;

		if (addr == EDL7141_REG_FAULTS_CLR) {
			data->regs[EDL7141_REG_FAULT_ST] = 0;
		}
	} else {
		value = data->regs[addr] & edl7141_test_readback_mask(addr);
		if (data->mismatch_enabled && addr == data->mismatch_addr) {
			value ^= data->mismatch_mask;
		}
		rx[1] = value >> 8;
		rx[2] = value & 0xFFU;
		data->read_count++;
	}

	copy_rx(rx_bufs, rx);
	return 0;
}

static struct spi_emul_api edl7141_test_spi_api = {
	.io = edl7141_test_spi_io,
};

static int edl7141_test_emul_init(const struct emul *target,
				  const struct device *parent)
{
	ARG_UNUSED(target);
	ARG_UNUSED(parent);

	edl7141_test_emul_reset();
	return 0;
}

EMUL_DT_INST_DEFINE(0, edl7141_test_emul_init, &edl7141_emul_data, NULL,
			    &edl7141_test_spi_api, NULL);

void edl7141_test_emul_reset(void)
{
	memset(&edl7141_emul_data, 0, sizeof(edl7141_emul_data));
	edl7141_emul_data.regs[EDL7141_REG_DEVICE_ID] =
		EDL7141_DEVICE_ID_EXPECTED;
	edl7141_emul_data.regs[EDL7141_REG_SUPPLY_ST] =
		EDL7141_SUPPLY_ST_VCCLS_READY | EDL7141_SUPPLY_ST_VCCHS_READY;
	edl7141_emul_data.mismatch_mask = 0x0001U;
}

void edl7141_test_emul_set_device_id(uint16_t value)
{
	edl7141_emul_data.regs[EDL7141_REG_DEVICE_ID] = value;
}

void edl7141_test_emul_set_fault_status(uint16_t value)
{
	edl7141_emul_data.regs[EDL7141_REG_FAULT_ST] = value;
}

void edl7141_test_emul_set_supply_status(uint16_t value)
{
	edl7141_emul_data.regs[EDL7141_REG_SUPPLY_ST] = value;
}

void edl7141_test_emul_fail_next(int error)
{
	edl7141_emul_data.fail_next = error;
}

void edl7141_test_emul_set_readback_mismatch(uint8_t addr, bool enabled)
{
	edl7141_emul_data.mismatch_addr = addr;
	edl7141_emul_data.mismatch_enabled = enabled;
}

void edl7141_test_emul_set_readback_mismatch_mask(uint16_t mask)
{
	edl7141_emul_data.mismatch_mask = mask;
}

unsigned int edl7141_test_emul_transfer_count(void)
{
	return edl7141_emul_data.transfer_count;
}

unsigned int edl7141_test_emul_read_count(void)
{
	return edl7141_emul_data.read_count;
}

unsigned int edl7141_test_emul_write_count(void)
{
	return edl7141_emul_data.write_count;
}
