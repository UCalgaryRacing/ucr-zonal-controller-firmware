/**
 * @file ins_drv_ads124s18_regs.h
 *
 * Holds the register definitions, addresses, bit masks, and helper functions for the ADS124S18 ADC
 * Used by the driver layer to read and write to the device registers
 *
 * All the register values are done in enumerations
 * Register masks are done as #defines
 *
 * Based on the datasheet for the ADS1x4S1x family (ADS114S14/S18, ADS124S14/S18), SBASB61,
 * August 2026 revision, register definitions can be found in section 8
 *
 * ADS124S18 = 24-bit, 18 analog input version
 *
 * IMPORTANT: this device is NOT register compatible with the ADS124S08 family.
 *  - The register space is PAGED. Page 0 holds status + general configuration. Pages 1 to 24
 *    hold one "step" configuration each (input mux, gain, reference, filter, IDACs, ...).
 *    Select a page by writing PAGE_POINTER (3Fh, present on every page).
 *  - Conversions are controlled by the sequencer (CONVERSION_CTRL / SEQUENCER_CFG registers).
 *    There are no WAKEUP / START / STOP / RDATA / calibration commands anymore.
 *  - Only three SPI commands exist: NOP (read conversion data), read register, write register.
 *
 *  author: Samuel Tremblay
 */

#ifndef INSTRUMENTATION_DRV_ADS124S18_REGS_H
#define INSTRUMENTATION_DRV_ADS124S18_REGS_H

#include <stdint.h>
#include <stdbool.h>

/*============================================================================*/
/* Commands                                                                   */
/*============================================================================*/

/*
 * SPI frame (byte 1, byte 2, optional CRC-IN byte 3 when SPI CRC is enabled)
 *
 *   NOP / read conversion data : 00h, 00h, (CRC = D7h)
 *   Read register              : 40h + address[5:0], don't care, (CRC)
 *   Write register             : 80h + address[5:0], register data, (CRC)
 *
 * A read register command is a two frame operation: the register data is returned in the
 * frame that follows the command frame, as: register data, 00h + address, 00h padding.
 * Reading an invalid address returns 00h data and FFh as the address indication byte.
 */
#define ADS124S18_NOP_COMMAND_BYTE_1 0x00U
#define ADS124S18_NOP_COMMAND_BYTE_2 0x00U
#define ADS124S18_NOP_COMMAND_CRC 0xD7U
#define ADS124S18_READ_REGISTER_COMMAND 0x40U
#define ADS124S18_WRITE_REGISTER_COMMAND 0x80U
#define ADS124S18_COMMAND_ADDRESS_MASK 0x3FU

/* Value written to RESET_CODE[7:0] (RESET register) for a software reset */
#define ADS124S18_RESET_CODE 0x5AU

/*
 * Reset by SPI input pattern (no register access needed):
 *  pattern 1: at least 1023 consecutive ones on SDI followed by one zero (3- or 4-wire SPI)
 *  pattern 2: at least 1024 consecutive ones on SDI, then take CS high (4-wire SPI only,
 *             use this one in a daisy chain)
 */
#define ADS124S18_SPI_RESET_PATTERN_ONES_BITS 1024U

/*============================================================================*/
/* Register pages                                                             */
/*============================================================================*/

#define ADS124S18_NUM_STEPS 24U

#define ADS124S18_PAGE_GENERAL 0x00U /* Status and general configuration page */
#define ADS124S18_PAGE_STEP_0 0x01U  /* Step 0 configuration page, step x is page x + 1 */
#define ADS124S18_PAGE_STEP(x) ((uint8_t)(ADS124S18_PAGE_STEP_0 + (uint8_t)(x)))

/* PAGE_POINTER / PAGE_INDICATOR live at the same address on every page */
#define ADS124S18_PAGE_INDICATOR_ADDRESS 0x3EU
#define ADS124S18_PAGE_POINTER_ADDRESS 0x3FU

/*============================================================================*/
/* Register Addresses - Status and General Configuration page (page 0)        */
/*============================================================================*/

/* ID registers */
#define ADS124S18_DEVICE_ID_ADDRESS 0x00U
#define ADS124S18_REVISION_ID_ADDRESS 0x01U

/* Status registers */
#define ADS124S18_STATUS_MSB_ADDRESS 0x02U
#define ADS124S18_STATUS_LSB_ADDRESS 0x03U
#define ADS124S18_SUPPLY_STATUS_ADDRESS 0x04U
#define ADS124S18_ADC_STATUS_ADDRESS 0x05U
#define ADS124S18_DIGITAL_STATUS_ADDRESS 0x06U
#define ADS124S18_COMP_ALERT_STATUS_ADDRESS 0x07U
#define ADS124S18_GPIO_DATA_INPUT_ADDRESS 0x08U
#define ADS124S18_SEQ_STATUS_ADDRESS 0x09U

/* Conversion control and reset */
#define ADS124S18_CONVERSION_CTRL_ADDRESS 0x0BU
#define ADS124S18_RESET_ADDRESS 0x0CU

/* General configuration (covered by the register map CRC: 10h to 1Fh) */
#define ADS124S18_ADC_CFG_ADDRESS 0x10U
#define ADS124S18_DIGITAL_CFG_ADDRESS 0x11U
#define ADS124S18_VBIAS_ADDRESS 0x12U
#define ADS124S18_GPIO_CFG0_ADDRESS 0x13U
#define ADS124S18_GPIO_CFG1_ADDRESS 0x14U
#define ADS124S18_GPIO_CFG2_ADDRESS 0x15U
#define ADS124S18_MONITOR_CFG_ADDRESS 0x16U
#define ADS124S18_SPARE_ADDRESS 0x18U

/* Sequencer configuration */
#define ADS124S18_SEQUENCER_CFG_ADDRESS 0x19U
#define ADS124S18_SEQUENCE_STEP_EN_0_ADDRESS 0x1AU
#define ADS124S18_SEQUENCE_STEP_EN_1_ADDRESS 0x1BU
#define ADS124S18_SEQUENCE_STEP_EN_2_ADDRESS 0x1CU

/* Register map CRC for this page */
#define ADS124S18_REG_MAP_CRC_ADDRESS 0x3DU

/* Range of registers covered by the general page register map CRC */
#define ADS124S18_GENERAL_CRC_FIRST_ADDRESS 0x10U
#define ADS124S18_GENERAL_CRC_LAST_ADDRESS 0x1FU

/*============================================================================*/
/* Register Addresses - Step Configuration pages (pages 1 to 24)              */
/* Every step page has the same layout, x = step number 0 to 23               */
/*============================================================================*/

#define ADS124S18_STEP_AINP_CFG_ADDRESS 0x00U
#define ADS124S18_STEP_AINN_CFG_ADDRESS 0x01U
#define ADS124S18_STEP_GAIN_REF_CFG_ADDRESS 0x02U
#define ADS124S18_STEP_DIGITAL_CFG_ADDRESS 0x03U
#define ADS124S18_STEP_FLTR_CFG_ADDRESS 0x04U
#define ADS124S18_STEP_DELAY_CFG_ADDRESS 0x05U
#define ADS124S18_STEP_OFFSET_CAL_MSB_ADDRESS 0x06U
#define ADS124S18_STEP_OFFSET_CAL_ISB_ADDRESS 0x07U
#define ADS124S18_STEP_OFFSET_CAL_LSB_ADDRESS 0x08U
#define ADS124S18_STEP_GAIN_CAL_MSB_ADDRESS 0x09U
#define ADS124S18_STEP_GAIN_CAL_LSB_ADDRESS 0x0AU
#define ADS124S18_STEP_SYSMON_CFG_ADDRESS 0x0BU
#define ADS124S18_STEP_IDAC_MAG_CFG_ADDRESS 0x0CU
#define ADS124S18_STEP_IDAC1_MUX_CFG_ADDRESS 0x0DU
#define ADS124S18_STEP_IDAC2_MUX_CFG_ADDRESS 0x0EU
#define ADS124S18_STEP_GPIO_DATA_OUT_ADDRESS 0x0FU
#define ADS124S18_STEP_COMP_HIGH_TH_MSB_ADDRESS 0x10U
#define ADS124S18_STEP_COMP_HIGH_TH_LSB_ADDRESS 0x11U
#define ADS124S18_STEP_COMP_LOW_TH_MSB_ADDRESS 0x12U
#define ADS124S18_STEP_COMP_LOW_TH_LSB_ADDRESS 0x13U
#define ADS124S18_STEP_COMP_CFG_ADDRESS 0x14U
#define ADS124S18_STEP_REG_MAP_CRC_ADDRESS 0x3DU

