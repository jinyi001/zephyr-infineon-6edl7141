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
static int timer_update_ret;

static void update_timer_expiry(struct k_timer *timer)
{
	ARG_UNUSED(timer);
	timer_update_ret = edl7141_update(dut);
}

K_TIMER_DEFINE(update_timer, update_timer_expiry, NULL);

static const struct edl7141_cfg test_cfg = {
	.supply_cfg = 0x1111,
	.adc_cfg = 0x2222,
	.pwm_cfg = 0x3333,
	.sensor_cfg = 0x4444,
	.wd_cfg = 0x5555,
	.wd_cfg2 = 0x6666,
	.idrive_cfg = 0x7777,
	.idrive_pre_cfg = 0x8888,
	.tdrive_src_cfg = 0x9999,
	.tdrive_sink_cfg = 0xAAAA,
	.dt_cfg = 0xBBBB,
	.cp_cfg = 0xCCCC,
	.csamp_cfg = 0xDDDD,
	.csamp_cfg2 = 0xEEEE,
};

static void reset_for_api_test(void)
{
	edl7141_test_emul_reset();
	zassert_ok(edl7141_disable(dut), "failed to reset EN_DRV low");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "EN_DRV was not low after reset");
}

ZTEST(edl7141, test_safe_lifecycle)
{
	int ret;
	unsigned int transfers_before;

	zassert_true(device_is_ready(dut), "6EDL7141 device is not ready");

	/* POST_KERNEL init applies the optional DTS buck frequency while keeping
	 * EN_DRV inactive. Full probe/configure/enable remains explicit. */
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "automatic init enabled EN_DRV");
	zassert_equal(edl7141_test_emul_transfer_count(), 3,
		      "automatic init did not read/write/read SUPPLY_CFG");
	zassert_equal(edl7141_test_emul_read_count(), 2,
		      "automatic init did not read SUPPLY_CFG before and after the write");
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

	/* A valid probe checks DEVICE_ID and FAULT_ST and remains disabled. */
	reset_for_api_test();
	ret = edl7141_probe(dut);
	zassert_ok(ret, "valid probe failed");
	zassert_equal(edl7141_test_emul_read_count(), 2,
		      "probe did not read DEVICE_ID and FAULT_ST");
	zassert_equal(gpio_emul_output_get_dt(&en_gpio), 0,
		      "probe raised EN_DRV");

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
	k_timer_start(&update_timer, K_NO_WAIT, K_NO_WAIT);
	k_sleep(K_MSEC(1));
	zassert_equal(timer_update_ret, -EWOULDBLOCK,
			      "timer callback performed synchronous SPI update");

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

ZTEST_SUITE(edl7141, NULL, NULL, NULL, NULL, NULL);
