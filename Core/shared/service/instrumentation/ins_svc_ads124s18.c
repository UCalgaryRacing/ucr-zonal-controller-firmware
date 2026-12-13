/*
 * ins_svc_ads124s18.c
 *
 *  Author: S Tremblay
 */

#include "ins_svc_ads124s18.h"
#include <string.h>
#include <stdbool.h>
#include "cmsis_os2.h"

#include "../../driver/instrumentation/ins_drv_ads124s18.h"
#include "../../driver/instrumentation/ins_drv_ads124s18_regs.h"

/* TODO: replace with your general failure status_t value, only ERROR_INVALID_PARAM is known to exist */
#ifndef INS_SVC_STATUS_ERROR
#define INS_SVC_STATUS_ERROR    ERROR_INVALID_PARAM
#endif

/* Channel id is used directly as the sequencer step number */
_Static_assert(INS_TOTAL_NUM_CHANNEL <= ADS124S18_NUM_STEPS, "more channels than sequencer steps");

/*============================================================================*/
/* Private State                                                              */
/*============================================================================*/

static float ins_array_values[INS_TOTAL_NUM_CHANNEL];   /* latest voltage per channel */
static bool ins_value_valid[INS_TOTAL_NUM_CHANNEL];

static bool ins_initialized = false;
static uint32_t ins_enabled_steps = 0U;                 /* bit n = channel n is part of the sweep */
static uint8_t ins_first_step = 0U;

/*============================================================================*/
/* Private Function Prototype                                                 */
/*============================================================================*/
static float ins_svc_raw_to_pin_voltage(const uint8_t *data_buffer);
static float ins_svc_pin_voltage_to_final_adjusted_voltage(float pin_voltage);
static const ads124s18_hw_t *ins_svc_get_hw(void);
static uint32_t ins_svc_ms_to_ticks(uint32_t ms);

/*============================================================================*/
/* Private Function Definitions                                               */
/*============================================================================*/

static const ads124s18_hw_t *ins_svc_get_hw(void)
{
    return &ins_adc_array[INS_ADC_1];
}

static uint32_t ins_svc_ms_to_ticks(uint32_t ms)
{
    const uint32_t ticks = (uint32_t)(((uint64_t)ms * osKernelGetTickFreq()) / 1000U);

    return (ticks == 0U) ? 1U : ticks;
}

/* 24 bit result (MSB first) to the voltage at the ADC pin */
static float ins_svc_raw_to_pin_voltage(const uint8_t *data_buffer)
{
    const uint32_t raw = ((uint32_t)data_buffer[0] << 16) | ((uint32_t)data_buffer[1] << 8) | (uint32_t)data_buffer[2];

#if INS_ADC_UNIPOLAR
    /* straight binary: 0 to VREF / gain maps to 0 to 2^24 */
    return ((float)raw * ADS124S18_INTERNAL_VREF_V) / (INS_ADC_PGA_GAIN_VALUE * 16777216.0f);
#else
    /* 24 bit two's complement: sign extend to 32 bit, full scale is +-VREF / gain = +-2^23 */
    int32_t raw_int = (int32_t)raw;

    if ((raw & 0x800000U) != 0U)
    {
        raw_int -= 16777216;
    }
    return ((float)raw_int * ADS124S18_INTERNAL_VREF_V) / (INS_ADC_PGA_GAIN_VALUE * 8388608.0f);
#endif
}

/* undo the input divider on the board, then the linear correction */
static float ins_svc_pin_voltage_to_final_adjusted_voltage(float pin_voltage)
{
    const float scaled_voltage = pin_voltage * INS_SCALING_FACTOR;

    return (scaled_voltage - (float)ADS124S18_OFFSET_FACTOR) / (float)ADS124S18_SCALING_FACTOR;
}

const ins_channel_config_t *ins_svc_get_channel_config(ins_channel_id_t id)
{
    return &ins_default_config[id];
}

const ins_channel_id_t *ins_svc_get_channel_id(ins_sensor_id_t id)
{
    return &ins_sensor_config[id].channel_id;
}

