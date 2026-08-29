/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/gate_driver/6edl7141.h>
#include <zephyr/drivers/gate_driver/6edl7141_regs.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/gpio/gpio_emul.h>
#include <zephyr/ztest.h>

#include "edl7141_emul.h"

#define DUT_NODE DT_NODELABEL(edl7141)

static const struct device *const dut = DEVICE_DT_GET(DUT_NODE);
static const struct gpio_dt_spec en_gpio = GPIO_DT_SPEC_GET(DUT_NODE, en_gpios);
static const struct gpio_dt_spec fault_gpio =
	GPIO_DT_SPEC_GET(DUT_NODE, fault_gpios);
static int timer_update_ret;
static int timer_typed_ret;
static unsigned int fault_callback_count;
static uint16_t fault_callback_flags;

static void test_fault_callback(const struct device *dev, uint16_t flags,
					void *user_data)
{
	ARG_UNUSED(dev);
	ARG_UNUSED(user_data);
	fault_callback_count++;
	fault_callback_flags = flags;
}

static const struct edl7141_deadtime_cfg test_deadtime = {
	.rise_ns = 520U,
	.fall_ns = 520U,
};

static const struct edl7141_gate_drive_cfg test_gate_drive = {
	.hs_source_ma = 200U,
	.hs_sink_ma = 200U,
	.ls_source_ma = 200U,
	.ls_sink_ma = 200U,
	.precharge_enabled = true,
	.precharge_source_ma = 200U,
	.precharge_sink_ma = 200U,
	.tdrive1_ns = 100U,
	.tdrive2_ns = 100U,
	.tdrive3_ns = 100U,
	.tdrive4_ns = 100U,
};

static const struct edl7141_pwm_cfg test_pwm = {
	.mode = EDL7141_PWM_MODE_6_PWM,
	.freewheel = EDL7141_FREEWHEEL_ACTIVE,
	.brake = EDL7141_BRAKE_HIGH_Z,
	.alternate_recirculation = false,
};

static const struct edl7141_current_sense_cfg test_current_sense = {
	.gain_vv = EDL7141_CS_GAIN_VV_20,
	.enabled_channels = EDL7141_CS_CHANNEL_MASK,
	.mode = EDL7141_CS_MODE_SHUNT,
	.blanking_ns = 100U,
	.ocp_positive_mv = 200U,
	.ocp_negative_mv = 200U,
	.ocp_deglitch_us = 4U,
	.trigger = EDL7141_OCP_TRIGGER_COUNT_16,
	.ocp_latch = true,
	.ocp_brake = false,
	.pwm_truncation = false,
	.negative_ocp = true,
	.autozero = EDL7141_CS_AUTOZERO_INTERNAL,
	.timing_mode = EDL7141_CS_TIMING_LOW_SWITCH_HIGH,
	.external_reference = false,
};

static const struct edl7141_watchdog_cfg test_watchdog = {
	.general_enabled = true,
	.input = EDL7141_WATCHDOG_INPUT_STATUS_READ,
	.timeout_us = 1000U,
	.fault_to_nfault = true,
	.brake_on_fault = false,
	.latch = true,
};

static void update_timer_expiry(struct k_timer *timer)
{
	ARG_UNUSED(timer);
	timer_update_ret = edl7141_update(dut);
	timer_typed_ret = edl7141_set_deadtime(dut, &test_deadtime);
}

K_TIMER_DEFINE(update_timer, update_timer_expiry, NULL);

static const struct edl7141_cfg test_cfg = {
	.supply_cfg = 0xFFFF,
	.adc_cfg = 0x00F5,
	.pwm_cfg = 0x0078,
	.sensor_cfg = 0x001F,
	.wd_cfg = 0x0039,
	.wd_cfg2 = 0x0FFF,
	.idrive_cfg = 0xFFFF,
	.idrive_pre_cfg = 0x01FF,
	.tdrive_src_cfg = 0xFFFF,
	.tdrive_sink_cfg = 0xFFFF,
	.dt_cfg = 0x0505,
	.cp_cfg = 0x0007,
	.csamp_cfg = 0xFFFF,
	.csamp_cfg2 = 0xFFFF,
};

static void reset_for_api_test(void)
{
	edl7141_test_emul_reset();
	zassert_ok(edl7141_disable(dut), "failed to reset EN_DRV low");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "EN_DRV was not low after reset");
}

