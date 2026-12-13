/*
 * ins_drv_ads124s18.c
 *
 * Driver implementation for the ADS124S18, see ins_drv_ads124s18.h for the API overview.
 *
 * Assumptions made by this driver:
 *  - 4-wire SPI (CS is toggled per frame), SPI mode 1 (CPOL = 0, CPHA = 1)
 *  - Continuous-read mode and SPI CRC are always disabled. write_shadow() refuses to write a
 *    shadow that enables either of them.
 *  - The STATUS header (2 bytes at the start of every output frame) may be on or off. The driver
 *    follows the DIGITAL_CFG register: with it on, every frame is 5 bytes (register access and
 *    conversion data), with it off they are 2 and 3 bytes. Turn it on with
 *    ins_drv_ads124s18_set_status_header(). The DRDY pin is NOT used: new conversion data is
 *    detected with the DRDY bit of the STATUS header.
 *  - One device. The shadow is a single file-scope instance.
 *  - Any SPI frame (including register access) shifts out conversion data and consumes a
 *    pending DRDY. Do not access registers between a conversion finishing and its data read.
 *
 * Platform glue: everything that touches pins, SPI or time is in the "port layer" prototypes
 * below. They are the only things that need to be implemented per board. If you would rather
 * use fields of ads124s18_hw_t directly, replace the port calls in the three small static
 * helpers (spi_frame, timeout handling).
 *
 *  Author: S Tremblay
 */

#include "ins_drv_ads124s18.h"
#include <string.h>

/*============================================================================*/
/* Configuration                                                              */
/*============================================================================*/

/* Map to the status_t values in com_typ_common.h */
#ifndef ADS124S18_STATUS_ERROR
/* TODO: replace with your general failure status_t value, only ERROR_INVALID_PARAM is known to exist */
#define ADS124S18_STATUS_ERROR          ERROR_INVALID_PARAM
#endif
#define ADS_OK                          OK
#define ADS_ERR                         ADS124S18_STATUS_ERROR

#ifndef ADS124S18_STOP_TIMEOUT_MS
#define ADS124S18_STOP_TIMEOUT_MS       1000U
#endif

#define ADS124S18_RESET_PULSE_MS        1U      /* tw(RSL) is only 200ns */
#define ADS124S18_POST_RESET_DELAY_MS   2U      /* td(RST) = 500us */
#define ADS124S18_CRC_SETTLE_MS         10U     /* tp(REG_MAP_CRC) = 208 tMOD, 6.5ms at 32kHz */

#define ADS124S18_ARRAY_LEN(a)          (sizeof(a) / sizeof((a)[0]))

/*============================================================================*/
/* Port layer, implement these for the board                                  */
/*============================================================================*/

void ins_drv_ads124s18_port_cs(const ads124s18_hw_t *hw, bool asserted);
status_t ins_drv_ads124s18_port_spi_transfer(const ads124s18_hw_t *hw, const uint8_t *tx, uint8_t *rx, uint16_t length);
void ins_drv_ads124s18_port_reset_pin(bool asserted);                   /* RESET pin is active low */
void ins_drv_ads124s18_port_delay_ms(uint32_t ms);
uint32_t ins_drv_ads124s18_port_millis(void);

/*============================================================================*/
/* File scope state                                                           */
/*============================================================================*/

static ADS124S18_shadow_t s_shadow;
static bool s_running = false;   /* conversions were started by this driver and not yet stopped */
static bool s_status_header = false; /* mirrors DIGITAL_CFG.STATUS_EN on the device */

#define FRAME_BYTES_STATUS_HEADER       5U  /* 2 status bytes + 3 data bytes, also the padded command frame */
#define STATUS_HEADER_BYTES             2U

typedef struct
{
    uint8_t address;
    uint8_t *field;
} reg_entry_t;

/* Read only registers on page 0 */
static const reg_entry_t k_general_status_map[] =
{
    { ADS124S18_DEVICE_ID_ADDRESS,          &s_shadow.general.device_id },
    { ADS124S18_REVISION_ID_ADDRESS,        &s_shadow.general.revision_id },
    { ADS124S18_STATUS_MSB_ADDRESS,         &s_shadow.general.status_msb },
    { ADS124S18_STATUS_LSB_ADDRESS,         &s_shadow.general.status_lsb },
    { ADS124S18_SUPPLY_STATUS_ADDRESS,      &s_shadow.general.supply_status },
    { ADS124S18_ADC_STATUS_ADDRESS,         &s_shadow.general.adc_status },
    { ADS124S18_DIGITAL_STATUS_ADDRESS,     &s_shadow.general.digital_status },
    { ADS124S18_COMP_ALERT_STATUS_ADDRESS,  &s_shadow.general.comp_alert_status },
    { ADS124S18_GPIO_DATA_INPUT_ADDRESS,    &s_shadow.general.gpio_data_input },
    { ADS124S18_SEQ_STATUS_ADDRESS,         &s_shadow.general.seq_status }
};