/* Registers 00h to 14h are covered by the step page register map CRC */
#define ADS124S18_STEP_CRC_FIRST_ADDRESS 0x00U
#define ADS124S18_STEP_CRC_LAST_ADDRESS 0x14U
#define ADS124S18_STEP_REG_COUNT 21U

/*============================================================================*/
/* Page 0: ID and status registers                                            */
/*============================================================================*/

/**
 * DEVICE_ID register
 *
 * bits [7:6] reserved, read 00b
 * bits [5:4] channel count
 * bits [3:0] device id
 */
typedef enum
{
    ADS124S18_CH_CNT_8_INPUTS = 2U,
    ADS124S18_CH_CNT_18_INPUTS = 3U
} ADS124S18_channel_count_t;

typedef enum
{
    ADS124S18_DEV_ID_16_BIT = 2U,
    ADS124S18_DEV_ID_24_BIT = 3U
} ADS124S18_dev_id_t;

#define ADS124S18_DEVICE_ID_CH_CNT_MASK 0x30U
#define ADS124S18_DEVICE_ID_CH_CNT_LOCATION 4U

#define ADS124S18_DEVICE_ID_DEV_ID_MASK 0x0FU
#define ADS124S18_DEVICE_ID_DEV_ID_LOCATION 0U

/* ADS124S18 = 24 bit, 18 input -> CH_CNT = 11b, DEV_ID = 0011b (derived from the field tables) */
#define ADS124S18_DEVICE_ID_EXPECTED 0x33U

/**
 * STATUS_MSB register
 *
 * Fault flags are active low (0 = fault occurred, 1 = no fault).
 * RESETn is cleared by writing 1b to it.
 *
 * bits [7:3] step indicator, step page used for the conversion currently available
 * bit 2 is SAD_FAULTn, any supply, ADC or digital fault flag is set
 * bit 1 is RESETn, a device reset occurred (cleared by writing 1b)
 * bit 0 is DRDY, conversion data is new (1) or was already read (0)
 */
#define ADS124S18_STATUS_STEP_INDICATOR_MASK 0xF8U
#define ADS124S18_STATUS_STEP_INDICATOR_LOCATION 3U

#define ADS124S18_STATUS_SAD_FAULTn_MASK 0x04U
#define ADS124S18_STATUS_SAD_FAULTn_LOCATION 2U

#define ADS124S18_STATUS_RESETn_MASK 0x02U
#define ADS124S18_STATUS_RESETn_LOCATION 1U

#define ADS124S18_STATUS_DRDY_MASK 0x01U
#define ADS124S18_STATUS_DRDY_LOCATION 0U

/**
 * STATUS_LSB register
 *
 * bits [7:4] conversion counter, rolls over at Fh
 * bits [3:2] reserved, read 11b
 * bit 1 is REG_WRITE_FAULTn, write to an invalid register address occurred
 * bit 0 is SPI_CRC_FAULTn, SPI CRC fault in the previous SPI frame
 */
#define ADS124S18_STATUS_CONV_COUNT_MASK 0xF0U
#define ADS124S18_STATUS_CONV_COUNT_LOCATION 4U

#define ADS124S18_STATUS_REG_WRITE_FAULTn_MASK 0x02U
#define ADS124S18_STATUS_REG_WRITE_FAULTn_LOCATION 1U

#define ADS124S18_STATUS_SPI_CRC_FAULTn_MASK 0x01U
#define ADS124S18_STATUS_SPI_CRC_FAULTn_LOCATION 0U

/**
 * SUPPLY_STATUS register (reset BFh)
 * bit 6 is AVDD_UVn, AVDD undervoltage flag (cleared by writing 1b)
 */
#define ADS124S18_SUPPLY_STATUS_AVDD_UVn_MASK 0x40U
#define ADS124S18_SUPPLY_STATUS_AVDD_UVn_LOCATION 6U

/**
 * ADC_STATUS register (reset FFh)
 * bit 7 is COMP_ALERTn, digital comparator alert (cleared by writing 1b)
 * bit 4 is REF_UVn, reference undervoltage flag (cleared by writing 1b)
 */
#define ADS124S18_ADC_STATUS_COMP_ALERTn_MASK 0x80U
#define ADS124S18_ADC_STATUS_COMP_ALERTn_LOCATION 7U

#define ADS124S18_ADC_STATUS_REF_UVn_MASK 0x10U
#define ADS124S18_ADC_STATUS_REF_UVn_LOCATION 4U

/**
 * DIGITAL_STATUS register (reset FFh)
 * bit 7 is MEM_FAULTn, internal memory fault (power cycle or reset the device)
 * bits [5:1] are CRC_FAULT_PAGE, first page with a register map CRC fault
 * bit 0 is REG_MAP_CRC_FAULTn, register map CRC fault (cleared by writing 1b)
 */
#define ADS124S18_DIGITAL_STATUS_MEM_FAULTn_MASK 0x80U
#define ADS124S18_DIGITAL_STATUS_MEM_FAULTn_LOCATION 7U

#define ADS124S18_DIGITAL_STATUS_CRC_FAULT_PAGE_MASK 0x3EU
#define ADS124S18_DIGITAL_STATUS_CRC_FAULT_PAGE_LOCATION 1U

#define ADS124S18_DIGITAL_STATUS_REG_MAP_CRC_FAULTn_MASK 0x01U
#define ADS124S18_DIGITAL_STATUS_REG_MAP_CRC_FAULTn_LOCATION 0U

/**
 * COMP_ALERT_STATUS register (reset FFh)
 * bits [4:0] are the step that tripped the comparator, 11111b when no alert
 */
#define ADS124S18_COMP_ALERT_STEP_INDICATOR_MASK 0x1FU
#define ADS124S18_COMP_ALERT_STEP_INDICATOR_LOCATION 0U

/**
 * GPIO_DATA_INPUT register (read only)
 * bit n is the read back value of GPIOn
 */
#define ADS124S18_GPIO_DATA_INPUT_MASK(n) ((uint8_t)(1U << (n)))

/**
 * SEQ_STATUS register
 * bit 7 is SEQ_ACTIVE, conversions are ongoing
 * bits [6:3] are SEQ_COUNT, sequence run counter (only used when SEQ_MODE = 11b)
 */
#define ADS124S18_SEQ_STATUS_ACTIVE_MASK 0x80U
#define ADS124S18_SEQ_STATUS_ACTIVE_LOCATION 7U

#define ADS124S18_SEQ_STATUS_SEQ_COUNT_MASK 0x78U
#define ADS124S18_SEQ_STATUS_SEQ_COUNT_LOCATION 3U

/*============================================================================*/
/* Page 0: Conversion control and reset registers                             */
/*============================================================================*/

/**
 * CONVERSION_CTRL register
 *
 * bit 7 is START, write 1b to start/restart conversions (self clearing)
 * bits [6:2] are STEP_INIT, the first step that is executed (0 to 23)
 *            values 24 to 31 do not start any conversions
 * bit 0 is STOP, write 1b to stop conversions, behaviour set by STOP_BEHAVIOR
 *
 * Writing 1b to both START and STOP has no effect
 */
#define ADS124S18_CONVERSION_CTRL_START_MASK 0x80U
#define ADS124S18_CONVERSION_CTRL_START_LOCATION 7U

#define ADS124S18_CONVERSION_CTRL_STEP_INIT_MASK 0x7CU
#define ADS124S18_CONVERSION_CTRL_STEP_INIT_LOCATION 2U

#define ADS124S18_CONVERSION_CTRL_STOP_MASK 0x01U
#define ADS124S18_CONVERSION_CTRL_STOP_LOCATION 0U

/*============================================================================*/
/* Page 0: General configuration registers                                    */
/*============================================================================*/

/**
 * ADC_CFG register
 *
 * bit 7 reserved
 * bit 6 is the internal reference value
 * bit 5 is the clock source
 * bit 4 is global chop enable
 * bits [3:2] are the speed mode
 * bit 1 is the standby mode enable
 * bit 0 is the power down enable
 */
typedef enum
{
    ADS124S18_INTERNAL_REF_1_25V = 0U,
    ADS124S18_INTERNAL_REF_2_5V = 1U
} ADS124S18_internal_ref_value_t;

typedef enum
{
    ADS124S18_CLK_INTERNAL = 0U,
    ADS124S18_CLK_EXTERNAL = 1U
} ADS124S18_clock_source_t;

typedef enum
{
    ADS124S18_GLOBAL_CHOP_DISABLED = 0U,
    ADS124S18_GLOBAL_CHOP_ENABLED = 1U
} ADS124S18_global_chop_t;

/* fMOD values below are as stated in the datasheet for fCLK = 4.096MHz */
typedef enum
{
    ADS124S18_SPEED_MODE_0 = 0U, /* fMOD = 32kHz   */
    ADS124S18_SPEED_MODE_1 = 1U, /* fMOD = 256kHz  */
    ADS124S18_SPEED_MODE_2 = 2U, /* fMOD = 512kHz  */
    ADS124S18_SPEED_MODE_3 = 3U  /* fMOD = 1024kHz */
} ADS124S18_speed_mode_t;