ZTEST(edl7141, test_datasheet_encodings)
{
	zassert_equal(EDL7141_IDRIVE_60mA, 5);
	zassert_equal(EDL7141_IDRIVE_125mA, 8);
	zassert_equal(EDL7141_IDRIVE_500mA, 15);
	zassert_equal(EDL7141_PRE_60mA, 5);
	zassert_equal(EDL7141_PRE_500mA, 15);

	zassert_equal(EDL7141_TDRIVE1_3_NS(0U), 0U);
	zassert_equal(EDL7141_TDRIVE1_3_NS(50U), 1U);
	zassert_equal(EDL7141_TDRIVE1_3_NS(2590U), 255U);
	zassert_equal(EDL7141_TDRIVE2_4_NS(2550U), 255U);
	zassert_equal(EDL7141_DT_NS(120U), 0U);
	zassert_equal(EDL7141_DT_NS(520U), 5U);
	zassert_equal(EDL7141_DT_NS(12040U), EDL7141_DT_MAX_CODE);

	zassert_equal(EDL7141_CP_CLK_781K, 0);
	zassert_equal(EDL7141_CP_CLK_390K, 1);
	zassert_equal(EDL7141_CP_CLK_195K, 2);
	zassert_equal(EDL7141_CP_CLK_1M562K, 3);
	zassert_equal(EDL7141_CS_GAIN_4VV, 0);
	zassert_equal(EDL7141_CS_GAIN_64VV, 7);
	zassert_equal(EDL7141_CS_GAIN_VV_4, 4);
	zassert_equal(EDL7141_CS_GAIN_VV_20, 20);
	zassert_equal(EDL7141_CS_GAIN_VV_64, 64);
	zassert_equal(EDL7141_CS_DEGLITCH_0us, 0);
	zassert_equal(EDL7141_CS_DEGLITCH_8us, 3);
	zassert_equal(EDL7141_OCP_FLT_COUNT_8, 0);
	zassert_equal(EDL7141_OCP_FLT_NONE, 3);
	zassert_equal(EDL7141_CS_MODE_SHUNT_RES, 0);
	zassert_equal(EDL7141_CS_MODE_RDSON, 1);
	zassert_equal(EDL7141_CS_AUTOZERO_INT, 0);
	zassert_equal(EDL7141_CS_AUTOZERO_DIS, 1);
	zassert_equal(EDL7141_CS_AUTOZERO_EXT, 2);
	zassert_equal(EDL7141_CS_AUTOZERO_EXT_CPGATE, 3);
}