/* Writable general configuration, MONITOR_CFG is handled separately (see write_shadow) */
static const reg_entry_t k_general_config_map[] =
{
    { ADS124S18_ADC_CFG_ADDRESS,                &s_shadow.general.adc_cfg },
    { ADS124S18_DIGITAL_CFG_ADDRESS,            &s_shadow.general.digital_cfg },
    { ADS124S18_VBIAS_ADDRESS,                  &s_shadow.general.vbias },
    { ADS124S18_GPIO_CFG0_ADDRESS,              &s_shadow.general.gpio_cfg0 },
    { ADS124S18_GPIO_CFG1_ADDRESS,              &s_shadow.general.gpio_cfg1 },
    { ADS124S18_GPIO_CFG2_ADDRESS,              &s_shadow.general.gpio_cfg2 },
    { ADS124S18_SPARE_ADDRESS,                  &s_shadow.general.spare },
    { ADS124S18_SEQUENCER_CFG_ADDRESS,          &s_shadow.general.sequencer_cfg },
    { ADS124S18_SEQUENCE_STEP_EN_0_ADDRESS,     &s_shadow.general.sequence_step_en[0] },
    { ADS124S18_SEQUENCE_STEP_EN_1_ADDRESS,     &s_shadow.general.sequence_step_en[1] },
    { ADS124S18_SEQUENCE_STEP_EN_2_ADDRESS,     &s_shadow.general.sequence_step_en[2] }
};

/*============================================================================*/
/* Low level SPI frames                                                       */
/*============================================================================*/

static status_t spi_frame(const ads124s18_hw_t *hw, const uint8_t *tx, uint8_t *rx, uint16_t length)
{
    status_t status;

    ins_drv_ads124s18_port_cs(hw, true);
    status = ins_drv_ads124s18_port_spi_transfer(hw, tx, rx, length);
    ins_drv_ads124s18_port_cs(hw, false);

    return status;
}

/*
 * Two frame read: command frame, then a frame that returns data byte + address indication byte.
 * With the STATUS header on, the command is padded with leading zeros to the 5 byte frame size
 * and the response is STATUS_MSB, STATUS_LSB, data, address indication, 00h.
 */
static status_t read_register_raw(const ads124s18_hw_t *hw, uint8_t address, uint8_t *value)
{
    uint8_t tx[FRAME_BYTES_STATUS_HEADER];
    uint8_t rx[FRAME_BYTES_STATUS_HEADER];
    const uint16_t length = s_status_header ? FRAME_BYTES_STATUS_HEADER : 2U;
    const uint8_t header = s_status_header ? STATUS_HEADER_BYTES : 0U;
    status_t status;

    (void)memset(tx, 0, sizeof(tx));
    tx[length - 2U] = ADS124S18_read_command_byte(address);
    status = spi_frame(hw, tx, rx, length);
    if (status != ADS_OK)
    {
        return status;
    }

    (void)memset(tx, 0, sizeof(tx));   /* NOP while the register data is shifted out */
    status = spi_frame(hw, tx, rx, length);
    if (status != ADS_OK)
    {
        return status;
    }

    /* The address indication byte is FFh when the address was invalid */
    if (rx[header + 1U] != (uint8_t)(address & ADS124S18_COMMAND_ADDRESS_MASK))
    {
        return ADS_ERR;
    }

    *value = rx[header];
    return ADS_OK;
}

static status_t write_register_raw(const ads124s18_hw_t *hw, uint8_t address, uint8_t value)
{
    uint8_t tx[FRAME_BYTES_STATUS_HEADER];
    uint8_t rx[FRAME_BYTES_STATUS_HEADER];
    const uint16_t length = s_status_header ? FRAME_BYTES_STATUS_HEADER : 2U;

    (void)memset(tx, 0, sizeof(tx));
    tx[length - 2U] = ADS124S18_write_command_byte(address);
    tx[length - 1U] = value;
    return spi_frame(hw, tx, rx, length);
}

/*============================================================================*/
/* Timing helpers                                                             */
/*============================================================================*/

static bool timed_out(uint32_t start_ms, uint32_t timeout_ms)
{
    return (uint32_t)(ins_drv_ads124s18_port_millis() - start_ms) >= timeout_ms;
}

/*============================================================================*/
/* Shadow helpers                                                             */
/*============================================================================*/