/*============================================================================*/
/* Public Function Definitions                                                */
/*============================================================================*/
status_t ins_svc_ads124s18_init(void)
{
    const ads124s18_hw_t *hw = ins_svc_get_hw();
    status_t status;

    ins_initialized = false;
    ins_enabled_steps = 0U;
    (void)memset(ins_value_valid, 0, sizeof(ins_value_valid));

    if (hw->is_en != true)  // ADC not being used
    {
        return OK;
    }

    ins_drv_ads124s18_cs_high(hw);
    ins_drv_ads124s18_reset_module();

    status = ins_drv_ads124s18_init_device(hw);
    if (status != OK)
    {
        return status;
    }

    /* internal 2.5V reference, speed mode 3, no global chop */
    status = ins_drv_ads124s18_configure_adc(hw, ADS124S18_INTERNAL_REF_2_5V, ADS124S18_SPEED_MODE_3, ADS124S18_GLOBAL_CHOP_DISABLED);
    if (status != OK)
    {
        return status;
    }

    /* one step per enabled channel, step number = channel id */
    for (uint8_t id = 0U; id < (uint8_t)INS_TOTAL_NUM_CHANNEL; id++)
    {
        const ins_channel_config_t *channel_config = ins_svc_get_channel_config((ins_channel_id_t)id);

        if ((channel_config->is_en != true) || (channel_config->hw != hw))
        {
            continue;
        }

        const ADS124S18_step_config_t step_config =
        {
            .pos_pin = channel_config->input_pos_pin,
            .neg_pin = channel_config->input_neg_pin,   /* ADS124S18_AVSS for single ended */
            .gain = INS_ADC_PGA_GAIN,
            .reference = ADS124S18_REF_INTERNAL,
            .refp_buffer = ADS124S18_REF_BUF_DISABLED,  /* must be off for the internal reference */
            .refn_buffer = ADS124S18_REF_BUF_DISABLED,
            .filter_mode = ADS124S18_FILTER_SINC3,
            .filter_osr = ADS124S18_OSR_8,
            .coding = INS_ADC_UNIPOLAR ? ADS124S18_CODING_UNIPOLAR_STRAIGHT_BINARY : ADS124S18_CODING_TWOS_COMPLEMENT,
            .num_conversions = 1U,
            .delay = 0U
        };

        status = ins_drv_ads124s18_configure_step(hw, id, &step_config);
        if (status != OK)
        {
            return status;
        }
        ins_enabled_steps |= ((uint32_t)1U << id);
    }

    if (ins_enabled_steps == 0U)
    {
        return INS_SVC_STATUS_ERROR;
    }

    for (ins_first_step = 0U; (ins_enabled_steps & ((uint32_t)1U << ins_first_step)) == 0U; ins_first_step++)
    {
    }

    /* run every enabled step once per start, from the first one up */
    status = ins_drv_ads124s18_configure_sequence(hw, ADS124S18_SEQ_MODE_SEQUENCE_ONCE, ADS124S18_STOP_AFTER_SEQUENCE, ins_enabled_steps);
    if (status != OK)
    {
        return status;
    }

    /* the STATUS header carries the step indicator and the DRDY bit, the DRDY pin is not wired */
    status = ins_drv_ads124s18_set_status_header(hw, true);
    if (status != OK)
    {
        return status;
    }

    ins_initialized = true;
    return OK;
}

status_t ins_svc_ads124s18_update(void)
{
    const ads124s18_hw_t *hw = ins_svc_get_hw();
    const uint32_t timeout_ticks = ins_svc_ms_to_ticks(INS_ADC_SWEEP_TIMEOUT_MS);
    uint32_t remaining = ins_enabled_steps;
    uint8_t raw[ADS124S18_RAW_DATA_BYTES];
    uint8_t step;
    bool is_new;
    status_t status;

    if (!ins_initialized)
    {
        return INS_SVC_STATUS_ERROR;
    }

    /* read out any result left over from an earlier sweep so it cannot be mistaken for a new one */
    status = ins_drv_ads124s18_read_conversion_data(hw, raw, &step, &is_new);
    if (status != OK)
    {
        return status;
    }

    status = ins_drv_ads124s18_start_conversions(hw, ins_first_step);
    if (status != OK)
    {
        return status;
    }

    const uint32_t start = osKernelGetTickCount();

    while (remaining != 0U)
    {
        status = ins_drv_ads124s18_read_conversion_data(hw, raw, &step, &is_new);
        if (status != OK)
        {
            return status;
        }

        if (is_new && (step < (uint8_t)INS_TOTAL_NUM_CHANNEL) && ((remaining & ((uint32_t)1U << step)) != 0U))
        {
            ins_array_values[step] = ins_svc_pin_voltage_to_final_adjusted_voltage(ins_svc_raw_to_pin_voltage(raw));
            ins_value_valid[step] = true;
            remaining &= ~((uint32_t)1U << step);
        }
        else if ((uint32_t)(osKernelGetTickCount() - start) >= timeout_ticks)
        {
            return INS_SVC_STATUS_ERROR;
        }
    }

    return OK;
}

void ins_svc_ads124s18_task(void *argument)
{
    const uint32_t period_ticks = ins_svc_ms_to_ticks(INS_ADC_TASK_PERIOD_MS);
    uint32_t next_wake = osKernelGetTickCount();

    (void)argument;

    for (;;)
    {
        (void)ins_svc_ads124s18_update();   /* a failed sweep keeps the previous values */

        next_wake += period_ticks;
        (void)osDelayUntil(next_wake);      /* sleeps without blocking other tasks */
    }
}

status_t ins_svc_ads124s18_get_analog_voltage(ins_channel_id_t channel_id, float *voltage)
{
    if ((channel_id >= INS_TOTAL_NUM_CHANNEL) || (voltage == NULL))
    {
        return ERROR_INVALID_PARAM;
    }
    if (!ins_value_valid[channel_id])
    {
        return INS_SVC_STATUS_ERROR;   /* channel disabled or no sweep has completed yet */
    }

    *voltage = ins_array_values[channel_id];
    return OK;
}
