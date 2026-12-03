/* Host model of hardware-facing stop/start behavior, not an electrical test.
 * Run each named case in a new process so app static state starts as at boot. */
#include "main.h"
#include "hb_app.h"
#include "hb_config.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

TIM_TypeDef fake_tim1;
ADC_TypeDef fake_adc1;
RCC_TypeDef fake_rcc;
ADC_HandleTypeDef hadc1;
TIM_HandleTypeDef htim1;
static uint32_t now_ms, irq_mask, raw_adc = 2048U, pclk2 = 72000000U;
static unsigned adc_starts, timer_starts, calibrations, sample_number;
static HAL_StatusTypeDef adc_start_result = HAL_OK;
static HAL_StatusTypeDef timer_start_result = HAL_OK;

static uint32_t moe(void) { return TIM1->BDTR & TIM_BDTR_MOE; }
uint32_t HAL_RCC_GetPCLK2Freq(void) { return pclk2; }
uint32_t HAL_GetTick(void) { return now_ms; }
uint32_t __get_PRIMASK(void) { return irq_mask; }
void __disable_irq(void) { irq_mask = 1U; }
void __set_PRIMASK(uint32_t mask) { irq_mask = mask; }
void __WFI(void) { }

HAL_StatusTypeDef HAL_TIM_PWM_ConfigChannel(TIM_HandleTypeDef *timer,
                                          const TIM_OC_InitTypeDef *config,
                                          uint32_t channel)
{
    assert(timer->Instance == TIM1 && channel == TIM_CHANNEL_4);
    assert(moe() == 0U);
    assert(config->OCMode == TIM_OCMODE_PWM2);
    assert(config->Pulse == HB_ADC_TRIGGER_TICKS);
    assert(config->OCPolarity == TIM_OCPOLARITY_HIGH);
    timer->Instance->CCR4 = config->Pulse;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_TIMEx_MasterConfigSynchronization(
    TIM_HandleTypeDef *timer, const TIM_MasterConfigTypeDef *config)
{
    assert(timer->Instance == TIM1 && moe() == 0U);
    assert(config->MasterOutputTrigger == TIM_TRGO_OC4REF);
    assert(config->MasterOutputTrigger2 == TIM_TRGO2_RESET);
    assert(config->MasterSlaveMode == TIM_MASTERSLAVEMODE_DISABLE);
    return HAL_OK;
}

HAL_StatusTypeDef HAL_ADCEx_Calibration_Start(ADC_HandleTypeDef *adc, uint32_t mode)
{
    assert(adc->Instance == ADC1 && mode == ADC_SINGLE_ENDED);
    assert(moe() == 0U);
    calibrations++;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_ADC_Start_IT(ADC_HandleTypeDef *adc)
{
    assert(adc->Instance == ADC1 && moe() == 0U);
    adc_starts++;
    return adc_start_result;
}
HAL_StatusTypeDef HAL_TIM_Base_Start(TIM_HandleTypeDef *timer)
{
    assert(timer->Instance == TIM1 && moe() == 0U);
    timer_starts++;
    return timer_start_result;
}
uint32_t HAL_ADC_GetValue(ADC_HandleTypeDef *adc)
{
    assert(adc->Instance == ADC1);
    return raw_adc;
}

static void setup_registers(void)
{
    memset(&fake_tim1, 0, sizeof fake_tim1);
    memset(&fake_adc1, 0, sizeof fake_adc1);
    memset(&fake_rcc, 0, sizeof fake_rcc);
    memset(&hadc1, 0, sizeof hadc1);
    htim1.Instance = TIM1;
    hadc1.Instance = ADC1;
    hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV2;
    hadc1.Init.Resolution = ADC_RESOLUTION_12B;
    hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    hadc1.Init.ScanConvMode = ADC_SCAN_DISABLE;
    hadc1.Init.NbrOfConversion = 1U;
    hadc1.Init.ExternalTrigConv = ADC_EXTERNALTRIGCONV_T1_TRGO;
    hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_RISING;
    TIM1->ARR = HB_PWM_PERIOD_TICKS - 1U;
    TIM1->CCMR1 = 0x00006060U; /* CH1 and CH2 both PWM1, output mode */
    TIM1->BDTR = TIM_BDTR_OSSI | TIM_BDTR_OSSR | HB_DEADTIME_TICKS;
    ADC1->SQR1 = 1U << ADC_SQR1_SQ1_Pos;
}

static void sample(uint16_t raw)
{
    raw_adc = raw;
    now_ms = sample_number++ / (HB_PWM_HZ / 1000U);
    HAL_ADC_ConvCpltCallback(&hadc1);
}

static void calibrate(void)
{
    assert(hb_status.faults == 0U && moe() == 0U);
    for (unsigned k = 0; k < HB_SENSOR_SETTLE_SAMPLES + HB_OFFSET_SAMPLES; ++k) {
        sample(2048U);
        assert(moe() == 0U && hb_status.gates_enabled == 0U);
    }
    assert(hb_status.state == HB_STATE_IDLE);
    assert(hb_status.calibrated == 1U);
    assert(hb_status.offset_count == 2048.0f);
    sample(2048U); /* Fresh idle run=0 after calibration permits a later start. */
}

static void request_start(void)
{
    hb_request.current_A = 0.2f;
    hb_request.run = 1U;
    sample(2048U);
}

static void finish_sensor_settle(void)
{
    for (unsigned k = 0; k < HB_SENSOR_SETTLE_SAMPLES; ++k) sample(2041U);
    assert(hb_status.state == HB_STATE_OFFSET_CALIBRATION);
    assert(hb_status.offset_attempt == 0U);
    assert(hb_status.offset_min_count == 0U && hb_status.offset_max_count == 0U);
    assert(hb_status.rejected_span_count == 0U);
}

/* Put the second extreme in the last sample so the diagnostics can be
 * checked both during collection and just after the window decision. */
static void offset_window(unsigned attempt, uint16_t low, uint16_t middle, uint16_t high)
{
    sample(low);
    assert(hb_status.offset_attempt == attempt);
    assert(hb_status.offset_min_count == low && hb_status.offset_max_count == low);
    for (unsigned k = 1U; k < HB_OFFSET_SAMPLES - 1U; ++k) {
        sample(middle);
        assert(hb_status.gates_enabled == 0U && moe() == 0U);
    }
    assert(hb_status.calibrated == 0U && hb_status.faults == 0U);
    assert(hb_status.offset_min_count == low && hb_status.offset_max_count == middle);
    sample(high);
    assert(hb_status.gates_enabled == 0U && moe() == 0U);
}

static void check_latched(uint32_t cause)
{
    assert((hb_status.faults & cause) != 0U);
    assert(hb_status.state == HB_STATE_FAULT);
    assert(hb_status.gates_enabled == 0U && moe() == 0U);
    assert(TIM1->CCR1 == 0U && TIM1->CCR2 == 0U);
    hb_request.current_A = 0.1f;
    hb_request.run = 1U;
    sample(2048U);
    assert((hb_status.faults & cause) != 0U && moe() == 0U);
}

/* Fixed-duty checks observe the App's compare register writes. Hardware
 * shadow-register latching and electrical waveforms remain outside this model. */
static void assert_outputs_off(void)
{
    assert(moe() == 0U && hb_status.gates_enabled == 0U);
    assert(TIM1->CCR1 == 0U && TIM1->CCR2 == 0U);
    assert(TIM1->CCR4 == HB_ADC_TRIGGER_TICKS);
    assert(hb_status.duty == 0.0f && hb_status.faults == 0U);
}

static void request_duty(float duty)
{
    hb_request.mode = HB_MODE_DUTY;
    hb_request.duty = duty;
    hb_request.run = 1U;
    sample(2048U);
}

static void finish_bootstrap(void)
{
    assert(hb_status.state == HB_STATE_BOOTSTRAP && moe() != 0U);
    for (unsigned k = 0; k < HB_BOOTSTRAP_SAMPLES; ++k) {
        assert(TIM1->CCR1 == 0U && TIM1->CCR2 == 0U);
        sample(2048U);
    }
    assert(hb_status.state == HB_STATE_RUNNING && hb_status.duty == 0.0f);
    sample(2048U);
}

static void assert_duty_compare(float signed_duty)
{
    const float magnitude = signed_duty < 0.0f ? -signed_duty : signed_duty;
    const uint32_t expected = (uint32_t)(magnitude * (float)HB_PWM_PERIOD_TICKS);
    assert(hb_status.state == HB_STATE_RUNNING && hb_status.faults == 0U);
    assert(moe() != 0U && hb_status.gates_enabled == 1U);
    assert(hb_status.duty == magnitude);
    assert(hb_status.reference_A == 0.0f); /* Open loop does not reuse the current ramp. */
    assert(TIM1->CCR1 == (signed_duty > 0.0f ? expected : 0U));
    assert(TIM1->CCR2 == (signed_duty < 0.0f ? expected : 0U));
    assert((TIM1->CR1 & TIM_CR1_UDIS) == 0U);
    const uint32_t phase = expected > HB_PWM_PERIOD_TICKS / 2U
        ? HB_ADC_ON_TRIGGER_TICKS : HB_ADC_TRIGGER_TICKS;
    assert(TIM1->CCR4 == phase);
}

static void hold_interlock(unsigned samples)
{
    for (unsigned k = 0; k < samples; ++k) {
        sample(2048U);
        assert(hb_status.state == HB_STATE_IDLE);
        assert_outputs_off();
    }
}

static void fixed_duty_case(const char *name)
{
    calibrate();
    if (strcmp(name, "duty_guard") == 0) {
        request_duty(-0.25f);
        if (HB_HARDWARE_VERIFIED == 0U) {
            check_latched(HB_FAULT_NOT_VERIFIED);
        } else {
            finish_bootstrap();
            assert_duty_compare(-0.25f);
        }
        return;
    }
    if (strncmp(name, "duty_invalid_", 13U) == 0) {
        hb_request.mode = HB_MODE_DUTY;
        hb_request.duty = 0.25f;
        hb_request.run = 1U;
        if (strcmp(name, "duty_invalid_positive") == 0) hb_request.duty = HB_DUTY_MAX + 0.001f;
        else if (strcmp(name, "duty_invalid_negative") == 0) hb_request.duty = -HB_DUTY_MAX - 0.001f;
        else if (strcmp(name, "duty_invalid_nan") == 0) hb_request.duty = NAN;
        else if (strcmp(name, "duty_invalid_pos_inf") == 0) hb_request.duty = INFINITY;
        else if (strcmp(name, "duty_invalid_neg_inf") == 0) hb_request.duty = -INFINITY;
        else if (strcmp(name, "duty_invalid_mode") == 0) hb_request.mode = HB_MODE_VOLTAGE + 1U;
        else if (strcmp(name, "duty_invalid_mode_max") == 0) hb_request.mode = UINT32_MAX;
        else assert(!"Unknown invalid-duty test case");
        sample(2048U);
        check_latched(HB_FAULT_COMMAND);
        return;
    }
    assert(HB_HARDWARE_VERIFIED != 0U);
    if (strcmp(name, "duty_inactive_input") == 0) {
        hb_request.current_A = NAN; /* Not the active input in DUTY mode. */
        request_duty(0.25f);
        finish_bootstrap();
        assert_duty_compare(0.25f);
        hb_request.current_A = INFINITY;
        sample(2048U);
        assert_duty_compare(0.25f);
        hb_request.current_A = -INFINITY;
        sample(2048U);
        assert_duty_compare(0.25f);
        return;
    }
    if (strcmp(name, "duty_inactive_current_mode") == 0) {
        hb_request.mode = HB_MODE_CURRENT;
        hb_request.duty = NAN; /* Not the active input in CURRENT mode. */
        request_start();
        finish_bootstrap();
        for (unsigned k = 0; k < 500U; ++k) sample(2048U);
        assert(hb_status.faults == 0U && TIM1->CCR1 > 0U && TIM1->CCR2 == 0U);
        hb_request.duty = INFINITY;
        sample(2048U);
        assert(hb_status.faults == 0U && moe() != 0U);
        hb_request.duty = -INFINITY;
        sample(2048U);
        assert(hb_status.faults == 0U && moe() != 0U);
        return;
    }

    const float initial = strcmp(name, "duty_negative") == 0 ? -0.25f : 0.25f;
    request_duty(initial);
    finish_bootstrap();
    assert_duty_compare(initial);
    if (strcmp(name, "duty_positive") == 0 || strcmp(name, "duty_negative") == 0) {
        /* Same-direction updates apply directly, without PI/ramp or re-precharge. */
        const float updated = initial > 0.0f ? 0.125f : -0.125f;
        hb_request.duty = updated;
        assert_duty_compare(initial); /* Mailbox write alone does not touch PWM. */
        sample(2048U);
        assert_duty_compare(updated);
        const float duty_sweep[] = {0.50f, 0.501f, HB_DUTY_MAX, 0.50f, HB_DUTY_MAX};
        for (unsigned k = 0; k < sizeof duty_sweep / sizeof duty_sweep[0]; ++k) {
            hb_request.duty = initial > 0.0f ? duty_sweep[k] : -duty_sweep[k];
            sample(2048U);
            assert_duty_compare(hb_request.duty);
        }
        hb_request.run = 0U;
        sample(2048U);
        assert_outputs_off();
    } else if (strcmp(name, "duty_zero") == 0) {
        hb_request.duty = 0.0f;
        sample(2048U);
        assert(hb_status.state == HB_STATE_IDLE);
        assert_outputs_off();
        /* Same direction may re-start after a zero command, with a new bootstrap. */
        hb_request.duty = 0.125f;
        sample(2048U);
        finish_bootstrap();
        assert_duty_compare(0.125f);
    } else if (strcmp(name, "duty_reverse_interlock") == 0) {
        hb_request.duty = -0.25f;
        hold_interlock(HB_BOOTSTRAP_SAMPLES + 2U);
        hb_request.duty = 0.25f; /* Reverting the command must not bypass the lock. */
        hold_interlock(2U);
        hb_request.run = 0U;
        sample(2048U);
        request_duty(-0.25f);
        finish_bootstrap();
        assert_duty_compare(-0.25f);
    } else if (strcmp(name, "duty_zero_reverse_interlock") == 0) {
        hb_request.duty = 0.0f;
        sample(2048U);
        assert_outputs_off();
        hb_request.duty = -0.25f;
        hold_interlock(HB_BOOTSTRAP_SAMPLES + 2U);
        hb_request.run = 0U;
        sample(2048U);
        request_duty(-0.25f);
        finish_bootstrap();
        assert_duty_compare(-0.25f);
    } else if (strcmp(name, "duty_to_current_zero_interlock") == 0) {
        hb_request.mode = HB_MODE_CURRENT;
        hb_request.current_A = 0.0f;
        sample(2048U);
        assert_outputs_off();
        hb_request.current_A = 0.2f;
        hold_interlock(HB_BOOTSTRAP_SAMPLES + 2U);
        hb_request.mode = HB_MODE_DUTY;
        hold_interlock(2U); /* Returning to the old mode cannot bypass the lock. */
        hb_request.run = 0U;
        sample(2048U);
        hb_request.mode = HB_MODE_CURRENT;
        request_start();
        finish_bootstrap();
        assert(hb_status.state == HB_STATE_RUNNING && hb_status.faults == 0U);
    } else if (strcmp(name, "duty_current_to_zero_interlock") == 0) {
        /* Start with DUTY, explicitly stop, then establish a CURRENT session. */
        hb_request.run = 0U;
        sample(2048U);
        hb_request.mode = HB_MODE_CURRENT;
        request_start();
        finish_bootstrap();
        hb_request.mode = HB_MODE_DUTY;
        hb_request.duty = 0.0f;
        sample(2048U);
        assert_outputs_off();
        hb_request.duty = 0.25f;
        hold_interlock(HB_BOOTSTRAP_SAMPLES + 2U);
        hb_request.run = 0U;
        sample(2048U);
        request_duty(0.25f);
        finish_bootstrap();
        assert_duty_compare(0.25f);
    } else if (strcmp(name, "duty_overcurrent") == 0) {
        sample(2420U); /* Within 1.5 A. */
        assert(hb_status.faults == 0U && moe() != 0U);
        sample(2421U); /* First ADC code above 1.5 A for a 2048-count offset. */
        check_latched(HB_FAULT_OVERCURRENT);
    } else if (strcmp(name, "duty_negative_overcurrent") == 0) {
        sample(1675U); /* Absolute current exceeds 1.5 A in the opposite direction. */
        check_latched(HB_FAULT_OVERCURRENT);
    } else if (strcmp(name, "duty_polarity") == 0) {
        sample(1990U); /* ~-0.23 A is opposed to positive duty. */
        check_latched(HB_FAULT_CURRENT_POLARITY);
    } else if (strcmp(name, "duty_rail") == 0) {
        sample(4095U);
        check_latched(HB_FAULT_ADC_RAIL);
    } else if (strcmp(name, "duty_adc_error") == 0) {
        HAL_ADC_ErrorCallback(&hadc1);
        check_latched(HB_FAULT_ADC_DRIVER);
    } else if (strcmp(name, "duty_timeout") == 0) {
        now_ms = hb_status.last_adc_ms + HB_ADC_TIMEOUT_MS + 1U;
        HB_App_SafetyTick1ms();
        check_latched(HB_FAULT_ADC_TIMEOUT);
    } else {
        assert(!"Unknown fixed-duty test case");
    }
}

static void voltage_case(int direction)
{
    calibrate();
    assert(hb_request.mode == HB_MODE_CURRENT && hb_request.voltage_V == 0.0f);
    assert(hb_request.duty_limit == 0.90f && hb_request.current_limit_A == 1.5f);
    hb_request.mode = HB_MODE_VOLTAGE;
    hb_request.voltage_V = direction * 3.0f;
    hb_request.current_A = NAN;
    hb_request.duty = NAN;
    hb_request.run = 1U;
    sample(2048U);
    if (!HB_HARDWARE_VERIFIED) {
        check_latched(HB_FAULT_NOT_VERIFIED);
        return;
    }
    finish_bootstrap();
    assert_duty_compare(direction * 0.25f); /* ±3 V / 12 V. */
    hb_request.voltage_V = direction * 10.8f; /* Use the decimal typed in Live Expressions. */
    sample(2048U);
    assert_duty_compare(direction * 0.90f);
    hb_request.duty_limit = 0.125f;
    sample(2048U);
    assert_duty_compare(direction * 0.125f);

    hb_request.duty = direction * 0.5f;
    hb_request.mode = HB_MODE_DUTY;
    hold_interlock(HB_BOOTSTRAP_SAMPLES + 1U);
    hb_request.run = 0U;
    sample(2048U);
    request_duty(direction * 0.5f);
    finish_bootstrap();
    assert_duty_compare(direction * 0.125f);
    hb_request.current_limit_A = 0.4f;
    sample(direction > 0 ? 2168U : 1928U); /* ±0.48 A, beneath hard trip. */
    check_latched(HB_FAULT_OVERCURRENT);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    const char *name = argv[1];
    setup_registers();
    if (strcmp(name, "bad_mode") == 0) TIM1->CCMR1 |= 0x00001000U; /* CH2 PWM2 */
    if (strcmp(name, "bad_rank") == 0) ADC1->SQR1 = 2U << ADC_SQR1_SQ1_Pos;
    if (strcmp(name, "bad_differential") == 0) ADC1->DIFSEL = 1U << 1U;
    if (strcmp(name, "bad_clock") == 0) RCC->CFGR3 = RCC_CFGR3_TIM1SW;
    if (strcmp(name, "bad_frequency") == 0) pclk2 = 36000000U;
    if (strcmp(name, "apb_prescaler") == 0) {
        RCC->CFGR = 0x00002000U; /* PPRE2 divisor >1 => timer clock doubles. */
        pclk2 = 36000000U;
    }
    if (strcmp(name, "adc_start_failure") == 0) adc_start_result = HAL_ERROR;
    if (strcmp(name, "timer_start_failure") == 0) timer_start_result = HAL_ERROR;
    HB_App_Init();

    if (strcmp(name, "voltage_positive") == 0 || strcmp(name, "voltage_negative") == 0) {
        voltage_case(strcmp(name, "voltage_positive") == 0 ? 1 : -1);
    } else if (strncmp(name, "duty_", 5U) == 0) {
        fixed_duty_case(name);
    } else if (strncmp(name, "bad_", 4U) == 0) {
        assert(hb_status.faults == HB_FAULT_CONFIGURATION);
        assert(moe() == 0U && adc_starts == 0U && timer_starts == 0U);
    } else if (strcmp(name, "adc_start_failure") == 0) {
        assert(adc_starts == 1U && timer_starts == 0U);
        check_latched(HB_FAULT_ADC_DRIVER);
    } else if (strcmp(name, "timer_start_failure") == 0) {
        assert(adc_starts == 1U && timer_starts == 1U);
        check_latched(HB_FAULT_CONFIGURATION);
    } else if (strcmp(name, "init") == 0 || strcmp(name, "apb_prescaler") == 0) {
        assert(adc_starts == 1U && timer_starts == 1U && calibrations == 1U);
        assert(moe() == 0U && hb_status.faults == 0U);
        assert(TIM1->CCR4 == HB_ADC_TRIGGER_TICKS);
        assert((TIM1->CCMR2 & TIM_CCMR2_OC4PE) != 0U);
        assert((TIM1->CCER & 0x55U) == 0x55U); /* Four connected outputs enabled,
                                              * all still gated off by MOE. */
        calibrate();
    } else if (strcmp(name, "offset_retry") == 0 || strcmp(name, "offset_retry_fault") == 0) {
        hb_request.current_A = 0.2f;
        hb_request.run = 1U; /* A held start request must not arm during or after the retry. */
        finish_sensor_settle();
        offset_window(1U, 2005U, 2041U, 2083U);
        assert(hb_status.state == HB_STATE_OFFSET_CALIBRATION);
        assert(hb_status.calibrated == 0U && hb_status.faults == 0U);
        assert(hb_status.rejected_span_count == 78U);
        if (strcmp(name, "offset_retry") == 0) {
            offset_window(2U, 2056U, 2056U, 2056U);
            assert(hb_status.offset_count == 2056.0f && hb_status.calibrated == 1U);
            sample(2056U);
            assert(hb_status.state == HB_STATE_IDLE && hb_status.faults == 0U);
            assert(hb_status.gates_enabled == 0U && moe() == 0U);
        } else {
            offset_window(2U, 2005U, 2041U, 2083U);
            assert(hb_status.offset_min_count == 2005U && hb_status.offset_max_count == 2083U);
            assert(hb_status.calibrated == 0U && hb_status.faults == HB_FAULT_OFFSET);
            check_latched(HB_FAULT_OFFSET);
        }
        assert(hb_status.offset_attempt == 2U && hb_status.rejected_span_count == 78U);
    } else if (strcmp(name, "offset_wide_fault") == 0 || strcmp(name, "offset_mean_fault") == 0) {
        finish_sensor_settle();
        if (strcmp(name, "offset_wide_fault") == 0) {
            /* Same 78-count span as above, but one extreme is 72 counts above the mean. */
            offset_window(1U, 2035U, 2041U, 2113U);
        } else {
            /* Individually mild excursions must not allow a retry of an out-of-range mean. */
            offset_window(1U, 1680U, 1720U, 1760U);
        }
        assert(hb_status.faults == HB_FAULT_OFFSET && hb_status.calibrated == 0U);
        assert(hb_status.offset_attempt == 1U && hb_status.rejected_span_count == 0U);
        check_latched(HB_FAULT_OFFSET);
    } else if (strcmp(name, "rail_snapshot") == 0) {
        sample(111U);
        assert(hb_status.faults == HB_FAULT_ADC_RAIL && hb_status.fault_adc_raw == 111U);
        assert(hb_status.offset_attempt == 0U && hb_status.calibrated == 0U);
        check_latched(HB_FAULT_ADC_RAIL); /* Feeds 2048 after the fault. */
        HAL_ADC_ErrorCallback(&hadc1);
        assert(hb_status.faults == (HB_FAULT_ADC_RAIL | HB_FAULT_ADC_DRIVER));
        assert(hb_status.adc_raw == 2048U && hb_status.fault_adc_raw == 111U);
    } else if (strcmp(name, "polarity_snapshot") == 0) {
        calibrate();
        request_start();
        assert(moe() != 0U);
        sample(1990U); /* Negative raw current below -0.2 A for a positive request. */
        assert(hb_status.faults == HB_FAULT_CURRENT_POLARITY && hb_request.run == 0U);
        check_latched(HB_FAULT_CURRENT_POLARITY);
        assert(hb_status.adc_raw == 2048U && hb_status.fault_adc_raw == 1990U);
    } else if (strcmp(name, "guard") == 0) {
        calibrate();
        request_start();
        if (HB_HARDWARE_VERIFIED == 0U) {
            check_latched(HB_FAULT_NOT_VERIFIED);
        } else {
            assert(hb_status.state == HB_STATE_BOOTSTRAP && moe() != 0U);
            assert(TIM1->CCR1 == 0U && TIM1->CCR2 == 0U);
        }
    } else if (strcmp(name, "run_stop") == 0) {
        assert(HB_HARDWARE_VERIFIED != 0U);
        calibrate();
        request_start();
        for (unsigned k = 0; k < HB_BOOTSTRAP_SAMPLES; ++k) {
            assert(moe() != 0U && TIM1->CCR1 == 0U && TIM1->CCR2 == 0U);
            sample(2048U);
        }
        assert(hb_status.state == HB_STATE_RUNNING && hb_status.duty == 0.0f);
        for (unsigned k = 0; k < 500U; ++k) sample(2048U);
        assert(TIM1->CCR1 > 0U && TIM1->CCR2 == 0U && moe() != 0U);
        hb_request.run = 0U;
        sample(2048U);
        assert(moe() == 0U && hb_status.state == HB_STATE_IDLE);
        assert(TIM1->CCR1 == 0U && TIM1->CCR2 == 0U);
        assert(hb_status.duty == 0.0f && hb_status.gates_enabled == 0U);
        assert(adc_starts == 1U && timer_starts == 1U);
    } else if (strcmp(name, "reverse") == 0) {
        assert(HB_HARDWARE_VERIFIED != 0U);
        calibrate();
        hb_request.current_A = -0.2f;
        hb_request.run = 1U;
        sample(2048U);
        assert(hb_status.state == HB_STATE_BOOTSTRAP && moe() != 0U);
        assert(TIM1->CCR1 == 0U && TIM1->CCR2 == 0U);
        for (unsigned k = 0; k < HB_BOOTSTRAP_SAMPLES + 500U; ++k) sample(2048U);
        assert(TIM1->CCR1 == 0U && TIM1->CCR2 > 0U && hb_status.reference_A < 0.0f);

        hb_request.current_A = 0.2f;
        sample(2048U);
        assert(moe() == 0U && TIM1->CCR1 == 0U && TIM1->CCR2 == 0U);
        for (unsigned k = 0; k < HB_BOOTSTRAP_SAMPLES + 1U; ++k) sample(2048U);
        assert(hb_status.state == HB_STATE_IDLE && hb_status.faults == 0U && moe() == 0U);
        hb_request.run = 0U;
        sample(2048U);
        request_start();
        assert(hb_status.state == HB_STATE_BOOTSTRAP && moe() != 0U);

        hb_request.current_A = 0.0f;
        sample(2048U);
        assert(hb_status.state == HB_STATE_IDLE && moe() == 0U);
        hb_request.current_A = -0.2f;
        sample(2048U);
        assert(hb_status.state == HB_STATE_IDLE && hb_status.faults == 0U && moe() == 0U);
    } else if (strcmp(name, "adc_error") == 0) {
        calibrate();
        if (HB_HARDWARE_VERIFIED != 0U) request_start();
        HAL_ADC_ErrorCallback(&hadc1);
        check_latched(HB_FAULT_ADC_DRIVER);
    } else if (strcmp(name, "adc_timeout") == 0) {
        calibrate();
        if (HB_HARDWARE_VERIFIED != 0U) request_start();
        now_ms = hb_status.last_adc_ms + HB_ADC_TIMEOUT_MS;
        HB_App_SafetyTick1ms();
        assert(hb_status.faults == 0U); /* Strictly greater than 3 ms. */
        ++now_ms;
        HB_App_SafetyTick1ms();
        assert(irq_mask == 0U);
        check_latched(HB_FAULT_ADC_TIMEOUT);
    } else if (strcmp(name, "emergency") == 0) {
        calibrate();
        if (HB_HARDWARE_VERIFIED != 0U) request_start();
        HB_App_EmergencyStop();
        assert(irq_mask == 0U);
        check_latched(HB_FAULT_PLATFORM);
    } else if (strcmp(name, "primask") == 0) {
        irq_mask = 1U;
        HB_App_SafetyTick1ms();
        assert(irq_mask == 1U);
        HB_App_EmergencyStop();
        assert(irq_mask == 1U);
    } else {
        (void)fprintf(stderr, "Unknown app test case: %s\n", name);
        return 2;
    }
    (void)printf("PASS app verified=%u case=%s\n", (unsigned)HB_HARDWARE_VERIFIED, name);
    return 0;
}