ZTEST(edl7141, test_zz_nfault_isr_trip_and_deferred_fault_read)
{
	bool latched;
	int transport_error;
	int ret;

	zassert_true(device_is_ready(dut), "6EDL7141 device is not ready");
	zassert_true(device_is_ready(fault_gpio.port), "nFAULT GPIO is not ready");
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before nFAULT test failed");
	zassert_ok(edl7141_configure(dut, &test_cfg),
		   "configure before nFAULT test failed");

	fault_callback_count = 0U;
	fault_callback_flags = 0U;
	edl7141_fault_cb_register(dut, test_fault_callback, NULL);
	/* Start high so the active-low nFAULT transition is a falling edge. */
	zassert_ok(gpio_emul_input_set(fault_gpio.port, fault_gpio.pin, 1));
	edl7141_test_emul_set_fault_status(EDL7141_FAULT_ST_WD);

	/* Two edges before the workqueue runs must coalesce into one work item. */
	zassert_ok(gpio_emul_input_set(fault_gpio.port, fault_gpio.pin, 0));
	zassert_ok(gpio_emul_input_set(fault_gpio.port, fault_gpio.pin, 1));
	zassert_ok(gpio_emul_input_set(fault_gpio.port, fault_gpio.pin, 0));
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "nFAULT ISR did not force EN_DRV low immediately");
	zassert_ok(edl7141_fault_latched_get(dut, &latched));
	zassert_true(latched, "nFAULT ISR did not latch the fault");
	zassert_equal(fault_callback_count, 0U,
		      "nFAULT callback ran inside the GPIO ISR");

	k_sleep(K_MSEC(2));
	zassert_equal(fault_callback_count, 1U,
		      "coalesced nFAULT work did not callback exactly once");
	zassert_equal(fault_callback_flags, EDL7141_FAULT_ST_WD,
		      "deferred FAULT_ST bits were not reported");
	zassert_ok(edl7141_fault_transport_error_get(dut, &transport_error));
	zassert_equal(transport_error, 0,
		      "successful nFAULT read left a transport error");

	/* The software latch blocks re-enable until an explicit clear verifies 0. */
	ret = edl7141_enable(dut, K_MSEC(1));
	zassert_equal(ret, -EIO, "latched nFAULT allowed EN_DRV re-enable");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "latched nFAULT re-enable raised EN_DRV");
	edl7141_test_emul_set_fault_status(0U);
	zassert_ok(edl7141_fault_clear(dut), "nFAULT clear failed");
	zassert_ok(edl7141_fault_latched_get(dut, &latched));
	zassert_false(latched, "fault clear did not release the software latch");

	/* A deferred SPI error remains latched and is surfaced as unresolved. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before nFAULT transport test failed");
	zassert_ok(edl7141_configure(dut, &test_cfg),
		   "configure before nFAULT transport test failed");
	fault_callback_count = 0U;
	fault_callback_flags = 0U;
	edl7141_test_emul_fail_next(-EBUSY);
	zassert_ok(gpio_emul_input_set(fault_gpio.port, fault_gpio.pin, 1));
	zassert_ok(gpio_emul_input_set(fault_gpio.port, fault_gpio.pin, 0));
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "transport-error nFAULT did not force EN_DRV low");
	k_sleep(K_MSEC(2));
	zassert_equal(fault_callback_count, 1U,
		      "transport-error nFAULT did not notify once");
	zassert_equal(fault_callback_flags, EDL7141_CB_FAULT_UNRESOLVED,
		      "transport-error nFAULT was not marked unresolved");
	zassert_ok(edl7141_fault_transport_error_get(dut, &transport_error));
	zassert_equal(transport_error, -EBUSY,
		      "nFAULT transport error was not retained");
	edl7141_test_emul_set_fault_status(0U);
	zassert_ok(edl7141_fault_clear(dut),
		   "transport-error nFAULT could not be cleared safely");
	edl7141_test_emul_reset();
	zassert_ok(edl7141_disable(dut), "nFAULT test cleanup did not disable EN_DRV");
	zassert_ok(gpio_emul_input_set(fault_gpio.port, fault_gpio.pin, 1));
	zassert_ok(edl7141_buck_set_frequency(dut, EDL7141_BK_FREQ_1M),
		   "nFAULT test cleanup did not restore automatic init traffic");
}

ZTEST(edl7141, test_safe_lifecycle)
{
	int ret;
	unsigned int transfers_before;
	uint16_t csamp_shadow;
	struct edl7141_cfg invalid_cfg;
	struct edl7141_cfg config_snapshot;

	zassert_true(device_is_ready(dut), "6EDL7141 device is not ready");

	/* POST_KERNEL init applies the optional DTS buck frequency while keeping
	 * EN_DRV inactive. Full probe/configure/enable remains explicit. */
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "automatic init enabled EN_DRV");
	zassert_equal(edl7141_test_emul_transfer_count(), 4,
		      "automatic init did not read DEVICE_ID then read/write/read SUPPLY_CFG");
	zassert_equal(edl7141_test_emul_read_count(), 3,
		      "automatic init did not read DEVICE_ID and SUPPLY_CFG before and "
		      "after the write");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_DEVICE_ID),
		      EDL7141_DEVICE_ID_EXPECTED,
		      "automatic init did not validate the SPI link via DEVICE_ID");
	zassert_equal(edl7141_test_emul_write_count(), 1,
		      "automatic init wrote an unexpected number of registers");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_SUPPLY_CFG) &
		      EDL7141_SUPPLY_CFG_BK_FREQ_Msk,
		      ((uint16_t)DT_PROP(DUT_NODE, buck_frequency) <<
		       EDL7141_SUPPLY_CFG_BK_FREQ_Pos) &
		      EDL7141_SUPPLY_CFG_BK_FREQ_Msk,
		      "DTS buck frequency was not applied to SUPPLY_CFG");
	ret = edl7141_enable(dut, K_NO_WAIT);
	zassert_equal(ret, -EACCES,
		      "enable must require explicit probe and configure");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "failed precondition enable left EN_DRV high");

	/* Dynamic configuration APIs require probe before touching the SPI bus. */
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_read_config(dut, &config_snapshot);
	zassert_equal(ret, -EACCES,
		      "configuration snapshot was allowed before probe");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "pre-probe configuration snapshot touched SPI");

	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_write_reg(dut, EDL7141_REG_CSAMP_CFG, 0x0028U);
	zassert_equal(ret, -EACCES,
		      "raw configuration write was allowed before probe");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "pre-probe raw configuration write touched SPI");

	/* A valid probe checks DEVICE_ID and FAULT_ST and remains disabled. */
	reset_for_api_test();
	ret = edl7141_probe(dut);
	zassert_ok(ret, "valid probe failed");
	zassert_equal(edl7141_test_emul_read_count(), 2,
		      "probe did not read DEVICE_ID and FAULT_ST");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
			      "probe raised EN_DRV");

	/* The DTS gain is cached and applied explicitly after probe. */
	zassert_equal(DT_PROP(DUT_NODE, current_sense_gain_vv), 20,
			      "unexpected test DTS current-sense gain");
	ret = edl7141_apply_dt_current_sense_gain(dut);
	zassert_ok(ret, "DTS current-sense gain apply failed");
	csamp_shadow = edl7141_shadow_read(dut, EDL7141_REG_CSAMP_CFG);
	zassert_equal(FIELD_GET(EDL7141_CSAMP_CFG_CS_GAIN_Msk, csamp_shadow),
			      EDL7141_CS_GAIN_20VV,
			      "DTS current-sense gain code was not applied");
	zassert_equal(csamp_shadow & EDL7141_CSAMP_CFG_CS_GAIN_ANA_Msk, 0,
			      "DTS gain did not select digital programming");

	/* The complete typed DTS path validates every P0 group before applying
	 * read-modify-write updates. It must configure the device while EN_DRV is
	 * still low and make the explicit enable precondition true only after all
	 * groups succeed. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before typed DTS apply failed");
	ret = edl7141_apply_dt_config(dut);
	zassert_equal(ret, 0, "complete typed DTS configuration failed: %d", ret);
	zassert_equal(edl7141_test_emul_write_count(), 11,
		      "typed DTS configuration wrote an unexpected number of registers");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "typed DTS configuration raised EN_DRV");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_DT_CFG), 0x0505,
		      "typed dead-time encoding is incorrect");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_IDRIVE_CFG), 0xBBBB,
		      "typed gate-current encoding is incorrect");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_IDRIVE_PRE_CFG), 0x01BB,
		      "typed pre-charge encoding is incorrect");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_TDRIVE_SRC_CFG), 0x0A06,
		      "typed source TDRIVE encoding is incorrect");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_TDRIVE_SINK_CFG), 0x0A06,
		      "typed sink TDRIVE encoding is incorrect");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_PWM_CFG), 0x0020,
		      "typed PWM encoding is incorrect");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_CSAMP_CFG), 0x6174,
		      "typed CSAMP_CFG encoding is incorrect");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_CSAMP_CFG2), 0x0933,
		      "typed CSAMP_CFG2 encoding is incorrect");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_WD_CFG), 0x0139,
		      "typed watchdog encoding is incorrect");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_WD_CFG2), 0x0002,
		      "typed watchdog latch encoding is incorrect");

	struct edl7141_status status = { 0 };
	ret = edl7141_status_get(dut, &status);
	zassert_ok(ret, "structured status read failed");
	zassert_equal(status.device_id, EDL7141_DEVICE_ID_EXPECTED,
		      "structured status returned wrong DEVICE_ID");
	zassert_equal(status.fault_st, 0,
		      "structured status returned an unexpected fault");
	zassert_false(status.en_drv, "structured status reported EN_DRV high");
	zassert_false(status.fault_latched, "structured status reported a fault latch");

	struct edl7141_fault_snapshot snapshot = { 0 };
	ret = edl7141_fault_snapshot_get(dut, &snapshot);
	zassert_ok(ret, "structured fault snapshot read failed");
	zassert_equal(snapshot.raw, 0, "fault snapshot was not clear");
	zassert_false(snapshot.latched, "clear fault snapshot was latched");

	/* Invalid physical values and illegal policy combinations are rejected
	 * before touching SPI. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before typed validation test failed");
	transfers_before = edl7141_test_emul_transfer_count();
	const struct edl7141_deadtime_cfg invalid_deadtime = {
		.rise_ns = 121U,
		.fall_ns = 520U,
	};
	ret = edl7141_set_deadtime(dut, &invalid_deadtime);
	zassert_equal(ret, -EINVAL, "non-encodable dead-time was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid dead-time touched SPI");

	struct edl7141_gate_drive_cfg invalid_gate_drive = test_gate_drive;
	invalid_gate_drive.tdrive1_ns = 40U;
	ret = edl7141_configure_gate_drive(dut, &invalid_gate_drive);
	zassert_equal(ret, -EINVAL, "non-encodable TDRIVE was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid TDRIVE touched SPI");

	struct edl7141_pwm_cfg invalid_pwm = test_pwm;
	invalid_pwm.alternate_recirculation = true;
	ret = edl7141_configure_pwm(dut, &invalid_pwm);
	zassert_equal(ret, -EINVAL, "invalid PWM recirculation combination was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid PWM combination touched SPI");

	struct edl7141_current_sense_cfg invalid_current_sense = test_current_sense;
	invalid_current_sense.ocp_brake = true;
	invalid_current_sense.ocp_latch = false;
	ret = edl7141_configure_current_sense(dut, &invalid_current_sense);
	zassert_equal(ret, -EINVAL, "unlatched OCP brake policy was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid OCP policy touched SPI");

	/* DCCAL is only a disabled-state request. The API does not transition
	 * ACTIVE or touch OTP; the caller owns those lifecycle steps. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before DCCAL test failed");
	ret = edl7141_set_current_sense_dccal(dut, true);
	zassert_ok(ret, "DCCAL enable request failed");
	zassert_true((edl7141_shadow_read(dut, EDL7141_REG_CSAMP_CFG) &
		      EDL7141_CSAMP_CFG_CS_EN_DCCAL_Msk) != 0U,
		      "DCCAL enable bit was not read back");
	ret = edl7141_set_current_sense_dccal(dut, false);
	zassert_ok(ret, "DCCAL disable request failed");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_CSAMP_CFG) &
		      EDL7141_CSAMP_CFG_CS_EN_DCCAL_Msk, 0U,
		      "DCCAL disable bit was not read back");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut),
		   "probe before DCCAL read-back mismatch test failed");
	edl7141_test_emul_set_readback_mismatch_mask(
		EDL7141_CSAMP_CFG_CS_EN_DCCAL_Msk);
	edl7141_test_emul_set_readback_mismatch(EDL7141_REG_CSAMP_CFG, true);
	ret = edl7141_set_current_sense_dccal(dut, true);
	zassert_equal(ret, -EIO,
		      "DCCAL read-back mismatch was accepted");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "DCCAL mismatch left EN_DRV high");

	transfers_before = edl7141_test_emul_transfer_count();
	struct edl7141_watchdog_cfg invalid_watchdog = test_watchdog;
	invalid_watchdog.timeout_us = 150U;
	ret = edl7141_configure_watchdog(dut, &invalid_watchdog);
	zassert_equal(ret, -EINVAL, "non-encodable watchdog timeout was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid watchdog timeout touched SPI");

	/* The standalone API changes only the gain fields and preserves the rest. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before standalone gain test failed");
	const uint16_t seeded_csamp_cfg = 0xA5BAU;
	zassert_ok(edl7141_write_reg(dut, EDL7141_REG_CSAMP_CFG,
					 seeded_csamp_cfg),
			   "failed to seed CSAMP_CFG for gain test");
	ret = edl7141_set_current_sense_gain(dut, EDL7141_CS_GAIN_VV_64);
	zassert_ok(ret, "standalone current-sense gain API failed");
	csamp_shadow = edl7141_shadow_read(dut, EDL7141_REG_CSAMP_CFG);
	zassert_equal(csamp_shadow & (uint16_t)~(
				EDL7141_CSAMP_CFG_CS_GAIN_Msk |
				EDL7141_CSAMP_CFG_CS_GAIN_ANA_Msk),
			      seeded_csamp_cfg & (uint16_t)~(
				EDL7141_CSAMP_CFG_CS_GAIN_Msk |
				EDL7141_CSAMP_CFG_CS_GAIN_ANA_Msk),
			      "standalone gain API changed unrelated CSAMP_CFG fields");
	zassert_equal(FIELD_GET(EDL7141_CSAMP_CFG_CS_GAIN_Msk, csamp_shadow),
			      EDL7141_CS_GAIN_64VV,
			      "standalone gain code was not applied");
	zassert_equal(csamp_shadow & EDL7141_CSAMP_CFG_CS_GAIN_ANA_Msk, 0,
			      "standalone gain did not select digital programming");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before invalid gain test failed");
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_set_current_sense_gain(
		dut, (enum edl7141_cs_gain_vv)5);
	zassert_equal(ret, -EINVAL, "invalid current-sense gain was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
			      "invalid current-sense gain touched SPI");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before gain mismatch test failed");
	edl7141_test_emul_set_readback_mismatch(EDL7141_REG_CSAMP_CFG, true);
	ret = edl7141_set_current_sense_gain(dut, EDL7141_CS_GAIN_VV_20);
	zassert_equal(ret, -EIO, "current-sense gain read-back mismatch was accepted");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
			      "gain read-back mismatch left EN_DRV high");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before dead-time mismatch test failed");
	edl7141_test_emul_set_readback_mismatch(EDL7141_REG_DT_CFG, true);
	ret = edl7141_set_deadtime(dut, &test_deadtime);
	zassert_equal(ret, -EIO, "dead-time read-back mismatch was accepted");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
			      "dead-time mismatch left EN_DRV high");

	/* An active device fault is returned through the structured status path,
	 * decoded for diagnostics, and latched before the caller can clear it. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before structured fault test failed");
	edl7141_test_emul_set_fault_status(
		FIELD_PREP(EDL7141_FAULT_ST_CS_OCP_Msk, 3U) |
		EDL7141_FAULT_ST_WD);
	struct edl7141_status fault_status = { 0 };
	ret = edl7141_status_get(dut, &fault_status);
	zassert_equal(ret, -EIO, "structured status ignored an active fault");
	zassert_equal(fault_status.fault_st,
		      FIELD_PREP(EDL7141_FAULT_ST_CS_OCP_Msk, 3U) |
		      EDL7141_FAULT_ST_WD,
		      "structured status lost fault bits");
	zassert_false(fault_status.en_drv, "fault status left EN_DRV high");
	bool fault_latched;
	zassert_ok(edl7141_fault_latched_get(dut, &fault_latched),
		   "fault latch query failed");
	zassert_true(fault_latched, "active fault was not latched");
	ret = edl7141_fault_snapshot_get(dut, &snapshot);
	zassert_equal(ret, -EIO, "fault snapshot ignored an active fault");
	zassert_equal(snapshot.current_sense_ocp, 3,
		      "fault snapshot decoded CS OCP incorrectly");
	zassert_true(snapshot.watchdog, "fault snapshot decoded watchdog incorrectly");
	zassert_ok(edl7141_fault_clear(dut), "active fault clear failed");

	/* Buck frequency can be selected before probe's FAULT_ST gate. */
	reset_for_api_test();
	ret = edl7141_buck_set_frequency(dut, EDL7141_BK_FREQ_1M);
	zassert_ok(ret, "volatile 1 MHz buck selection failed");
	zassert_equal(edl7141_test_emul_write_count(), 1,
		      "buck frequency selection wrote an unexpected number of registers");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_SUPPLY_CFG) &
		      EDL7141_SUPPLY_CFG_BK_FREQ_Msk,
		      EDL7141_SUPPLY_CFG_BK_FREQ_Msk,
		      "buck frequency shadow was not updated");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "buck frequency selection raised EN_DRV");

	reset_for_api_test();
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_buck_set_frequency(dut, 2);
	zassert_equal(ret, -EINVAL, "invalid buck frequency was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid buck frequency touched SPI");

	/* An incorrect ID and an SPI failure both fail safely. */
	reset_for_api_test();
	edl7141_test_emul_set_device_id(0x1234);
	ret = edl7141_probe(dut);
	zassert_equal(ret, -ENODEV, "wrong DEVICE_ID was accepted");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "wrong ID left EN_DRV high");

	reset_for_api_test();
	edl7141_test_emul_fail_next(-EIO);
	ret = edl7141_probe(dut);
	zassert_equal(ret, -EIO, "SPI probe failure was not returned");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "SPI probe failure left EN_DRV high");

	reset_for_api_test();
	edl7141_test_emul_set_fault_status(EDL7141_FAULT_ST_OTP);
	ret = edl7141_probe(dut);
	zassert_equal(ret, -EIO, "reported device fault was accepted");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "probe fault left EN_DRV high");

	/* Configuration writes every volatile register and verifies each read-back. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before configure failed");
	ret = edl7141_configure(dut, &test_cfg);
	zassert_ok(ret, "valid configure failed");
	zassert_equal(edl7141_test_emul_write_count(), 14,
		      "configure did not write the expected registers");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "configure raised EN_DRV");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_PWM_CFG),
		      test_cfg.pwm_cfg, "configuration shadow was not read back");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_ADC_CFG),
		      test_cfg.adc_cfg & EDL7141_ADC_CFG_READBACK_Msk,
		      "ADC_CFG shadow did not ignore write-only bits");

	/* A dynamic caller can snapshot the effective volatile profile, including
	 * readback masking, before making a runtime change or restoring it. */
	config_snapshot = (struct edl7141_cfg){ 0 };
	ret = edl7141_read_config(dut, &config_snapshot);
	zassert_ok(ret, "dynamic configuration snapshot failed");
	zassert_equal(config_snapshot.supply_cfg,
		      test_cfg.supply_cfg & EDL7141_SUPPLY_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.adc_cfg,
		      test_cfg.adc_cfg & EDL7141_ADC_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.pwm_cfg,
		      test_cfg.pwm_cfg & EDL7141_PWM_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.sensor_cfg,
		      test_cfg.sensor_cfg & EDL7141_SENSOR_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.wd_cfg,
		      test_cfg.wd_cfg & EDL7141_WD_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.wd_cfg2,
		      test_cfg.wd_cfg2 & EDL7141_WD_CFG2_READBACK_Msk);
	zassert_equal(config_snapshot.idrive_cfg,
		      test_cfg.idrive_cfg & EDL7141_IDRIVE_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.idrive_pre_cfg,
		      test_cfg.idrive_pre_cfg & EDL7141_IDRIVE_PRE_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.tdrive_src_cfg,
		      test_cfg.tdrive_src_cfg & EDL7141_TDRIVE_SRC_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.tdrive_sink_cfg,
		      test_cfg.tdrive_sink_cfg & EDL7141_TDRIVE_SINK_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.dt_cfg,
		      test_cfg.dt_cfg & EDL7141_DT_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.cp_cfg,
		      test_cfg.cp_cfg & EDL7141_CP_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.csamp_cfg,
		      test_cfg.csamp_cfg & EDL7141_CSAMP_CFG_READBACK_Msk);
	zassert_equal(config_snapshot.csamp_cfg2,
		      test_cfg.csamp_cfg2 & EDL7141_CSAMP_CFG2_READBACK_Msk);

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut),
		   "probe before raw read-back mismatch test failed");
	edl7141_test_emul_set_readback_mismatch(EDL7141_REG_CSAMP_CFG, true);
	ret = edl7141_write_reg(dut, EDL7141_REG_CSAMP_CFG, 0x0028U);
	zassert_equal(ret, -EIO,
		      "raw configuration read-back mismatch was accepted");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "raw configuration mismatch left EN_DRV high");

	/* Reserved bits and device-invalid field codes are rejected before SPI. */
	invalid_cfg = test_cfg;
	invalid_cfg.adc_cfg = 3U << EDL7141_ADC_CFG_ADC_OD_INSEL_Pos;
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_configure(dut, &invalid_cfg);
	zassert_equal(ret, -EINVAL, "reserved ADC input code was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid ADC input code touched SPI");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before reserved ADC bit test failed");
	invalid_cfg = test_cfg;
	invalid_cfg.adc_cfg = BIT(8);
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_configure(dut, &invalid_cfg);
	zassert_equal(ret, -EINVAL, "reserved ADC_CFG bit was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid ADC_CFG touched SPI");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before invalid PWM test failed");
	invalid_cfg = test_cfg;
	invalid_cfg.pwm_cfg = 4U;
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_configure(dut, &invalid_cfg);
	zassert_equal(ret, -EINVAL, "reserved PWM_MODE code was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid PWM_CFG touched SPI");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before invalid sensor timing test failed");
	invalid_cfg = test_cfg;
	invalid_cfg.sensor_cfg = 3U << EDL7141_SENSOR_CFG_CS_TMODE_Pos;
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_configure(dut, &invalid_cfg);
	zassert_equal(ret, -EINVAL, "reserved CS_TMODE code was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid SENSOR_CFG touched SPI");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before invalid watchdog test failed");
	invalid_cfg = test_cfg;
	invalid_cfg.wd_cfg = BIT(EDL7141_WD_CFG_WD_INSEL_Pos);
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_configure(dut, &invalid_cfg);
	zassert_equal(ret, -EINVAL, "reserved WD_INSEL code was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid WD_CFG touched SPI");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before OTP-only watchdog test failed");
	invalid_cfg = test_cfg;
	invalid_cfg.wd_cfg2 = EDL7141_WD_CFG2_WD_BK_DIS_Msk;
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_configure(dut, &invalid_cfg);
	zassert_equal(ret, -EPERM, "OTP-only WD_BK_DIS write was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "OTP-only WD_BK_DIS rejection touched SPI");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before invalid dead-time test failed");
	invalid_cfg = test_cfg;
	invalid_cfg.dt_cfg = 0x0096;
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_configure(dut, &invalid_cfg);
	zassert_equal(ret, -EINVAL, "invalid dead-time code was accepted");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "invalid DT_CFG touched SPI");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before mismatch test failed");
	edl7141_test_emul_set_readback_mismatch(EDL7141_REG_PWM_CFG, true);
	ret = edl7141_configure(dut, &test_cfg);
	zassert_equal(ret, -EIO, "read-back mismatch was accepted");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "read-back mismatch left EN_DRV high");

	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before configure SPI test failed");
	edl7141_test_emul_fail_next(-EIO);
	ret = edl7141_configure(dut, &test_cfg);
	zassert_equal(ret, -EIO, "configure SPI failure was not returned");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "configure SPI failure left EN_DRV high");

	/* Configure cannot run while enabled, and an explicit enable is the only
	 * operation that asserts EN_DRV. It never starts a PWM peripheral. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before enable test failed");
	zassert_ok(edl7141_configure(dut, &test_cfg), "configure before enable failed");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "configuration did not leave EN_DRV low");

	/* Charge-pump readiness is required; timeout must disable immediately. */
	edl7141_test_emul_set_supply_status(0);
	ret = edl7141_enable(dut, K_MSEC(1));
	zassert_equal(ret, -ETIMEDOUT, "charge-pump timeout was accepted");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "charge-pump timeout left EN_DRV high");
	zassert_ok(edl7141_fault_clear(dut),
		   "explicit fault clear did not release the software latch");

	edl7141_test_emul_set_supply_status(EDL7141_SUPPLY_ST_VCCLS_READY |
					   EDL7141_SUPPLY_ST_VCCHS_READY);
	ret = edl7141_enable(dut, K_MSEC(2));
	zassert_ok(ret, "explicit enable failed");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 1,
		      "explicit enable did not assert EN_DRV");

	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_configure(dut, &test_cfg);
	zassert_equal(ret, -EBUSY, "configure was allowed while enabled");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "configure while enabled performed SPI I/O");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "configure failure while enabled did not disable EN_DRV");

	ret = edl7141_disable(dut);
	zassert_ok(ret, "explicit disable failed");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
			      "explicit disable did not clear EN_DRV");

	/* Typed configuration is rejected while EN_DRV is high and the failure
	 * path immediately forces the pin low. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before enabled typed API test failed");
	zassert_ok(edl7141_configure(dut, &test_cfg),
		   "configure before enabled typed API test failed");
	edl7141_test_emul_set_supply_status(EDL7141_SUPPLY_ST_VCCLS_READY |
					   EDL7141_SUPPLY_ST_VCCHS_READY);
	zassert_ok(edl7141_enable(dut, K_MSEC(2)),
		   "enable before enabled typed API test failed");
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_set_deadtime(dut, &test_deadtime);
	zassert_equal(ret, -EBUSY, "typed dead-time API ran while enabled");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "enabled typed API performed SPI I/O");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "enabled typed API did not force EN_DRV low");
	zassert_ok(edl7141_fault_clear(dut),
		   "typed API enabled-state fault clear failed");

	/* Enable also rechecks FAULT_ST and refuses to assert EN_DRV on a fault. */
	reset_for_api_test();
	zassert_ok(edl7141_probe(dut), "probe before enable fault test failed");
	zassert_ok(edl7141_configure(dut, &test_cfg),
		   "configure before enable fault test failed");
	edl7141_test_emul_set_fault_status(EDL7141_FAULT_ST_OTP);
	ret = edl7141_enable(dut, K_MSEC(2));
	zassert_equal(ret, -EIO, "enable ignored FAULT_ST");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
			      "enable fault left EN_DRV high");

	/* A timer expiry is ISR context; synchronous update must reject it. */
	reset_for_api_test();
	timer_update_ret = 0;
	timer_typed_ret = 0;
	k_timer_start(&update_timer, K_NO_WAIT, K_NO_WAIT);
	k_sleep(K_MSEC(1));
	zassert_equal(timer_update_ret, -EWOULDBLOCK,
			      "timer callback performed synchronous SPI update");
	zassert_equal(timer_typed_ret, -EWOULDBLOCK,
			      "timer callback performed synchronous typed SPI update");

	/* OTP_PROG is rejected before the SPI bus is touched. */
	reset_for_api_test();
	transfers_before = edl7141_test_emul_transfer_count();
	ret = edl7141_write_reg(dut, EDL7141_REG_OTP_PROG, 0x001FU);
	zassert_equal(ret, -EPERM, "OTP_PROG write was not rejected");
	zassert_equal(edl7141_test_emul_transfer_count(), transfers_before,
		      "OTP_PROG rejection still touched SPI");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "OTP_PROG rejection left EN_DRV high");
}