typedef enum
{
    ADS124S18_STBY_MODE_IDLE = 0U,    /* device stays fully powered when conversions stop */
    ADS124S18_STBY_MODE_STANDBY = 1U  /* device enters low power standby when conversions stop */
} ADS124S18_standby_mode_t;

typedef enum
{
    ADS124S18_ACTIVE_MODE = 0U,
    ADS124S18_POWER_DOWN_MODE = 1U
} ADS124S18_power_down_t;

#define ADS124S18_ADC_CFG_REF_VAL_MASK 0x40U
#define ADS124S18_ADC_CFG_REF_VAL_LOCATION 6U

#define ADS124S18_ADC_CFG_CLK_SEL_MASK 0x20U
#define ADS124S18_ADC_CFG_CLK_SEL_LOCATION 5U

#define ADS124S18_ADC_CFG_GC_EN_MASK 0x10U
#define ADS124S18_ADC_CFG_GC_EN_LOCATION 4U

#define ADS124S18_ADC_CFG_SPEED_MODE_MASK 0x0CU
#define ADS124S18_ADC_CFG_SPEED_MODE_LOCATION 2U

#define ADS124S18_ADC_CFG_STBY_MODE_MASK 0x02U
#define ADS124S18_ADC_CFG_STBY_MODE_LOCATION 1U

#define ADS124S18_ADC_CFG_PWDN_MASK 0x01U
#define ADS124S18_ADC_CFG_PWDN_LOCATION 0U

/**
 * DIGITAL_CFG register
 *
 * bits [7:3] spare, no effect
 * bit 2 is the STATUS header enable (2 extra bytes at the start of every SPI frame)
 * bit 1 is the SDO/DRDY mode
 * bit 0 is the continuous read enable (4-wire SPI, not for daisy chain)
 */
typedef enum
{
    ADS124S18_STATUS_HEADER_DISABLED = 0U,
    ADS124S18_STATUS_HEADER_ENABLED = 1U
} ADS124S18_status_header_t;

typedef enum
{
    ADS124S18_SDO_MODE_DATA_OUT_ONLY = 0U, /* use this when daisy chaining */
    ADS124S18_SDO_MODE_DATA_OUT_AND_DRDY = 1U
} ADS124S18_sdo_mode_t;

typedef enum
{
    ADS124S18_CONT_READ_DISABLED = 0U,
    ADS124S18_CONT_READ_ENABLED = 1U
} ADS124S18_continuous_read_t;

#define ADS124S18_DIGITAL_CFG_STATUS_EN_MASK 0x04U
#define ADS124S18_DIGITAL_CFG_STATUS_EN_LOCATION 2U

#define ADS124S18_DIGITAL_CFG_SDO_MODE_MASK 0x02U
#define ADS124S18_DIGITAL_CFG_SDO_MODE_LOCATION 1U

#define ADS124S18_DIGITAL_CFG_CONT_READ_EN_MASK 0x01U
#define ADS124S18_DIGITAL_CFG_CONT_READ_EN_LOCATION 0U

/**
 * VBIAS register
 *
 * bit n enables the bias voltage on AINn, n = 0 to 7
 * (the bias level is no longer selectable and AINCOM no longer exists)
 */
typedef enum
{
    ADS124S18_VBIAS_DISCONNECTED = 0U,
    ADS124S18_VBIAS_CONNECTED = 1U
} ADS124S18_vbias_connection_t;

#define ADS124S18_VBIAS_AIN_MASK(n) ((uint8_t)(1U << (n)))

/**
 * GPIO configuration registers
 *
 * GPIO_CFG0 holds GPIO3 to GPIO0, GPIO_CFG1 holds GPIO7 to GPIO4
 * Each GPIO has a 2-bit field, GPIO(n) is at bits [2n+1:2n] of the register
 * Pins are shared with the analog inputs, see ADS124S18_gpio_pin_ain_t
 *
 * GPIO6 and GPIO7 also double as REFP1 and REFN1, keep them at ADS124S18_GPIO_ANALOG
 * when REFP1/REFN1 is used as the reference
 */
typedef enum
{
    ADS124S18_GPIO_ANALOG = 0U,         /* analog input (or reference input on GPIO6 and GPIO7) */
    ADS124S18_GPIO_DIGITAL_INPUT = 1U,
    ADS124S18_GPIO_PUSH_PULL_OUTPUT = 2U,
    ADS124S18_GPIO_OPEN_DRAIN_OUTPUT = 3U
} ADS124S18_gpio_configuration_t;

/* GPIO index (0 to 3) inside one GPIO_CFGx register */
#define ADS124S18_GPIO_CFG_MASK(n) ((uint8_t)(0x03U << (2U * (n))))
#define ADS124S18_GPIO_CFG_LOCATION(n) ((uint8_t)(2U * (n)))

/**
 * GPIO_CFG2 register
 *
 * bit 4 is the comparator alert mask
 * bit 3 is the FAULT pin behaviour
 * bit 2 is the ALERT pin polarity
 * bit 1 is the GPIO4 data source
 * bit 0 is the GPIO3 data source
 */
typedef enum
{
    ADS124S18_COMP_ALERT_TRIGGERS_SAD_FAULT = 0U,
    ADS124S18_COMP_ALERT_MASKED_FROM_SAD_FAULT = 1U
} ADS124S18_comp_alert_mask_t;

typedef enum
{
    ADS124S18_FAULT_PIN_STATIC = 0U,
    ADS124S18_FAULT_PIN_HEART_BEAT = 1U /* fMOD / 256 square wave while there is no fault */
} ADS124S18_fault_pin_behavior_t;

typedef enum
{
    ADS124S18_ALERT_PIN_ACTIVE_LOW = 0U,
    ADS124S18_ALERT_PIN_ACTIVE_HIGH = 1U
} ADS124S18_alert_pin_polarity_t;

typedef enum
{
    ADS124S18_GPIO_SRC_DATA_BIT = 0U, /* pin driven from STEPx_GPIOn_DAT_OUT */
    ADS124S18_GPIO_SRC_FLAG = 1U      /* GPIO3: COMP_ALERTn flag (ALERT), GPIO4: SAD_FAULTn flag (FAULT) */
} ADS124S18_gpio_source_t;

#define ADS124S18_GPIO_CFG2_COMP_ALERT_MASK_MASK 0x10U
#define ADS124S18_GPIO_CFG2_COMP_ALERT_MASK_LOCATION 4U

#define ADS124S18_GPIO_CFG2_FAULT_PIN_BEHAVIOR_MASK 0x08U
#define ADS124S18_GPIO_CFG2_FAULT_PIN_BEHAVIOR_LOCATION 3U

#define ADS124S18_GPIO_CFG2_ALERT_PIN_POL_MASK 0x04U
#define ADS124S18_GPIO_CFG2_ALERT_PIN_POL_LOCATION 2U

#define ADS124S18_GPIO_CFG2_GPIO4_SRC_MASK 0x02U
#define ADS124S18_GPIO_CFG2_GPIO4_SRC_LOCATION 1U

#define ADS124S18_GPIO_CFG2_GPIO3_SRC_MASK 0x01U
#define ADS124S18_GPIO_CFG2_GPIO3_SRC_LOCATION 0U

/**
 * MONITOR_CFG register (reset 04h)
 *
 * bit 3 is the reference undervoltage monitor enable
 * bit 2 is the reference undervoltage threshold
 * bit 1 is the register map CRC enable
 * bit 0 is the SPI CRC enable
 * bit 4 is reserved, always write 0
 */
typedef enum
{
    ADS124S18_REF_UV_MONITOR_DISABLED = 0U,
    ADS124S18_REF_UV_MONITOR_ENABLED = 1U
} ADS124S18_ref_uv_enable_t;

typedef enum
{
    ADS124S18_REF_UV_THRESHOLD_550MV = 0U,
    ADS124S18_REF_UV_THRESHOLD_1V = 1U
} ADS124S18_ref_uv_threshold_t;

typedef enum
{
    ADS124S18_REG_MAP_CRC_DISABLED = 0U,
    ADS124S18_REG_MAP_CRC_ENABLED = 1U
} ADS124S18_reg_map_crc_enable_t;

typedef enum
{
    ADS124S18_SPI_CRC_DISABLED = 0U,
    ADS124S18_SPI_CRC_ENABLED = 1U
} ADS124S18_spi_crc_enable_t;

#define ADS124S18_MONITOR_CFG_REF_UV_EN_MASK 0x08U
#define ADS124S18_MONITOR_CFG_REF_UV_EN_LOCATION 3U

