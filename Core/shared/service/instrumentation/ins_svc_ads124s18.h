/*
 * ins_svc_ads124s18.h
 *
 * Service layer for the single ADS124S18 on the instrumentation board.
 *
 * How it works:
 *  - Every enabled channel gets its own sequencer step (step number = channel id), set up as
 *    single ended against AVSS with the internal reference, SINC3, OSR 8, speed mode 3.
 *  - A sweep (ins_svc_ads124s18_update) starts the sequencer once, then polls the DRDY bit of the
 *    STATUS header and files each result by its step indicator. The ADC does not buffer results,
 *    so a result must be read before the next conversion finishes (about 53 us at these settings).
 *    That is why the sweep busy-polls for about 1 ms instead of sleeping.
 *  - ins_svc_ads124s18_get_analog_voltage() returns the value from the latest sweep.
 *
 *  Author: S Tremblay
 */

#ifndef SERVICE_INS_SVC_ADS124S18_H_
#define SERVICE_INS_SVC_ADS124S18_H_

#include "ins_config.h"
#include "ins_config_sensor_id.h"
#include <stdint.h>
#include <stdbool.h>

#include "com_typ_common.h"

/*============================================================================*/
/* Conversion constants                                                       */
/*============================================================================*/

/* Linear correction applied after scaling. These were tuned for the ADS124S08 board, recalibrate. */
#define ADS124S18_SCALING_FACTOR 1.01686060601
#define ADS124S18_OFFSET_FACTOR  0.008060606060

#ifndef ADS124S18_INTERNAL_VREF_V
#define ADS124S18_INTERNAL_VREF_V   2.5f    /* ADC_CFG.REF_VAL = 1b, set by the service init */
#endif

/* PGA gain for every channel. Keep the two in sync. Signals are 0 to 2.45V, so gain 1 with 2.5V ref. */
#define INS_ADC_PGA_GAIN            ADS124S18_PGA_GAIN_1
#define INS_ADC_PGA_GAIN_VALUE      1.0f

/* 1 = unipolar straight binary coding (0 to VREF/gain over the full 24 bits), 0 = two's complement */
#ifndef INS_ADC_UNIPOLAR
#define INS_ADC_UNIPOLAR            1
#endif

/*============================================================================*/
/* Timing                                                                     */
/*============================================================================*/

/* Period of the RTOS task. One sweep keeps the CPU busy for about 1 ms of every period. */
#ifndef INS_ADC_TASK_PERIOD_MS
#define INS_ADC_TASK_PERIOD_MS      10U
#endif

/* A sweep that has not collected every enabled channel after this long fails */
#ifndef INS_ADC_SWEEP_TIMEOUT_MS
#define INS_ADC_SWEEP_TIMEOUT_MS    5U
#endif

/*============================================================================*/
/* API                                                                        */
/*============================================================================*/

status_t ins_svc_ads124s18_init(void);

/* One sweep over all enabled channels. Blocks (busy polls) for about 1 ms. */
status_t ins_svc_ads124s18_update(void);

/* RTOS task body: runs a sweep every INS_ADC_TASK_PERIOD_MS using osDelayUntil. Pass to osThreadNew. */
void ins_svc_ads124s18_task(void *argument);

/* Latest value from the last sweep that included this channel. Fails if there is none yet. */
status_t ins_svc_ads124s18_get_analog_voltage(const ins_channel_id_t channel_id, float *voltage);

const ins_channel_config_t *ins_svc_get_channel_config(ins_channel_id_t id);
const ins_channel_id_t *ins_svc_get_channel_id(ins_sensor_id_t id);

#endif /* SERVICE_INS_SVC_ADS124S18_H_ */