/* Pointers to the 21 step registers (00h to 14h) in address order */
static void step_ptrs(ADS124S18_step_shadow_t *step, uint8_t *ptr[ADS124S18_STEP_REG_COUNT])
{
    ptr[0x00] = &step->ainp_cfg;
    ptr[0x01] = &step->ainn_cfg;
    ptr[0x02] = &step->gain_ref_cfg;
    ptr[0x03] = &step->digital_cfg;
    ptr[0x04] = &step->fltr_cfg;
    ptr[0x05] = &step->delay_cfg;
    ptr[0x06] = &step->offset_cal_msb;
    ptr[0x07] = &step->offset_cal_isb;
    ptr[0x08] = &step->offset_cal_lsb;
    ptr[0x09] = &step->gain_cal_msb;
    ptr[0x0A] = &step->gain_cal_lsb;
    ptr[0x0B] = &step->sysmon_cfg;
    ptr[0x0C] = &step->idac_mag_cfg;
    ptr[0x0D] = &step->idac1_mux_cfg;
    ptr[0x0E] = &step->idac2_mux_cfg;
    ptr[0x0F] = &step->gpio_data_out;
    ptr[0x10] = &step->comp_high_th_msb;
    ptr[0x11] = &step->comp_high_th_lsb;
    ptr[0x12] = &step->comp_low_th_msb;
    ptr[0x13] = &step->comp_low_th_lsb;
    ptr[0x14] = &step->comp_cfg;
}

/* Writes a register and, only if that worked, mirrors the value into the shadow */
static status_t write_reg_shadowed(const ads124s18_hw_t *hw, uint8_t page, uint8_t address, uint8_t *shadow_field, uint8_t value)
{
    const status_t status = ins_drv_ads124s18_write_register(hw, page, address, value);

    if (status == ADS_OK)
    {
        *shadow_field = value;
    }
    return status;
}

/*============================================================================*/
/* Initialization                                                             */
/*============================================================================*/

void ins_drv_ads124s18_cs_high(const ads124s18_hw_t *hw)
{
    ins_drv_ads124s18_port_cs(hw, false);
}

/*
 * Hardware reset through the RESET pin. All registers return to their defaults and page 0 is
 * selected, so the shadow page is updated here. The rest of the shadow is NOT reloaded,
 * call ins_drv_ads124s18_shadow_init_default() + write_shadow() (or init_device) afterwards.
 */
void ins_drv_ads124s18_reset_module(void)
{
    ins_drv_ads124s18_port_reset_pin(true);
    ins_drv_ads124s18_port_delay_ms(ADS124S18_RESET_PULSE_MS);
    ins_drv_ads124s18_port_reset_pin(false);
    ins_drv_ads124s18_port_delay_ms(ADS124S18_POST_RESET_DELAY_MS);

    s_shadow.current_page = ADS124S18_PAGE_GENERAL;
    s_running = false;
    s_status_header = false;
}

status_t ins_drv_ads124s18_init_device(const ads124s18_hw_t *hw)
{
    uint8_t device_id = 0U;
    status_t status;

    ins_drv_ads124s18_cs_high(hw);
    ins_drv_ads124s18_reset_module();
    ins_drv_ads124s18_shadow_init_default(hw);

    status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_DEVICE_ID_ADDRESS, &device_id);
    if (status != ADS_OK)
    {
        return status;
    }
    if (device_id != ADS124S18_DEVICE_ID_EXPECTED)
    {
        return ADS_ERR;
    }
    s_shadow.general.device_id = device_id;

    /* Clear the RESETn flag (write 1b to clear) so a later reset can be detected */
    status = ins_drv_ads124s18_write_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_STATUS_MSB_ADDRESS, ADS124S18_STATUS_RESETn_MASK);
    if (status != ADS_OK)
    {
        return status;
    }

    return ins_drv_ads124s18_write_shadow(hw);
}

/*============================================================================*/
/* Register access                                                            */
/*============================================================================*/

status_t ins_drv_ads124s18_select_page(const ads124s18_hw_t *hw, uint8_t page)
{
    uint8_t indicator = 0U;
    status_t status;

    if (page > ADS124S18_PAGE_STEP(ADS124S18_NUM_STEPS - 1U))
    {
        return ADS_ERR;
    }
    if (s_shadow.current_page == page)
    {
        return ADS_OK;
    }

    status = write_register_raw(hw, ADS124S18_PAGE_POINTER_ADDRESS, page);
    if (status != ADS_OK)
    {
        return status;
    }

    status = read_register_raw(hw, ADS124S18_PAGE_INDICATOR_ADDRESS, &indicator);
    if (status != ADS_OK)
    {
        return status;
    }
    if (indicator != page)
    {
        return ADS_ERR;
    }

    s_shadow.current_page = page;
    return ADS_OK;
}

status_t ins_drv_ads124s18_read_register(const ads124s18_hw_t *hw, uint8_t page, uint8_t address, uint8_t *value)
{
    status_t status;

    if ((value == NULL) || (address > ADS124S18_COMMAND_ADDRESS_MASK))
    {
        return ADS_ERR;
    }

    status = ins_drv_ads124s18_select_page(hw, page);
    if (status != ADS_OK)
    {
        return status;
    }
    return read_register_raw(hw, address, value);
}