ZTEST(edl7141, test_zz_check_bus_rejects_a_dead_spi_link)
{
	/* A stuck-low SDO line reads every register as 0x0000 while the SPI
	 * transfer itself still returns success. Board V3.1 produced exactly that
	 * on 2026-08-29 and the driver hung in device init instead of reporting
	 * it, so the link must be validated against a register with a fixed
	 * non-zero reset value.
	 */
	reset_for_api_test();
	edl7141_test_emul_set_device_id(0x0000U);
	zassert_equal(edl7141_check_bus(dut), -ENODEV,
		      "all-zero DEVICE_ID was accepted as a live device");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "rejected SPI link left EN_DRV high");

	/* A stuck-high line is the same class of failure. */
	reset_for_api_test();
	edl7141_test_emul_set_device_id(0xFFFFU);
	zassert_equal(edl7141_check_bus(dut), -ENODEV,
		      "all-one DEVICE_ID was accepted as a live device");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "rejected SPI link left EN_DRV high");

	/* probe() gates on the same check. */
	reset_for_api_test();
	edl7141_test_emul_set_device_id(0x0000U);
	zassert_equal(edl7141_probe(dut), -ENODEV,
		      "probe accepted a dead SPI link");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "rejected probe left EN_DRV high");

	reset_for_api_test();
	zassert_ok(edl7141_check_bus(dut),
		   "the datasheet DEVICE_ID 0x0006 was rejected");
	zassert_equal(edl7141_shadow_read(dut, EDL7141_REG_DEVICE_ID),
		      EDL7141_DEVICE_ID_EXPECTED,
		      "check_bus did not update the DEVICE_ID shadow");
}