#define ADS124S18_MONITOR_CFG_REF_UV_SEL_MASK 0x04U
#define ADS124S18_MONITOR_CFG_REF_UV_SEL_LOCATION 2U

#define ADS124S18_MONITOR_CFG_REG_MAP_CRC_EN_MASK 0x02U
#define ADS124S18_MONITOR_CFG_REG_MAP_CRC_EN_LOCATION 1U

#define ADS124S18_MONITOR_CFG_SPI_CRC_EN_MASK 0x01U
#define ADS124S18_MONITOR_CFG_SPI_CRC_EN_LOCATION 0U

/**
 * SEQUENCER_CFG register (reset 50h)
 *
 * bits [7:6] are the sequencer mode
 * bits [5:4] are the stop behaviour
 * bits [1:0] reserved, always write 00b
 *
 * Writing this register resets the step indicator, conversion counter and sequence counter
 */
typedef enum
{
    ADS124S18_SEQ_MODE_SINGLE_STEP_ONCE = 0U,   /* run STEP_INIT step once, STEPx_NUM_CONV conversions */
    ADS124S18_SEQ_MODE_SINGLE_STEP_CONTINUOUS = 1U, /* convert STEP_INIT step continuously */
    ADS124S18_SEQ_MODE_SEQUENCE_ONCE = 2U,       /* run all enabled steps from STEP_INIT to 23 once */
    ADS124S18_SEQ_MODE_SEQUENCE_CONTINUOUS = 3U  /* repeat all enabled steps from STEP_INIT */
} ADS124S18_seq_mode_t;

typedef enum
{
    ADS124S18_STOP_IMMEDIATELY = 0U,
    ADS124S18_STOP_AFTER_CONVERSION = 1U,
    ADS124S18_STOP_AFTER_STEP = 2U,
    ADS124S18_STOP_AFTER_SEQUENCE = 3U
} ADS124S18_stop_behavior_t;

#define ADS124S18_SEQUENCER_CFG_SEQ_MODE_MASK 0xC0U
#define ADS124S18_SEQUENCER_CFG_SEQ_MODE_LOCATION 6U

#define ADS124S18_SEQUENCER_CFG_STOP_BEHAVIOR_MASK 0x30U
#define ADS124S18_SEQUENCER_CFG_STOP_BEHAVIOR_LOCATION 4U

/**
 * SEQUENCE_STEP_EN_0/1/2 registers
 *
 * Step n enable bit is bit (n % 8) of SEQUENCE_STEP_EN_(n / 8)
 */
typedef enum
{
    ADS124S18_STEP_DISABLED = 0U,
    ADS124S18_STEP_ENABLED = 1U
} ADS124S18_step_enable_t;

#define ADS124S18_STEP_EN_MASK(step) ((uint8_t)(1U << ((step) % 8U)))
#define ADS124S18_STEP_EN_REG_INDEX(step) ((uint8_t)((step) / 8U))

/*============================================================================*/
/* Step configuration pages (pages 1 to 24)                                   */
/*============================================================================*/

/**
 * STEPx_AINP_CFG and STEPx_AINN_CFG registers
 *
 * bits [4:0] select the input. Both fields use the same encoding.
 * AIN8 to AIN17 only exist on the ADS124S18.
 * These bits are ignored if a system monitor is selected (STEPx_SYS_MON != 0)
 */
typedef enum
{
    ADS124S18_AIN0 = 0U,
    ADS124S18_AIN1 = 1U,
    ADS124S18_AIN2 = 2U,
    ADS124S18_AIN3 = 3U,
    ADS124S18_AIN4 = 4U,
    ADS124S18_AIN5 = 5U,
    ADS124S18_AIN6 = 6U,
    ADS124S18_AIN7 = 7U,
    ADS124S18_AIN8 = 8U,
    ADS124S18_AIN9 = 9U,
    ADS124S18_AIN10 = 10U,
    ADS124S18_AIN11 = 11U,
    ADS124S18_AIN12 = 12U,
    ADS124S18_AIN13 = 13U,
    ADS124S18_AIN14 = 14U,
    ADS124S18_AIN15 = 15U,
    ADS124S18_AIN16 = 16U,
    ADS124S18_AIN17 = 17U,
    ADS124S18_AVSS = 18U, /* 12h, also the reset value. 12h to 1Eh all select AVSS */
    ADS124S18_AIN_OPEN = 31U
} ADS124S18_input_mux_t;

/* Pin each GPIO shares with an analog input */
typedef enum
{
    ADS124S18_GPIO0_AIN = ADS124S18_AIN8,
    ADS124S18_GPIO1_AIN = ADS124S18_AIN9,
    ADS124S18_GPIO2_AIN = ADS124S18_AIN10,
    ADS124S18_GPIO3_AIN = ADS124S18_AIN11,  /* also ALERT output */
    ADS124S18_GPIO4_AIN = ADS124S18_AIN12,  /* also FAULT output */
    ADS124S18_GPIO5_AIN = ADS124S18_AIN15,
    ADS124S18_GPIO6_AIN = ADS124S18_AIN16,  /* also REFP1 */
    ADS124S18_GPIO7_AIN = ADS124S18_AIN17   /* also REFN1 */
} ADS124S18_gpio_pin_ain_t;

#define ADS124S18_STEP_AINP_MASK 0x1FU
#define ADS124S18_STEP_AINP_LOCATION 0U

#define ADS124S18_STEP_AINN_MASK 0x1FU
#define ADS124S18_STEP_AINN_LOCATION 0U

/**
 * STEPx_GAIN_REF_CFG register (reset 01h)
 *
 * bit 7 is the positive reference buffer enable
 * bit 6 is the negative reference buffer enable
 * bits [5:4] are the reference selection
 * bits [3:0] are the PGA gain
 *
 * Disable the reference buffers when the internal reference or AVDD-AVSS is selected
 */
typedef enum
{
    ADS124S18_REF_BUF_DISABLED = 0U,
    ADS124S18_REF_BUF_ENABLED = 1U
} ADS124S18_ref_buffer_t;

typedef enum
{
    ADS124S18_REF_INTERNAL = 0U,
    ADS124S18_REF_EXTERNAL_0 = 1U, /* REFP0, REFN0 (AIN14, AIN13) */
    ADS124S18_REF_EXTERNAL_1 = 2U, /* REFP1, REFN1 (AIN16, AIN17) */
    ADS124S18_REF_AVDD_AVSS = 3U
} ADS124S18_reference_selection_t;

typedef enum
{
    ADS124S18_PGA_GAIN_0_5 = 0U,
    ADS124S18_PGA_GAIN_1 = 1U,
    ADS124S18_PGA_GAIN_2 = 2U,
    ADS124S18_PGA_GAIN_4 = 3U,
    ADS124S18_PGA_GAIN_5 = 4U,
    ADS124S18_PGA_GAIN_8 = 5U,
    ADS124S18_PGA_GAIN_10 = 6U,
    ADS124S18_PGA_GAIN_16 = 7U,
    ADS124S18_PGA_GAIN_20 = 8U,
    ADS124S18_PGA_GAIN_32 = 9U,
    ADS124S18_PGA_GAIN_50 = 10U,
    ADS124S18_PGA_GAIN_64 = 11U,
    ADS124S18_PGA_GAIN_100 = 12U,
    ADS124S18_PGA_GAIN_128 = 13U,
    ADS124S18_PGA_GAIN_200 = 14U,
    ADS124S18_PGA_GAIN_256 = 15U
} ADS124S18_pga_gain_t;

#define ADS124S18_STEP_REFP_BUF_EN_MASK 0x80U
#define ADS124S18_STEP_REFP_BUF_EN_LOCATION 7U

#define ADS124S18_STEP_REFN_BUF_EN_MASK 0x40U
#define ADS124S18_STEP_REFN_BUF_EN_LOCATION 6U

#define ADS124S18_STEP_REF_SEL_MASK 0x30U
#define ADS124S18_STEP_REF_SEL_LOCATION 4U

#define ADS124S18_STEP_GAIN_MASK 0x0FU
#define ADS124S18_STEP_GAIN_LOCATION 0U

/**
 * STEPx_DIGITAL_CFG register
 *
 * bits [7:6] spare, no effect
 * bit 5 is the conversion data coding
 * bits [4:0] are the number of conversions - 1 (1 to 32), ignored when SEQ_MODE = 01b
 */
typedef enum
{
    ADS124S18_CODING_TWOS_COMPLEMENT = 0U,
    ADS124S18_CODING_UNIPOLAR_STRAIGHT_BINARY = 1U
} ADS124S18_data_coding_t;

#define ADS124S18_STEP_CODING_MASK 0x20U
#define ADS124S18_STEP_CODING_LOCATION 5U