status_t ins_drv_ads124s18_write_register(const ads124s18_hw_t *hw, uint8_t page, uint8_t address, uint8_t value)
{
    status_t status;

    if (address > ADS124S18_COMMAND_ADDRESS_MASK)
    {
        return ADS_ERR;
    }

    status = ins_drv_ads124s18_select_page(hw, page);
    if (status != ADS_OK)
    {
        return status;
    }
    status = write_register_raw(hw, address, value);
    if ((status == ADS_OK) && (page == ADS124S18_PAGE_GENERAL) && (address == ADS124S18_DIGITAL_CFG_ADDRESS))
    {
        /* the frame format changes from the next frame on */
        s_status_header = ((value & ADS124S18_DIGITAL_CFG_STATUS_EN_MASK) != 0U);
    }
    return status;
}

/*============================================================================*/
/* Shadow functions                                                           */
/*============================================================================*/

ADS124S18_shadow_t *ins_drv_ads124s18_get_shadow(void)
{
    return &s_shadow;
}

/* Loads the datasheet reset values. Does not touch the device. */
void ins_drv_ads124s18_shadow_init_default(const ads124s18_hw_t *hw)
{
    uint8_t *ptr[ADS124S18_STEP_REG_COUNT];
    uint8_t step;

    (void)hw;
    (void)memset(&s_shadow, 0, sizeof(s_shadow));
    s_shadow.current_page = ADS124S18_PAGE_GENERAL;
    s_running = false;
    s_status_header = false;

    /* Status registers */
    s_shadow.general.status_lsb = 0xFFU;
    s_shadow.general.supply_status = 0xBFU;
    s_shadow.general.adc_status = 0xFFU;
    s_shadow.general.digital_status = 0xFFU;
    s_shadow.general.comp_alert_status = 0xFFU;
    s_shadow.general.seq_status = 0x07U;

    /* General configuration. SEQ_MODE = 01b (continuous single step), stop after conversion */
    s_shadow.general.gpio_cfg2 = 0x08U;
    s_shadow.general.monitor_cfg = 0x04U;
    s_shadow.general.sequencer_cfg = 0x50U;
    s_shadow.general.sequence_step_en[0] = 0x01U;

    /* Every step page: AVSS on both inputs, gain 1, internal reference, OSR 16, gain cal = 1.0 */
    for (step = 0U; step < ADS124S18_NUM_STEPS; step++)
    {
        ADS124S18_step_shadow_t *s = &s_shadow.step[step];

        step_ptrs(s, ptr);
        s->ainp_cfg = (uint8_t)ADS124S18_AVSS;
        s->ainn_cfg = (uint8_t)ADS124S18_AVSS;
        s->gain_ref_cfg = (uint8_t)ADS124S18_PGA_GAIN_1;
        s->fltr_cfg = (uint8_t)ADS124S18_OSR_16;
        s->gain_cal_msb = (uint8_t)(ADS124S18_STEP_GAIN_CAL_DEFAULT >> 8);
        s->gain_cal_lsb = (uint8_t)(ADS124S18_STEP_GAIN_CAL_DEFAULT & 0xFFU);
        s->idac1_mux_cfg = (uint8_t)ADS124S18_IDAC_OUTPUT_DISCONNECTED;
        s->idac2_mux_cfg = (uint8_t)ADS124S18_IDAC_OUTPUT_DISCONNECTED;
        s->reg_map_crc = 0x0EU;
    }
}