ZTEST(edl7141, test_zz_buck_frequency_verifies_whole_supply_cfg)
{
	/* edl7141_buck_set_frequency() is a read-modify-write. A link that
	 * returns wrong data makes it write that wrong data back into the
	 * writable neighbours of BK_FREQ - PVCC_SETPT, CS_REF_CFG,
	 * DVDD_OCP_CFG, CP_PRE_CHARGE_EN - which silently reconfigures the gate
	 * driver. The emulator flips bit 0 (PVCC_SETPT) on read-back, outside
	 * BK_FREQ, so a BK_FREQ-only check cannot see it.
	 */
	reset_for_api_test();
	edl7141_test_emul_set_readback_mismatch(EDL7141_REG_SUPPLY_CFG, true);
	zassert_equal(edl7141_buck_set_frequency(dut, EDL7141_BK_FREQ_1M), -EIO,
		      "SUPPLY_CFG corruption outside BK_FREQ was not detected");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "SUPPLY_CFG read-back mismatch left EN_DRV high");

	reset_for_api_test();
	edl7141_test_emul_set_readback_mismatch(EDL7141_REG_SUPPLY_CFG, false);
	zassert_ok(edl7141_buck_set_frequency(dut, EDL7141_BK_FREQ_1M),
		   "a clean SUPPLY_CFG read-back was rejected");
}

ZTEST_SUITE(edl7141, NULL, NULL, NULL, NULL, NULL);
