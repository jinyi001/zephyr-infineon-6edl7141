/* SPDX-License-Identifier: Apache-2.0 */

#ifndef EDL7141_TEST_EMUL_H_
#define EDL7141_TEST_EMUL_H_

#include <stdbool.h>
#include <stdint.h>

void edl7141_test_emul_reset(void);
void edl7141_test_emul_set_device_id(uint16_t value);
void edl7141_test_emul_set_fault_status(uint16_t value);
void edl7141_test_emul_set_supply_status(uint16_t value);
void edl7141_test_emul_fail_next(int error);
void edl7141_test_emul_set_readback_mismatch(uint8_t addr, bool enabled);
void edl7141_test_emul_set_readback_mismatch_mask(uint16_t mask);
unsigned int edl7141_test_emul_transfer_count(void);
unsigned int edl7141_test_emul_read_count(void);
unsigned int edl7141_test_emul_write_count(void);

#endif /* EDL7141_TEST_EMUL_H_ */