#define ADS124S18_STEP_NUM_CONV_MASK 0x1FU
#define ADS124S18_STEP_NUM_CONV_LOCATION 0U

/**
 * STEPx_FLTR_CFG register (reset 01h)
 *
 * bits [7:6] spare, no effect
 * bit 5 is the first stage filter type
 * bits [4:0] are the OSR / data rate selection, fDATA = fMOD / OSR where an OSR is given.
 * Where a data rate is given it is valid for fCLK = 4.096MHz and scales with the clock.
 * 20SPS and 25SPS give 50Hz/60Hz rejection with single cycle settling.
 */
typedef enum
{
    ADS124S18_FILTER_SINC4 = 0U,
    ADS124S18_FILTER_SINC3 = 1U
} ADS124S18_filter_mode_t;

typedef enum
{
    /* Sincx (sinc3 or sinc4 as selected by STEPx_FLTR_MODE) */
    ADS124S18_OSR_8 = 0U,
    ADS124S18_OSR_16 = 1U,
    ADS124S18_OSR_24 = 2U,
    ADS124S18_OSR_32 = 3U,
    ADS124S18_OSR_64 = 4U,
    ADS124S18_OSR_128 = 5U,
    ADS124S18_OSR_256 = 6U,
    ADS124S18_OSR_512 = 7U,
    ADS124S18_OSR_640 = 8U,
    ADS124S18_OSR_1024 = 9U,
    ADS124S18_OSR_2048 = 10U,
    ADS124S18_OSR_4096 = 11U,
    ADS124S18_OSR_8192 = 12U,
    ADS124S18_DATA_RATE_60_SPS = 13U,
    ADS124S18_DATA_RATE_50_SPS = 14U,
    ADS124S18_DATA_RATE_16_7_SPS = 15U,
    ADS124S18_DATA_RATE_10_SPS = 16U,

    /* Sinc4 (OSR = 32) + Sinc1 */
    ADS124S18_SINC4_SINC1_OSR_64 = 17U,
    ADS124S18_SINC4_SINC1_OSR_128 = 18U,
    ADS124S18_SINC4_SINC1_OSR_256 = 19U,
    ADS124S18_SINC4_SINC1_OSR_512 = 20U,
    ADS124S18_SINC4_SINC1_OSR_640 = 21U,
    ADS124S18_SINC4_SINC1_OSR_1024 = 22U,
    ADS124S18_SINC4_SINC1_OSR_2048 = 23U,
    ADS124S18_SINC4_SINC1_OSR_4096 = 24U,
    ADS124S18_SINC4_SINC1_OSR_8192 = 25U,
    ADS124S18_SINC4_SINC1_DATA_RATE_60_SPS = 26U,
    ADS124S18_SINC4_SINC1_DATA_RATE_50_SPS = 27U,
    ADS124S18_SINC4_SINC1_DATA_RATE_16_7_SPS = 28U,
    ADS124S18_SINC4_SINC1_DATA_RATE_10_SPS = 29U,

    /* FIR */
    ADS124S18_FIR_DATA_RATE_25_SPS = 30U,
    ADS124S18_FIR_DATA_RATE_20_SPS = 31U
} ADS124S18_filter_osr_t;

#define ADS124S18_STEP_FLTR_MODE_MASK 0x20U
#define ADS124S18_STEP_FLTR_MODE_LOCATION 5U

#define ADS124S18_STEP_FLTR_OSR_MASK 0x1FU
#define ADS124S18_STEP_FLTR_OSR_LOCATION 0U

/**
 * STEPx_DELAY_CFG register
 *
 * bits [6:0] are n, extra conversion start delay = n^2 x tMOD (n = 0 adds nothing)
 */
#define ADS124S18_STEP_DELAY_MASK 0x7FU
#define ADS124S18_STEP_DELAY_LOCATION 0U

/**
 * Calibration registers
 *
 * Offset calibration is 24 bits, two's complement, MSB at 06h, LSB at 08h
 * (for 16 bit versions the lower byte must be 00h, not an issue on the ADS124S18)
 * Gain calibration is 16 bits, straight binary, MSB at 09h, LSB at 0Ah
 * The device multiplies the conversion data by GAIN_CAL / 4000h
 * Calibration values are ignored when a system monitor is selected
 */
#define ADS124S18_STEP_GAIN_CAL_DEFAULT 0x4000U /* 1.0 */

/**
 * STEPx_SYSMON_CFG register
 *
 * bits [5:4] are the burnout current source/sink
 * bits [2:0] are the system monitor selection
 * bits [7:6] reserved, bit 3 reserved (always write 0)
 *
 * Do not use burnout currents while global chop is enabled
 */
typedef enum
{
    ADS124S18_BURNOUT_DISABLED = 0U,
    ADS124S18_BURNOUT_0_2UA = 1U,
    ADS124S18_BURNOUT_1UA = 2U,
    ADS124S18_BURNOUT_10UA = 3U
} ADS124S18_burnout_t;

typedef enum
{
    ADS124S18_SYS_MON_DISABLED = 0U,
    ADS124S18_SYS_MON_MID_SUPPLY_SHORT = 1U,  /* PGA inputs shorted to (AVDD + AVSS) / 2 */
    ADS124S18_SYS_MON_TEMP_SENSOR = 2U,
    ADS124S18_SYS_MON_VREF0_DIV_8 = 3U,       /* (VREFP0 - VREFN0) / 8 */
    ADS124S18_SYS_MON_VREF1_DIV_8 = 4U,       /* (VREFP1 - VREFN1) / 8 */
    ADS124S18_SYS_MON_AVDD_AVSS_DIV_8 = 5U,
    ADS124S18_SYS_MON_IOVDD_DGND_DIV_8 = 6U,
    ADS124S18_SYS_MON_VDLDO_DIV_4 = 7U
} ADS124S18_system_monitor_t;

#define ADS124S18_STEP_BOCS_MASK 0x30U
#define ADS124S18_STEP_BOCS_LOCATION 4U

#define ADS124S18_STEP_SYS_MON_MASK 0x07U
#define ADS124S18_STEP_SYS_MON_LOCATION 0U

/**
 * STEPx_IDAC_MAG_CFG register
 *
 * bits [7:4] are the IDAC2 magnitude
 * bits [3:0] are the IDAC1 magnitude
 * magnitude is a multiple of IUNIT (1uA or 10uA, set by STEPx_IUNIT)
 * 1100b to 1111b also give 100x IUNIT
 */
typedef enum
{
    ADS124S18_IDAC_OFF = 0U,
    ADS124S18_IDAC_1X_IUNIT = 1U,
    ADS124S18_IDAC_10X_IUNIT = 2U,
    ADS124S18_IDAC_20X_IUNIT = 3U,
    ADS124S18_IDAC_30X_IUNIT = 4U,
    ADS124S18_IDAC_40X_IUNIT = 5U,
    ADS124S18_IDAC_50X_IUNIT = 6U,
    ADS124S18_IDAC_60X_IUNIT = 7U,
    ADS124S18_IDAC_70X_IUNIT = 8U,
    ADS124S18_IDAC_80X_IUNIT = 9U,
    ADS124S18_IDAC_90X_IUNIT = 10U,
    ADS124S18_IDAC_100X_IUNIT = 11U
} ADS124S18_idac_magnitude_t;

#define ADS124S18_STEP_I2MAG_MASK 0xF0U
#define ADS124S18_STEP_I2MAG_LOCATION 4U

#define ADS124S18_STEP_I1MAG_MASK 0x0FU
#define ADS124S18_STEP_I1MAG_LOCATION 0U

/**
 * STEPx_IDAC1_MUX_CFG and STEPx_IDAC2_MUX_CFG registers (reset 1Fh)
 *
 * IDAC1 mux: bit 7 is IUNIT, bits [4:0] are the output pin
 * IDAC2 mux: bits [4:0] are the output pin
 * Pin encoding is the same as the input mux for AIN0 to AIN17, 12h to 1Fh = disconnected
 */
typedef enum
{
    ADS124S18_IUNIT_1UA = 0U,
    ADS124S18_IUNIT_10UA = 1U
} ADS124S18_idac_unit_t;

#define ADS124S18_IDAC_OUTPUT_DISCONNECTED 31U /* 1Fh, reset value */

#define ADS124S18_STEP_IUNIT_MASK 0x80U
#define ADS124S18_STEP_IUNIT_LOCATION 7U

#define ADS124S18_STEP_I1MUX_MASK 0x1FU
#define ADS124S18_STEP_I1MUX_LOCATION 0U

#define ADS124S18_STEP_I2MUX_MASK 0x1FU
#define ADS124S18_STEP_I2MUX_LOCATION 0U