status_t ins_drv_ads124s18_write_shadow(const ads124s18_hw_t *hw)
{
    ADS124S18_general_shadow_t *g = &s_shadow.general;
    uint8_t *ptr[ADS124S18_STEP_REG_COUNT];
    status_t status;
    uint8_t step;
    uint8_t reg;
    size_t i;

    /* Frame formats used by this driver cannot cope with these (the STATUS header is supported) */
    if (((g->digital_cfg & ADS124S18_DIGITAL_CFG_CONT_READ_EN_MASK) != 0U) ||
        ((g->monitor_cfg & ADS124S18_MONITOR_CFG_SPI_CRC_EN_MASK) != 0U))
    {
        return ADS_ERR;
    }

    /*
     * Register map CRC procedure from the datasheet: disable the CRC, wait, clear any fault,
     * change registers, update the CRC values, then enable the CRC again.
     */
    const uint8_t monitor_final = g->monitor_cfg;
    const bool crc_wanted = ((monitor_final & ADS124S18_MONITOR_CFG_REG_MAP_CRC_EN_MASK) != 0U);
    const uint8_t monitor_off = (uint8_t)(monitor_final & (uint8_t)(~ADS124S18_MONITOR_CFG_REG_MAP_CRC_EN_MASK));

    status = write_reg_shadowed(hw, ADS124S18_PAGE_GENERAL, ADS124S18_MONITOR_CFG_ADDRESS, &g->monitor_cfg, monitor_off);
    if (status != ADS_OK)
    {
        return status;
    }
    ins_drv_ads124s18_port_delay_ms(ADS124S18_CRC_SETTLE_MS);
    status = ins_drv_ads124s18_write_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_DIGITAL_STATUS_ADDRESS, ADS124S18_DIGITAL_STATUS_REG_MAP_CRC_FAULTn_MASK);
    if (status != ADS_OK)
    {
        return status;
    }

    /* General page configuration */
    for (i = 0U; i < ADS124S18_ARRAY_LEN(k_general_config_map); i++)
    {
        status = ins_drv_ads124s18_write_register(hw, ADS124S18_PAGE_GENERAL, k_general_config_map[i].address, *k_general_config_map[i].field);
        if (status != ADS_OK)
        {
            return status;
        }
    }

    /* Step pages */
    for (step = 0U; step < ADS124S18_NUM_STEPS; step++)
    {
        step_ptrs(&s_shadow.step[step], ptr);
        for (reg = 0U; reg < ADS124S18_STEP_REG_COUNT; reg++)
        {
            status = ins_drv_ads124s18_write_register(hw, ADS124S18_PAGE_STEP(step), reg, *ptr[reg]);
            if (status != ADS_OK)
            {
                return status;
            }
        }
    }

    if (crc_wanted)
    {
        for (step = 0U; step <= ADS124S18_NUM_STEPS; step++)
        {
            status = ins_drv_ads124s18_update_reg_map_crc(hw, step);   /* page 0 to 24 */
            if (status != ADS_OK)
            {
                return status;
            }
        }
        status = write_reg_shadowed(hw, ADS124S18_PAGE_GENERAL, ADS124S18_MONITOR_CFG_ADDRESS, &g->monitor_cfg, monitor_final);
    }

    return status;
}

status_t ins_drv_ads124s18_read_shadow(const ads124s18_hw_t *hw)
{
    ADS124S18_general_shadow_t *g = &s_shadow.general;
    uint8_t *ptr[ADS124S18_STEP_REG_COUNT];
    status_t status;
    uint8_t step;
    uint8_t reg;
    size_t i;

    for (i = 0U; i < ADS124S18_ARRAY_LEN(k_general_status_map); i++)
    {
        status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_GENERAL, k_general_status_map[i].address, k_general_status_map[i].field);
        if (status != ADS_OK)
        {
            return status;
        }
    }
    for (i = 0U; i < ADS124S18_ARRAY_LEN(k_general_config_map); i++)
    {
        status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_GENERAL, k_general_config_map[i].address, k_general_config_map[i].field);
        if (status != ADS_OK)
        {
            return status;
        }
    }
    status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_MONITOR_CFG_ADDRESS, &g->monitor_cfg);
    if (status != ADS_OK)
    {
        return status;
    }
    status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_REG_MAP_CRC_ADDRESS, &g->reg_map_crc);
    if (status != ADS_OK)
    {
        return status;
    }

    for (step = 0U; step < ADS124S18_NUM_STEPS; step++)
    {
        step_ptrs(&s_shadow.step[step], ptr);
        for (reg = 0U; reg < ADS124S18_STEP_REG_COUNT; reg++)
        {
            status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_STEP(step), reg, ptr[reg]);
            if (status != ADS_OK)
            {
                return status;
            }
        }
        status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_STEP(step), ADS124S18_STEP_REG_MAP_CRC_ADDRESS, &s_shadow.step[step].reg_map_crc);
        if (status != ADS_OK)
        {
            return status;
        }
    }

    return ADS_OK;
}

/*
 * Computes the register map CRC of one page from the shadow and writes it to the device.
 * The general page CRC is always computed as if REG_MAP_CRC_EN = 1b, as the datasheet requires.
 * Use the datasheet procedure (see write_shadow) when the CRC is enabled on the device.
 */
