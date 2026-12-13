/*
 * ins_drv_ads124s18.h
 *
 * Driver interface for the ADS124S18 (24-bit, 18-input delta-sigma ADC with sequencer).
 *
 * Differences from the ADS124S08 driver that shape this API:
 *  - The register space is paged (page 0 = status/general, pages 1 to 24 = steps 0 to 23).
 *    All register access in this driver goes through the page-aware helpers below, and the
 *    driver tracks the current page in the shadow so PAGE_POINTER is only written when needed.
 *  - Measurement settings (inputs, gain, reference, filter, ...) live in a "step". The sequencer
 *    runs the enabled steps automatically (see ins_drv_ads124s18_configure_sequence).
 *  - The DRDY pin is not used (it is not wired on this board). Poll the DRDY bit of the STATUS
 *    header with ins_drv_ads124s18_read_conversion_data() instead.
 *  - Conversions are started and stopped through the CONVERSION_CTRL register, not by commands.
 *  - There is no on-demand self offset calibration command. Offset and gain calibration
 *    coefficients are plain per-step registers (see ins_drv_ads124s18_write_step_calibration).
 *    The old SFOCAL and RSSC settling delays are gone, use the per-step delay setting instead.
 *
 *  Author: S Tremblay
 */

#ifndef DRIVER_INS_DRV_ADS124S18_H_
#define DRIVER_INS_DRV_ADS124S18_H_

#include "ins_config.h"
#include <stdint.h>
#include <stdbool.h>

#include <com_typ_common.h>
#include "ins_drv_ads124s18_regs.h"

/* Number of bytes in one 24-bit conversion result */
#define ADS124S18_RAW_DATA_BYTES        3U

/*
 * Everything one step needs to run a measurement. Pass to ins_drv_ads124s18_configure_step().
 * Fields map 1:1 to the step page registers, see ins_drv_ads124s18_regs.h for the enums.
 */
typedef struct
{
    ADS124S18_input_mux_t           pos_pin;
    ADS124S18_input_mux_t           neg_pin;
    ADS124S18_pga_gain_t            gain;
    ADS124S18_reference_selection_t reference;
    ADS124S18_ref_buffer_t          refp_buffer;        /* disable for internal ref or AVDD-AVSS */
    ADS124S18_ref_buffer_t          refn_buffer;
    ADS124S18_filter_mode_t         filter_mode;
    ADS124S18_filter_osr_t          filter_osr;         /* OSR or data rate */
    ADS124S18_data_coding_t         coding;
    uint8_t                         num_conversions;    /* 1 to 32 per step */
    uint8_t                         delay;              /* extra start delay = delay^2 x tMOD, 0 to 127 */
} ADS124S18_step_config_t;

/*============================================================================*/
/* Initialization                                                             */
/*============================================================================*/

void ins_drv_ads124s18_cs_high(const ads124s18_hw_t *hw);
void ins_drv_ads124s18_reset_module(void);                      /* toggles the RESET pin / SPI reset pattern */
status_t ins_drv_ads124s18_init_device(const ads124s18_hw_t *hw); /* reset, check DEVICE_ID, load default shadow */

/*============================================================================*/
/* Register access (page aware)                                               */
/*============================================================================*/

/* Writes PAGE_POINTER and verifies PAGE_INDICATOR. Skips the write if the page is already selected. */
status_t ins_drv_ads124s18_select_page(const ads124s18_hw_t *hw, uint8_t page);

/* Selects the page first if needed, then does the two-frame read or the single-frame write */
status_t ins_drv_ads124s18_read_register(const ads124s18_hw_t *hw, uint8_t page, uint8_t address, uint8_t *value);
status_t ins_drv_ads124s18_write_register(const ads124s18_hw_t *hw, uint8_t page, uint8_t address, uint8_t value);

/*============================================================================*/
/* Shadow functions                                                           */
/*============================================================================*/

/* Access to the driver's shadow. Edit it with the helpers in the regs header, then call write_shadow(). */
ADS124S18_shadow_t *ins_drv_ads124s18_get_shadow(void);

void ins_drv_ads124s18_shadow_init_default(const ads124s18_hw_t *hw);
status_t ins_drv_ads124s18_write_shadow(const ads124s18_hw_t *hw);  /* general page, then every step page */
status_t ins_drv_ads124s18_read_shadow(const ads124s18_hw_t *hw);

/* Updates the register map CRC value for one page. Needs REG_MAP_CRC_EN set, see the regs header. */
status_t ins_drv_ads124s18_update_reg_map_crc(const ads124s18_hw_t *hw, uint8_t page);

/*============================================================================*/
/* Step configuration and calibration                                         */
/*============================================================================*/

status_t ins_drv_ads124s18_configure_step(const ads124s18_hw_t *hw, uint8_t step, const ADS124S18_step_config_t *config);

/* Offset is 24-bit two's complement, gain is 16-bit straight binary (4000h = 1.0) */
status_t ins_drv_ads124s18_write_step_calibration(const ads124s18_hw_t *hw, uint8_t step, int32_t offset, uint16_t gain);

/*============================================================================*/
/* ADC, STATUS header and sequencer configuration                             */
/*============================================================================*/

status_t ins_drv_ads124s18_configure_adc(const ads124s18_hw_t *hw, ADS124S18_internal_ref_value_t ref_value, ADS124S18_speed_mode_t speed_mode, ADS124S18_global_chop_t global_chop);

/* Turns the 2 byte STATUS header on or off. The driver switches its frame format with it. */
status_t ins_drv_ads124s18_set_status_header(const ads124s18_hw_t *hw, bool enable);

/* step_mask bit n enables step n (0 to 23). Writes SEQUENCER_CFG and SEQUENCE_STEP_EN_0 to 2. */
status_t ins_drv_ads124s18_configure_sequence(const ads124s18_hw_t *hw, ADS124S18_seq_mode_t mode, ADS124S18_stop_behavior_t stop_behavior, uint32_t step_mask);

/*============================================================================*/
/* Reading                                                                    */
/*============================================================================*/

/* Sequencer control */
status_t ins_drv_ads124s18_start_conversions(const ads124s18_hw_t *hw, uint8_t first_step);
status_t ins_drv_ads124s18_stop_conversions(const ads124s18_hw_t *hw);

/*
 * Reads one conversion data frame (NOP command). step_indicator and is_new are decoded from the
 * STATUS header and may be NULL, otherwise the STATUS header must be enabled. is_new is true only
 * the first time a result is read. Conversion data is not buffered beyond the latest result.
 */
status_t ins_drv_ads124s18_read_conversion_data(const ads124s18_hw_t *hw, uint8_t raw_data_buffer[ADS124S18_RAW_DATA_BYTES], uint8_t *step_indicator, bool *is_new);

/* Reads STATUS_MSB / STATUS_LSB, any of the out pointers may be NULL */
status_t ins_drv_ads124s18_read_status(const ads124s18_hw_t *hw, uint8_t *status_msb, uint8_t *status_lsb);

/* gpio = 0 to 7 (GPIOn), not an analog input number */
status_t ins_drv_ads124s18_read_gpio(const ads124s18_hw_t *hw, uint8_t gpio, bool *data);

#endif /* DRIVER_INS_DRV_ADS124S18_H_ */