/**
 * STEPx_GPIO_DATA_OUT register
 *
 * bit n is the output level of GPIOn (when configured as an output), set per step
 * GPIO3 and GPIO4 bits have no effect when their source is the ALERT / FAULT flag
 */
typedef enum
{
    ADS124S18_GPIO_LOW = 0U,
    ADS124S18_GPIO_HIGH = 1U
} ADS124S18_gpio_value_t;

#define ADS124S18_STEP_GPIO_DAT_OUT_MASK(n) ((uint8_t)(1U << (n)))

/**
 * STEPx_COMP_CFG register
 *
 * Comparator thresholds are 16 bit, MSB at 10h/12h, LSB at 11h/13h, coded like the step data
 * (STEPx_CODING).
 *
 * bits [3:2] are the number of consecutive out-of-range conversions before an alert
 * bit 1 is the high threshold enable
 * bit 0 is the low threshold enable
 */
typedef enum
{
    ADS124S18_COMP_ALERT_AFTER_1 = 0U,
    ADS124S18_COMP_ALERT_AFTER_2 = 1U,
    ADS124S18_COMP_ALERT_AFTER_4 = 2U,
    ADS124S18_COMP_ALERT_AFTER_8 = 3U
} ADS124S18_comp_num_t;

typedef enum
{
    ADS124S18_COMP_THRESHOLD_DISABLED = 0U,
    ADS124S18_COMP_THRESHOLD_ENABLED = 1U
} ADS124S18_comp_threshold_enable_t;

#define ADS124S18_STEP_COMP_NUM_MASK 0x0CU
#define ADS124S18_STEP_COMP_NUM_LOCATION 2U

#define ADS124S18_STEP_COMP_HIGH_TH_EN_MASK 0x02U
#define ADS124S18_STEP_COMP_HIGH_TH_EN_LOCATION 1U

#define ADS124S18_STEP_COMP_LOW_TH_EN_MASK 0x01U
#define ADS124S18_STEP_COMP_LOW_TH_EN_LOCATION 0U

/*============================================================================*/
/* Shadow Registers                                                           */
/*============================================================================*/

/*
 Shadow registers of ADS124S18
 Any changes to a register must be reflected in the shadow register
 to ensure that the MCU can know the status of the device

 The device has one general page and 24 step pages. Each step page has the same layout
 so the step page struct is reused 24 times. The current page is tracked so the driver
 only writes PAGE_POINTER when it actually has to change page.

 Each register is 8-bits. The step page struct is laid out in register address order
 (00h to 14h) so that it can be used for the register map CRC.
*/

/* Status and general configuration page (page 0) */
typedef struct
{
    /* ID registers, read only */
    uint8_t device_id;               /* 00h */
    uint8_t revision_id;             /* 01h */

    /* Status registers, read only except for the write-1-to-clear flags */
    uint8_t status_msb;              /* 02h */
    uint8_t status_lsb;              /* 03h */
    uint8_t supply_status;           /* 04h */
    uint8_t adc_status;              /* 05h */
    uint8_t digital_status;          /* 06h */
    uint8_t comp_alert_status;       /* 07h */
    uint8_t gpio_data_input;         /* 08h */
    uint8_t seq_status;              /* 09h */

    /* Conversion control, START bit is self clearing so START/STOP are never shadowed */
    uint8_t conversion_ctrl;         /* 0Bh */

    /* General configuration, registers 10h to 1Fh are covered by the register map CRC */
    uint8_t adc_cfg;                 /* 10h */
    uint8_t digital_cfg;             /* 11h */
    uint8_t vbias;                   /* 12h */
    uint8_t gpio_cfg0;               /* 13h, GPIO3 to GPIO0 */
    uint8_t gpio_cfg1;               /* 14h, GPIO7 to GPIO4 */
    uint8_t gpio_cfg2;               /* 15h */
    uint8_t monitor_cfg;             /* 16h */
    uint8_t spare;                   /* 18h */

    /* Sequencer */
    uint8_t sequencer_cfg;           /* 19h */
    uint8_t sequence_step_en[3];     /* 1Ah to 1Ch, step n is bit (n % 8) of [n / 8] */

    uint8_t reg_map_crc;             /* 3Dh */
} ADS124S18_general_shadow_t;

/* Step configuration page (one per step, x = 0 to 23) */
typedef struct
{
    uint8_t ainp_cfg;                /* 00h  positive input */
    uint8_t ainn_cfg;                /* 01h  negative input */
    uint8_t gain_ref_cfg;            /* 02h  reference buffers, reference select, gain */
    uint8_t digital_cfg;             /* 03h  coding, number of conversions */
    uint8_t fltr_cfg;                /* 04h  filter type, OSR / data rate */
    uint8_t delay_cfg;               /* 05h  conversion start delay */
    uint8_t offset_cal_msb;          /* 06h  offset cal [23:16] */
    uint8_t offset_cal_isb;          /* 07h  offset cal [15:8]  */
    uint8_t offset_cal_lsb;          /* 08h  offset cal [7:0]   */
    uint8_t gain_cal_msb;            /* 09h  gain cal [15:8]    */
    uint8_t gain_cal_lsb;            /* 0Ah  gain cal [7:0]     */
    uint8_t sysmon_cfg;              /* 0Bh  burnout current, system monitor */
    uint8_t idac_mag_cfg;            /* 0Ch  IDAC1 / IDAC2 magnitude */
    uint8_t idac1_mux_cfg;           /* 0Dh  IUNIT, IDAC1 pin */
    uint8_t idac2_mux_cfg;           /* 0Eh  IDAC2 pin */
    uint8_t gpio_data_out;           /* 0Fh  GPIO output levels for this step */
    uint8_t comp_high_th_msb;        /* 10h */
    uint8_t comp_high_th_lsb;        /* 11h */
    uint8_t comp_low_th_msb;         /* 12h */
    uint8_t comp_low_th_lsb;         /* 13h */
    uint8_t comp_cfg;                /* 14h */
    uint8_t reg_map_crc;             /* 3Dh, not part of the CRC calculation */
} ADS124S18_step_shadow_t;

typedef struct
{
    uint8_t current_page;                           /* mirrors PAGE_POINTER */
    ADS124S18_general_shadow_t general;
    ADS124S18_step_shadow_t step[ADS124S18_NUM_STEPS];
} ADS124S18_shadow_t;

/*============================================================================*/
/* Helper Functions                                                           */
/*============================================================================*/

/**
 * The following are functions to be used for setting register values.
 * They operate on individual registers, not the entire shadow register
 */

/* Generic field access, everything below is built on these */
static inline void ADS124S18_set_field(uint8_t *reg, uint8_t mask, uint8_t location, uint8_t value)
{
    *reg = (uint8_t)((uint8_t)(*reg & (uint8_t)(~mask)) | (uint8_t)((uint8_t)(value << location) & mask));
}

static inline uint8_t ADS124S18_get_field(uint8_t reg, uint8_t mask, uint8_t location)
{
    return (uint8_t)((uint8_t)(reg & mask) >> location);
}

/*
 * CRC-8-ATM (HEC), polynomial x^8 + x^2 + x + 1 (07h), seed FFh.
 * Used for the SPI CRC and for the register map CRC.
 *  - SPI CRC: run over the two command bytes (or all preceding bytes for CRC-OUT)
 *  - Register map CRC: run over registers 10h to 1Fh (page 0) or 00h to 14h (step pages)
 *    in address order, write the result to REG_MAP_CRC / STEPx_REG_MAP_CRC (3Dh)
 */
static inline uint8_t ADS124S18_crc8(const uint8_t *data, uint32_t length)
{
    uint8_t crc = 0xFFU;
    for (uint32_t i = 0U; i < length; i++)
    {
        crc ^= data[i];
        for (uint8_t bit = 0U; bit < 8U; bit++)
        {
            crc = (uint8_t)(((crc & 0x80U) != 0U) ? (uint8_t)((uint8_t)(crc << 1) ^ 0x07U) : (uint8_t)(crc << 1));
        }
    }
    return crc;
}

/* Build the first command byte for register access */
static inline uint8_t ADS124S18_read_command_byte(uint8_t address)
{
    return (uint8_t)(ADS124S18_READ_REGISTER_COMMAND | (address & ADS124S18_COMMAND_ADDRESS_MASK));
}

static inline uint8_t ADS124S18_write_command_byte(uint8_t address)
{
    return (uint8_t)(ADS124S18_WRITE_REGISTER_COMMAND | (address & ADS124S18_COMMAND_ADDRESS_MASK));
}

/* Status register helpers */

/*
 * Flags that clear by writing 1b (RESETn, AVDD_UVn, COMP_ALERTn, REF_UVn, MEM_FAULTn,
 * REG_MAP_CRC_FAULTn): sets the given flag mask in the value that will be written to clear it.
 * Start from 0x00 so other bits of the register are not affected.
 */