status_t ins_drv_ads124s18_update_reg_map_crc(const ads124s18_hw_t *hw, uint8_t page)
{
    uint8_t bytes[16];
    uint8_t *ptr[ADS124S18_STEP_REG_COUNT];
    uint8_t crc;
    uint8_t reg;

    if (page == ADS124S18_PAGE_GENERAL)
    {
        const ADS124S18_general_shadow_t *g = &s_shadow.general;

        /* Registers 10h to 1Fh in address order, reserved locations read as 00h */
        (void)memset(bytes, 0, sizeof(bytes));
        bytes[0x00] = g->adc_cfg;
        bytes[0x01] = g->digital_cfg;
        bytes[0x02] = g->vbias;
        bytes[0x03] = g->gpio_cfg0;
        bytes[0x04] = g->gpio_cfg1;
        bytes[0x05] = g->gpio_cfg2;
        bytes[0x06] = (uint8_t)(g->monitor_cfg | ADS124S18_MONITOR_CFG_REG_MAP_CRC_EN_MASK);
        bytes[0x08] = g->spare;
        bytes[0x09] = g->sequencer_cfg;
        bytes[0x0A] = g->sequence_step_en[0];
        bytes[0x0B] = g->sequence_step_en[1];
        bytes[0x0C] = g->sequence_step_en[2];

        crc = ADS124S18_crc8(bytes, (uint32_t)sizeof(bytes));
        return write_reg_shadowed(hw, page, ADS124S18_REG_MAP_CRC_ADDRESS, &s_shadow.general.reg_map_crc, crc);
    }

    if (page <= ADS124S18_PAGE_STEP(ADS124S18_NUM_STEPS - 1U))
    {
        ADS124S18_step_shadow_t *s = &s_shadow.step[page - ADS124S18_PAGE_STEP_0];

        uint8_t stream[ADS124S18_STEP_REG_COUNT];

        /* Registers 00h to 14h in address order */
        step_ptrs(s, ptr);
        for (reg = 0U; reg < ADS124S18_STEP_REG_COUNT; reg++)
        {
            stream[reg] = *ptr[reg];
        }
        crc = ADS124S18_crc8(stream, ADS124S18_STEP_REG_COUNT);
        return write_reg_shadowed(hw, page, ADS124S18_STEP_REG_MAP_CRC_ADDRESS, &s->reg_map_crc, crc);
    }

    return ADS_ERR;
}

/*============================================================================*/
/* Step configuration and calibration                                         */
/*============================================================================*/

status_t ins_drv_ads124s18_configure_step(const ads124s18_hw_t *hw, uint8_t step, const ADS124S18_step_config_t *config)
{
    ADS124S18_step_shadow_t *s;
    uint8_t page;
    uint8_t ainp;
    uint8_t ainn;
    uint8_t gain_ref;
    uint8_t digital;
    uint8_t filter;
    status_t status;

    if ((config == NULL) || (step >= ADS124S18_NUM_STEPS))
    {
        return ADS_ERR;
    }
    if ((config->num_conversions < 1U) || (config->num_conversions > 32U) || (config->delay > 127U))
    {
        return ADS_ERR;
    }
    if ((config->pos_pin > ADS124S18_AIN_OPEN) || (config->neg_pin > ADS124S18_AIN_OPEN))
    {
        return ADS_ERR;
    }

    s = &s_shadow.step[step];
    page = ADS124S18_PAGE_STEP(step);

    ainp = s->ainp_cfg;
    ADS124S18_set_step_ainp_bits(&ainp, config->pos_pin);

    ainn = s->ainn_cfg;
    ADS124S18_set_step_ainn_bits(&ainn, config->neg_pin);

    gain_ref = s->gain_ref_cfg;
    ADS124S18_set_step_gain_bits(&gain_ref, config->gain);
    ADS124S18_set_step_ref_sel_bits(&gain_ref, config->reference);
    ADS124S18_set_step_refp_buffer_bit(&gain_ref, config->refp_buffer);
    ADS124S18_set_step_refn_buffer_bit(&gain_ref, config->refn_buffer);

    digital = s->digital_cfg;
    ADS124S18_set_step_coding_bit(&digital, config->coding);
    ADS124S18_set_step_num_conv_bits(&digital, config->num_conversions);

    filter = s->fltr_cfg;
    ADS124S18_set_step_filter_mode_bit(&filter, config->filter_mode);
    ADS124S18_set_step_filter_osr_bits(&filter, config->filter_osr);

    status = write_reg_shadowed(hw, page, ADS124S18_STEP_AINP_CFG_ADDRESS, &s->ainp_cfg, ainp);
    if (status == ADS_OK)
    {
        status = write_reg_shadowed(hw, page, ADS124S18_STEP_AINN_CFG_ADDRESS, &s->ainn_cfg, ainn);
    }
    if (status == ADS_OK)
    {
        status = write_reg_shadowed(hw, page, ADS124S18_STEP_GAIN_REF_CFG_ADDRESS, &s->gain_ref_cfg, gain_ref);
    }
    if (status == ADS_OK)
    {
        status = write_reg_shadowed(hw, page, ADS124S18_STEP_DIGITAL_CFG_ADDRESS, &s->digital_cfg, digital);
    }
    if (status == ADS_OK)
    {
        status = write_reg_shadowed(hw, page, ADS124S18_STEP_FLTR_CFG_ADDRESS, &s->fltr_cfg, filter);
    }
    if (status == ADS_OK)
    {
        status = write_reg_shadowed(hw, page, ADS124S18_STEP_DELAY_CFG_ADDRESS, &s->delay_cfg, config->delay);
    }
    return status;
}