static inline void ADS124S18_set_clear_flag_bits(uint8_t *reg, uint8_t flag_mask)
{
    *reg = (uint8_t)(*reg | flag_mask);
}

/* ADC_CFG register helpers */
static inline void ADS124S18_set_internal_ref_value_bit(uint8_t *reg, ADS124S18_internal_ref_value_t value)
{
    ADS124S18_set_field(reg, ADS124S18_ADC_CFG_REF_VAL_MASK, ADS124S18_ADC_CFG_REF_VAL_LOCATION, (uint8_t)value);
}

static inline void ADS124S18_set_clock_source_bit(uint8_t *reg, ADS124S18_clock_source_t clock_source)
{
    ADS124S18_set_field(reg, ADS124S18_ADC_CFG_CLK_SEL_MASK, ADS124S18_ADC_CFG_CLK_SEL_LOCATION, (uint8_t)clock_source);
}

static inline void ADS124S18_set_global_chop_en_bit(uint8_t *reg, ADS124S18_global_chop_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_ADC_CFG_GC_EN_MASK, ADS124S18_ADC_CFG_GC_EN_LOCATION, (uint8_t)enable);
}

static inline void ADS124S18_set_speed_mode_bits(uint8_t *reg, ADS124S18_speed_mode_t mode)
{
    ADS124S18_set_field(reg, ADS124S18_ADC_CFG_SPEED_MODE_MASK, ADS124S18_ADC_CFG_SPEED_MODE_LOCATION, (uint8_t)mode);
}

static inline void ADS124S18_set_standby_mode_bit(uint8_t *reg, ADS124S18_standby_mode_t mode)
{
    ADS124S18_set_field(reg, ADS124S18_ADC_CFG_STBY_MODE_MASK, ADS124S18_ADC_CFG_STBY_MODE_LOCATION, (uint8_t)mode);
}

static inline void ADS124S18_set_power_down_bit(uint8_t *reg, ADS124S18_power_down_t mode)
{
    ADS124S18_set_field(reg, ADS124S18_ADC_CFG_PWDN_MASK, ADS124S18_ADC_CFG_PWDN_LOCATION, (uint8_t)mode);
}

/* DIGITAL_CFG register helpers */
static inline void ADS124S18_set_status_header_bit(uint8_t *reg, ADS124S18_status_header_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_DIGITAL_CFG_STATUS_EN_MASK, ADS124S18_DIGITAL_CFG_STATUS_EN_LOCATION, (uint8_t)enable);
}

static inline void ADS124S18_set_sdo_mode_bit(uint8_t *reg, ADS124S18_sdo_mode_t mode)
{
    ADS124S18_set_field(reg, ADS124S18_DIGITAL_CFG_SDO_MODE_MASK, ADS124S18_DIGITAL_CFG_SDO_MODE_LOCATION, (uint8_t)mode);
}

static inline void ADS124S18_set_continuous_read_bit(uint8_t *reg, ADS124S18_continuous_read_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_DIGITAL_CFG_CONT_READ_EN_MASK, ADS124S18_DIGITAL_CFG_CONT_READ_EN_LOCATION, (uint8_t)enable);
}

/* VBIAS register helper, ain = 0 to 7 */
static inline void ADS124S18_set_vbias_ain_bit(uint8_t *reg, uint8_t ain, ADS124S18_vbias_connection_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_VBIAS_AIN_MASK(ain), ain, (uint8_t)enable);
}

/* GPIO configuration helpers, gpio_in_reg = 0 to 3 is the GPIO position inside GPIO_CFG0 or GPIO_CFG1 */
static inline void ADS124S18_set_gpio_config_bits(uint8_t *reg, uint8_t gpio_in_reg, ADS124S18_gpio_configuration_t cfg)
{
    ADS124S18_set_field(reg, ADS124S18_GPIO_CFG_MASK(gpio_in_reg), ADS124S18_GPIO_CFG_LOCATION(gpio_in_reg), (uint8_t)cfg);
}

/* Which register (GPIO_CFG0 or GPIO_CFG1) holds GPIOn, n = 0 to 7 */
static inline uint8_t ADS124S18_gpio_cfg_address(uint8_t gpio)
{
    return (gpio < 4U) ? ADS124S18_GPIO_CFG0_ADDRESS : ADS124S18_GPIO_CFG1_ADDRESS;
}

/* Position of GPIOn inside its GPIO_CFG register, n = 0 to 7 */
static inline uint8_t ADS124S18_gpio_cfg_index(uint8_t gpio)
{
    return (uint8_t)(gpio % 4U);
}

/* GPIO_CFG2 register helpers */
static inline void ADS124S18_set_comp_alert_mask_bit(uint8_t *reg, ADS124S18_comp_alert_mask_t mask)
{
    ADS124S18_set_field(reg, ADS124S18_GPIO_CFG2_COMP_ALERT_MASK_MASK, ADS124S18_GPIO_CFG2_COMP_ALERT_MASK_LOCATION, (uint8_t)mask);
}

static inline void ADS124S18_set_fault_pin_behavior_bit(uint8_t *reg, ADS124S18_fault_pin_behavior_t behavior)
{
    ADS124S18_set_field(reg, ADS124S18_GPIO_CFG2_FAULT_PIN_BEHAVIOR_MASK, ADS124S18_GPIO_CFG2_FAULT_PIN_BEHAVIOR_LOCATION, (uint8_t)behavior);
}

static inline void ADS124S18_set_alert_pin_polarity_bit(uint8_t *reg, ADS124S18_alert_pin_polarity_t polarity)
{
    ADS124S18_set_field(reg, ADS124S18_GPIO_CFG2_ALERT_PIN_POL_MASK, ADS124S18_GPIO_CFG2_ALERT_PIN_POL_LOCATION, (uint8_t)polarity);
}

static inline void ADS124S18_set_gpio4_source_bit(uint8_t *reg, ADS124S18_gpio_source_t source)
{
    ADS124S18_set_field(reg, ADS124S18_GPIO_CFG2_GPIO4_SRC_MASK, ADS124S18_GPIO_CFG2_GPIO4_SRC_LOCATION, (uint8_t)source);
}

static inline void ADS124S18_set_gpio3_source_bit(uint8_t *reg, ADS124S18_gpio_source_t source)
{
    ADS124S18_set_field(reg, ADS124S18_GPIO_CFG2_GPIO3_SRC_MASK, ADS124S18_GPIO_CFG2_GPIO3_SRC_LOCATION, (uint8_t)source);
}

/* MONITOR_CFG register helpers */
static inline void ADS124S18_set_ref_uv_enable_bit(uint8_t *reg, ADS124S18_ref_uv_enable_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_MONITOR_CFG_REF_UV_EN_MASK, ADS124S18_MONITOR_CFG_REF_UV_EN_LOCATION, (uint8_t)enable);
}

static inline void ADS124S18_set_ref_uv_threshold_bit(uint8_t *reg, ADS124S18_ref_uv_threshold_t threshold)
{
    ADS124S18_set_field(reg, ADS124S18_MONITOR_CFG_REF_UV_SEL_MASK, ADS124S18_MONITOR_CFG_REF_UV_SEL_LOCATION, (uint8_t)threshold);
}

static inline void ADS124S18_set_reg_map_crc_enable_bit(uint8_t *reg, ADS124S18_reg_map_crc_enable_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_MONITOR_CFG_REG_MAP_CRC_EN_MASK, ADS124S18_MONITOR_CFG_REG_MAP_CRC_EN_LOCATION, (uint8_t)enable);
}

static inline void ADS124S18_set_spi_crc_enable_bit(uint8_t *reg, ADS124S18_spi_crc_enable_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_MONITOR_CFG_SPI_CRC_EN_MASK, ADS124S18_MONITOR_CFG_SPI_CRC_EN_LOCATION, (uint8_t)enable);
}

/* SEQUENCER_CFG register helpers */
static inline void ADS124S18_set_seq_mode_bits(uint8_t *reg, ADS124S18_seq_mode_t mode)
{
    ADS124S18_set_field(reg, ADS124S18_SEQUENCER_CFG_SEQ_MODE_MASK, ADS124S18_SEQUENCER_CFG_SEQ_MODE_LOCATION, (uint8_t)mode);
}

static inline void ADS124S18_set_stop_behavior_bits(uint8_t *reg, ADS124S18_stop_behavior_t behavior)
{
    ADS124S18_set_field(reg, ADS124S18_SEQUENCER_CFG_STOP_BEHAVIOR_MASK, ADS124S18_SEQUENCER_CFG_STOP_BEHAVIOR_LOCATION, (uint8_t)behavior);
}

/* SEQUENCE_STEP_EN helper, step_en points to the three registers 1Ah to 1Ch, step = 0 to 23 */
static inline void ADS124S18_set_step_enable_bit(uint8_t *step_en, uint8_t step, ADS124S18_step_enable_t enable)
{
    ADS124S18_set_field(&step_en[ADS124S18_STEP_EN_REG_INDEX(step)],
                        ADS124S18_STEP_EN_MASK(step),
                        (uint8_t)(step % 8U),
                        (uint8_t)enable);
}

/* CONVERSION_CTRL value builders (write only, never read back) */
static inline uint8_t ADS124S18_conversion_ctrl_start_value(uint8_t first_step)
{
    return (uint8_t)(ADS124S18_CONVERSION_CTRL_START_MASK |
                     (uint8_t)((uint8_t)(first_step << ADS124S18_CONVERSION_CTRL_STEP_INIT_LOCATION) &
                               ADS124S18_CONVERSION_CTRL_STEP_INIT_MASK));
}

static inline uint8_t ADS124S18_conversion_ctrl_stop_value(uint8_t first_step)
{
    /* keeps STEP_INIT as is so the idle step page does not change */
    return (uint8_t)(ADS124S18_CONVERSION_CTRL_STOP_MASK |
                     (uint8_t)((uint8_t)(first_step << ADS124S18_CONVERSION_CTRL_STEP_INIT_LOCATION) &
                               ADS124S18_CONVERSION_CTRL_STEP_INIT_MASK));
}

/* Step page input mux helpers */
static inline void ADS124S18_set_step_ainp_bits(uint8_t *reg, ADS124S18_input_mux_t input)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_AINP_MASK, ADS124S18_STEP_AINP_LOCATION, (uint8_t)input);
}

static inline void ADS124S18_set_step_ainn_bits(uint8_t *reg, ADS124S18_input_mux_t input)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_AINN_MASK, ADS124S18_STEP_AINN_LOCATION, (uint8_t)input);
}

/* Step page gain / reference helpers */
static inline void ADS124S18_set_step_refp_buffer_bit(uint8_t *reg, ADS124S18_ref_buffer_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_REFP_BUF_EN_MASK, ADS124S18_STEP_REFP_BUF_EN_LOCATION, (uint8_t)enable);
}

static inline void ADS124S18_set_step_refn_buffer_bit(uint8_t *reg, ADS124S18_ref_buffer_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_REFN_BUF_EN_MASK, ADS124S18_STEP_REFN_BUF_EN_LOCATION, (uint8_t)enable);
}

static inline void ADS124S18_set_step_ref_sel_bits(uint8_t *reg, ADS124S18_reference_selection_t ref)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_REF_SEL_MASK, ADS124S18_STEP_REF_SEL_LOCATION, (uint8_t)ref);
}

static inline void ADS124S18_set_step_gain_bits(uint8_t *reg, ADS124S18_pga_gain_t gain)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_GAIN_MASK, ADS124S18_STEP_GAIN_LOCATION, (uint8_t)gain);
}

/* Step page digital configuration helpers */
static inline void ADS124S18_set_step_coding_bit(uint8_t *reg, ADS124S18_data_coding_t coding)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_CODING_MASK, ADS124S18_STEP_CODING_LOCATION, (uint8_t)coding);
}

/* number_of_conversions = 1 to 32 */
static inline void ADS124S18_set_step_num_conv_bits(uint8_t *reg, uint8_t number_of_conversions)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_NUM_CONV_MASK, ADS124S18_STEP_NUM_CONV_LOCATION, (uint8_t)(number_of_conversions - 1U));
}

/* Step page filter helpers */
static inline void ADS124S18_set_step_filter_mode_bit(uint8_t *reg, ADS124S18_filter_mode_t mode)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_FLTR_MODE_MASK, ADS124S18_STEP_FLTR_MODE_LOCATION, (uint8_t)mode);
}

static inline void ADS124S18_set_step_filter_osr_bits(uint8_t *reg, ADS124S18_filter_osr_t osr)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_FLTR_OSR_MASK, ADS124S18_STEP_FLTR_OSR_LOCATION, (uint8_t)osr);
}

/* delay = n, 0 to 127, extra delay is n^2 x tMOD */
static inline void ADS124S18_set_step_delay_bits(uint8_t *reg, uint8_t delay)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_DELAY_MASK, ADS124S18_STEP_DELAY_LOCATION, delay);
}

/* Step page system monitor helpers */
static inline void ADS124S18_set_step_burnout_bits(uint8_t *reg, ADS124S18_burnout_t burnout)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_BOCS_MASK, ADS124S18_STEP_BOCS_LOCATION, (uint8_t)burnout);
}

static inline void ADS124S18_set_step_system_monitor_bits(uint8_t *reg, ADS124S18_system_monitor_t monitor)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_SYS_MON_MASK, ADS124S18_STEP_SYS_MON_LOCATION, (uint8_t)monitor);
}

/* Step page excitation current helpers */
static inline void ADS124S18_set_step_idac1_magnitude_bits(uint8_t *reg, ADS124S18_idac_magnitude_t magnitude)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_I1MAG_MASK, ADS124S18_STEP_I1MAG_LOCATION, (uint8_t)magnitude);
}

static inline void ADS124S18_set_step_idac2_magnitude_bits(uint8_t *reg, ADS124S18_idac_magnitude_t magnitude)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_I2MAG_MASK, ADS124S18_STEP_I2MAG_LOCATION, (uint8_t)magnitude);
}

static inline void ADS124S18_set_step_idac_unit_bit(uint8_t *reg, ADS124S18_idac_unit_t unit)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_IUNIT_MASK, ADS124S18_STEP_IUNIT_LOCATION, (uint8_t)unit);
}

/* pin = ADS124S18_AIN0 .. ADS124S18_AIN17 or ADS124S18_IDAC_OUTPUT_DISCONNECTED */
static inline void ADS124S18_set_step_idac1_output_bits(uint8_t *reg, uint8_t pin)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_I1MUX_MASK, ADS124S18_STEP_I1MUX_LOCATION, pin);
}

static inline void ADS124S18_set_step_idac2_output_bits(uint8_t *reg, uint8_t pin)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_I2MUX_MASK, ADS124S18_STEP_I2MUX_LOCATION, pin);
}

/* Step page GPIO output helper, gpio = 0 to 7 */
static inline void ADS124S18_set_step_gpio_out_bit(uint8_t *reg, uint8_t gpio, ADS124S18_gpio_value_t value)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_GPIO_DAT_OUT_MASK(gpio), gpio, (uint8_t)value);
}

/* Step page comparator helpers */
static inline void ADS124S18_set_step_comp_num_bits(uint8_t *reg, ADS124S18_comp_num_t num)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_COMP_NUM_MASK, ADS124S18_STEP_COMP_NUM_LOCATION, (uint8_t)num);
}

static inline void ADS124S18_set_step_comp_high_th_en_bit(uint8_t *reg, ADS124S18_comp_threshold_enable_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_COMP_HIGH_TH_EN_MASK, ADS124S18_STEP_COMP_HIGH_TH_EN_LOCATION, (uint8_t)enable);
}

static inline void ADS124S18_set_step_comp_low_th_en_bit(uint8_t *reg, ADS124S18_comp_threshold_enable_t enable)
{
    ADS124S18_set_field(reg, ADS124S18_STEP_COMP_LOW_TH_EN_MASK, ADS124S18_STEP_COMP_LOW_TH_EN_LOCATION, (uint8_t)enable);
}

/* Multi-byte value helpers for the step page */
static inline void ADS124S18_set_step_offset_cal(ADS124S18_step_shadow_t *step, int32_t offset_24bit_twos_complement)
{
    uint32_t value = (uint32_t)offset_24bit_twos_complement;
    step->offset_cal_msb = (uint8_t)(value >> 16);
    step->offset_cal_isb = (uint8_t)(value >> 8);
    step->offset_cal_lsb = (uint8_t)value;
}

static inline void ADS124S18_set_step_gain_cal(ADS124S18_step_shadow_t *step, uint16_t gain_cal)
{
    step->gain_cal_msb = (uint8_t)(gain_cal >> 8);
    step->gain_cal_lsb = (uint8_t)gain_cal;
}

static inline void ADS124S18_set_step_comp_high_th(ADS124S18_step_shadow_t *step, uint16_t threshold)
{
    step->comp_high_th_msb = (uint8_t)(threshold >> 8);
    step->comp_high_th_lsb = (uint8_t)threshold;
}

static inline void ADS124S18_set_step_comp_low_th(ADS124S18_step_shadow_t *step, uint16_t threshold)
{
    step->comp_low_th_msb = (uint8_t)(threshold >> 8);
    step->comp_low_th_lsb = (uint8_t)threshold;
}

#endif /* INSTRUMENTATION_DRV_ADS124S18_REGS_H */