status_t ins_drv_ads124s18_write_step_calibration(const ads124s18_hw_t *hw, uint8_t step, int32_t offset, uint16_t gain)
{
    ADS124S18_step_shadow_t *s;
    ADS124S18_step_shadow_t next;
    uint8_t page;
    status_t status;

    if ((step >= ADS124S18_NUM_STEPS) || (offset < -8388608) || (offset > 8388607))
    {
        return ADS_ERR;
    }

    s = &s_shadow.step[step];
    page = ADS124S18_PAGE_STEP(step);
    next = *s;
    ADS124S18_set_step_offset_cal(&next, offset);
    ADS124S18_set_step_gain_cal(&next, gain);

    status = write_reg_shadowed(hw, page, ADS124S18_STEP_OFFSET_CAL_MSB_ADDRESS, &s->offset_cal_msb, next.offset_cal_msb);
    if (status == ADS_OK)
    {
        status = write_reg_shadowed(hw, page, ADS124S18_STEP_OFFSET_CAL_ISB_ADDRESS, &s->offset_cal_isb, next.offset_cal_isb);
    }
    if (status == ADS_OK)
    {
        status = write_reg_shadowed(hw, page, ADS124S18_STEP_OFFSET_CAL_LSB_ADDRESS, &s->offset_cal_lsb, next.offset_cal_lsb);
    }
    if (status == ADS_OK)
    {
        status = write_reg_shadowed(hw, page, ADS124S18_STEP_GAIN_CAL_MSB_ADDRESS, &s->gain_cal_msb, next.gain_cal_msb);
    }
    if (status == ADS_OK)
    {
        status = write_reg_shadowed(hw, page, ADS124S18_STEP_GAIN_CAL_LSB_ADDRESS, &s->gain_cal_lsb, next.gain_cal_lsb);
    }
    return status;
}

/*============================================================================*/
/* Reading                                                                    */
/*============================================================================*/

status_t ins_drv_ads124s18_start_conversions(const ads124s18_hw_t *hw, uint8_t first_step)
{
    status_t status;

    if (first_step >= ADS124S18_NUM_STEPS)
    {
        return ADS_ERR;
    }

    status = ins_drv_ads124s18_write_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_CONVERSION_CTRL_ADDRESS,
                                              ADS124S18_conversion_ctrl_start_value(first_step));
    if (status == ADS_OK)
    {
        /* START is self clearing, only STEP_INIT is kept in the shadow */
        s_shadow.general.conversion_ctrl = (uint8_t)(ADS124S18_conversion_ctrl_start_value(first_step) & ADS124S18_CONVERSION_CTRL_STEP_INIT_MASK);
        s_running = true;
    }
    return status;
}

status_t ins_drv_ads124s18_stop_conversions(const ads124s18_hw_t *hw)
{
    const uint8_t first_step = (uint8_t)((s_shadow.general.conversion_ctrl & ADS124S18_CONVERSION_CTRL_STEP_INIT_MASK) >>
                                         ADS124S18_CONVERSION_CTRL_STEP_INIT_LOCATION);
    const uint32_t start = ins_drv_ads124s18_port_millis();
    uint8_t seq_status = 0U;
    status_t status;

    status = ins_drv_ads124s18_write_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_CONVERSION_CTRL_ADDRESS,
                                              ADS124S18_conversion_ctrl_stop_value(first_step));
    if (status != ADS_OK)
    {
        return status;
    }

    /* The stop behaviour in SEQUENCER_CFG decides how long this takes, wait for the sequencer to go idle */
    do
    {
        status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_SEQ_STATUS_ADDRESS, &seq_status);
        if (status != ADS_OK)
        {
            return status;
        }
        if ((seq_status & ADS124S18_SEQ_STATUS_ACTIVE_MASK) == 0U)
        {
            s_shadow.general.seq_status = seq_status;
            s_running = false;
            return ADS_OK;
        }
    } while (!timed_out(start, ADS124S18_STOP_TIMEOUT_MS));

    return ADS_ERR;
}

/*
 * Reads one conversion data frame. step_indicator and is_new come from the STATUS header and
 * may be NULL, but then the STATUS header does not need to be on. is_new is true only the first
 * time a result is read, a repeated read of the same result returns false.
 */
status_t ins_drv_ads124s18_read_conversion_data(const ads124s18_hw_t *hw, uint8_t raw_data_buffer[ADS124S18_RAW_DATA_BYTES], uint8_t *step_indicator, bool *is_new)
{
    uint8_t tx[FRAME_BYTES_STATUS_HEADER] = { 0U, 0U, 0U, 0U, 0U };   /* NOP, NOP, ... */
    uint8_t rx[FRAME_BYTES_STATUS_HEADER];
    const uint16_t length = s_status_header ? FRAME_BYTES_STATUS_HEADER : ADS124S18_RAW_DATA_BYTES;
    const uint8_t header = s_status_header ? STATUS_HEADER_BYTES : 0U;
    status_t status;

    if ((raw_data_buffer == NULL) || (!s_status_header && ((step_indicator != NULL) || (is_new != NULL))))
    {
        return ADS_ERR;
    }

    status = spi_frame(hw, tx, rx, length);
    if (status != ADS_OK)
    {
        return status;
    }

    (void)memcpy(raw_data_buffer, &rx[header], ADS124S18_RAW_DATA_BYTES);
    if (step_indicator != NULL)
    {
        *step_indicator = ADS124S18_get_field(rx[0], ADS124S18_STATUS_STEP_INDICATOR_MASK, ADS124S18_STATUS_STEP_INDICATOR_LOCATION);
    }
    if (is_new != NULL)
    {
        *is_new = ((rx[0] & ADS124S18_STATUS_DRDY_MASK) != 0U);
    }
    return ADS_OK;
}

/*============================================================================*/
/* ADC, STATUS header and sequencer configuration                             */
/*============================================================================*/

status_t ins_drv_ads124s18_configure_adc(const ads124s18_hw_t *hw, ADS124S18_internal_ref_value_t ref_value, ADS124S18_speed_mode_t speed_mode, ADS124S18_global_chop_t global_chop)
{
    uint8_t cfg = s_shadow.general.adc_cfg;

    ADS124S18_set_internal_ref_value_bit(&cfg, ref_value);
    ADS124S18_set_speed_mode_bits(&cfg, speed_mode);
    ADS124S18_set_global_chop_en_bit(&cfg, global_chop);
    return write_reg_shadowed(hw, ADS124S18_PAGE_GENERAL, ADS124S18_ADC_CFG_ADDRESS, &s_shadow.general.adc_cfg, cfg);
}

status_t ins_drv_ads124s18_set_status_header(const ads124s18_hw_t *hw, bool enable)
{
    uint8_t cfg = s_shadow.general.digital_cfg;

    ADS124S18_set_status_header_bit(&cfg, enable ? ADS124S18_STATUS_HEADER_ENABLED : ADS124S18_STATUS_HEADER_DISABLED);
    return write_reg_shadowed(hw, ADS124S18_PAGE_GENERAL, ADS124S18_DIGITAL_CFG_ADDRESS, &s_shadow.general.digital_cfg, cfg);
}

/*
 * Writes SEQUENCER_CFG and the three step enable registers. step_mask bit n enables step n.
 * Writing SEQUENCER_CFG resets the step indicator and conversion counters, so do this before
 * starting conversions.
 */
status_t ins_drv_ads124s18_configure_sequence(const ads124s18_hw_t *hw, ADS124S18_seq_mode_t mode, ADS124S18_stop_behavior_t stop_behavior, uint32_t step_mask)
{
    uint8_t seq = s_shadow.general.sequencer_cfg;
    status_t status;
    uint8_t i;

    if ((step_mask >> ADS124S18_NUM_STEPS) != 0U)
    {
        return ADS_ERR;
    }

    ADS124S18_set_seq_mode_bits(&seq, mode);
    ADS124S18_set_stop_behavior_bits(&seq, stop_behavior);
    status = write_reg_shadowed(hw, ADS124S18_PAGE_GENERAL, ADS124S18_SEQUENCER_CFG_ADDRESS, &s_shadow.general.sequencer_cfg, seq);

    for (i = 0U; (i < 3U) && (status == ADS_OK); i++)
    {
        status = write_reg_shadowed(hw, ADS124S18_PAGE_GENERAL, (uint8_t)(ADS124S18_SEQUENCE_STEP_EN_0_ADDRESS + i),
                                    &s_shadow.general.sequence_step_en[i], (uint8_t)(step_mask >> (8U * i)));
    }
    return status;
}

status_t ins_drv_ads124s18_read_status(const ads124s18_hw_t *hw, uint8_t *status_msb, uint8_t *status_lsb)
{
    status_t status;

    if (status_msb != NULL)
    {
        status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_STATUS_MSB_ADDRESS, &s_shadow.general.status_msb);
        if (status != ADS_OK)
        {
            return status;
        }
        *status_msb = s_shadow.general.status_msb;
    }
    if (status_lsb != NULL)
    {
        status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_STATUS_LSB_ADDRESS, &s_shadow.general.status_lsb);
        if (status != ADS_OK)
        {
            return status;
        }
        *status_lsb = s_shadow.general.status_lsb;
    }
    return ADS_OK;
}

status_t ins_drv_ads124s18_read_gpio(const ads124s18_hw_t *hw, uint8_t gpio, bool *data)
{
    status_t status;

    if ((data == NULL) || (gpio > 7U))
    {
        return ADS_ERR;
    }

    status = ins_drv_ads124s18_read_register(hw, ADS124S18_PAGE_GENERAL, ADS124S18_GPIO_DATA_INPUT_ADDRESS, &s_shadow.general.gpio_data_input);
    if (status == ADS_OK)
    {
        *data = ((s_shadow.general.gpio_data_input & ADS124S18_GPIO_DATA_INPUT_MASK(gpio)) != 0U);
    }
    return status;
}
