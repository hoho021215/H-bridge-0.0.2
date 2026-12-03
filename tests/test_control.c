#include "hb_control.h"
#include "hb_config.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void calibrate(HB_Control *c, uint32_t verified)
{
    HB_Control_Init(c, verified);
    for (uint32_t i = 0; i < HB_SENSOR_SETTLE_SAMPLES + HB_OFFSET_SAMPLES; ++i) {
        HB_Control_Step(c, 2048U, 0.0f, 0U);
        assert(c->gates_enabled == 0U);
    }
    assert(c->calibrated == 1U && c->faults == 0U);
    assert(c->state == HB_STATE_IDLE && c->offset_count == 2048.0f);
    HB_Control_Step(c, 2048U, 0.0f, 0U); /* Explicit idle run-low. */
}

static void test_calibration_and_interlock(void)
{
    HB_Control c;
    HB_Control_Init(&c, 1U);
    for (uint32_t k = 0; k < HB_SENSOR_SETTLE_SAMPLES + HB_OFFSET_SAMPLES + 10U; ++k)
        HB_Control_Step(&c, 2048U, 0.1f, 1U);
    assert(c.calibrated == 1U && c.state == HB_STATE_IDLE);
    assert(c.gates_enabled == 0U); /* Held-high request cannot auto-start. */
    HB_Control_Step(&c, 2048U, 0.1f, 0U);
    HB_Control_Step(&c, 2048U, 0.1f, 1U);
    assert(c.state == HB_STATE_BOOTSTRAP && c.gates_enabled == 1U);
    for (uint32_t k = 0; k < HB_BOOTSTRAP_SAMPLES; ++k) {
        assert(c.duty == 0.0f);
        HB_Control_Step(&c, 2048U, 0.1f, 1U);
    }
    assert(c.state == HB_STATE_RUNNING && c.duty == 0.0f);
    HB_Control_Step(&c, 2048U, 0.1f, 1U);
    assert(c.reference_A > 0.0f && c.duty > 0.0f);
    HB_Control_Step(&c, 2048U, 0.1f, 0U);
    assert(c.state == HB_STATE_IDLE && c.gates_enabled == 0U && c.duty == 0.0f);
    HB_Control_Step(&c, 2048U, 0.1f, 1U);
    assert(c.state == HB_STATE_BOOTSTRAP); /* Every restart recharges. */
    puts("PASS zero calibration, no auto-start, precharge and restart");
}

static void test_faults(void)
{
    HB_Control c;
    calibrate(&c, 0U);
    HB_Control_Step(&c, 2048U, 0.1f, 1U);
    assert(c.faults == HB_FAULT_NOT_VERIFIED && c.gates_enabled == 0U);
    HB_Control_Step(&c, 2048U, 0.0f, 0U);
    assert(c.state == HB_STATE_FAULT); /* Stays latched. */
    calibrate(&c, 1U);
    HB_Control_Step(&c, 2421U, 0.1f, 1U); /* +373 counts, just above 1.5 A. */
    assert(c.faults == HB_FAULT_OVERCURRENT && c.gates_enabled == 0U);
    calibrate(&c, 1U);
    HB_Control_Step(&c, 1980U, 0.1f, 1U);
    assert(c.faults == HB_FAULT_CURRENT_POLARITY);
    calibrate(&c, 1U);
    HB_Control_Step(&c, 2116U, -0.1f, 1U);
    assert(c.faults == HB_FAULT_CURRENT_POLARITY && c.gates_enabled == 0U);
    calibrate(&c, 1U);
    HB_Control_Step(&c, 1675U, -0.1f, 1U); /* -373 counts. */
    assert(c.faults == HB_FAULT_OVERCURRENT && c.gates_enabled == 0U);
    const float invalid[] = {-HB_CURRENT_COMMAND_MAX_A - 0.1f, HB_CURRENT_COMMAND_MAX_A + 0.1f,
                             NAN, INFINITY, -INFINITY};
    for (unsigned k = 0; k < sizeof(invalid) / sizeof(invalid[0]); ++k) {
        calibrate(&c, 1U);
        HB_Control_Step(&c, 2048U, invalid[k], 1U);
        assert(c.faults == HB_FAULT_COMMAND && c.gates_enabled == 0U);
    }
    HB_Control_Init(&c, 1U);
    HB_Control_Step(&c, 4095U, 0.0f, 0U);
    assert(c.faults == HB_FAULT_ADC_RAIL);
    HB_Control_Init(&c, 1U);
    for (uint32_t k = 0; k < HB_SENSOR_SETTLE_SAMPLES + HB_OFFSET_SAMPLES; ++k)
        HB_Control_Step(&c, 1000U, 0.0f, 0U);
    assert(c.faults == HB_FAULT_OFFSET);
    HB_Control_Init(&c, 1U);
    for (uint32_t k = 0; k < HB_SENSOR_SETTLE_SAMPLES + HB_OFFSET_SAMPLES; ++k)
        HB_Control_Step(&c, (uint16_t)(k % 2U ? 2100U : 2000U), 0.0f, 0U);
    assert(c.faults == HB_FAULT_OFFSET);
    puts("PASS verification guard, latched faults, raw overcurrent, sign, NaN and calibration errors");
}

static void test_saturation(int direction)
{
    HB_Control c;
    calibrate(&c, 1U);
    const float command = (float)direction * HB_CURRENT_COMMAND_MAX_A;
    const uint16_t high_current = (uint16_t)(2048 + direction * 310); /* ~1.25 A in the drive direction. */
    for (unsigned k = 0; k < 50000U; ++k)
        HB_Control_Step(&c, 2048U, command, 1U);
    assert(c.drive_direction == direction && c.duty == HB_DUTY_MAX);
    assert(c.saturation_error_duty > 0.0f && fabsf(c.integrator) <= HB_DUTY_MAX);

    for (unsigned k = 0; k < 20000U; ++k)
        HB_Control_Step(&c, high_current, command, 1U);
    assert(c.duty == 0.0f && c.saturation_error_duty < 0.0f);
    assert(fabsf(c.integrator) < 0.001f); /* No sustained negative windup at the lower limit. */

    const float previous_integral = c.integrator;
    const float previous_excess = c.saturation_error_duty;
    HB_Control_Step(&c, 2048U, command, 1U);
    const float error = direction * (c.reference_A - c.filtered_A);
    const float expected_integral = previous_integral + HB_PI_KI_DUTY_PER_A_S / HB_PWM_HZ
                                  * (error - previous_excess / HB_PI_KP_DUTY_PER_A);
    assert(fabsf(c.integrator - expected_integral) < 1.0e-7f);
    for (unsigned k = 0; k < 20U; ++k)
        HB_Control_Step(&c, 2048U, command, 1U);
    assert(c.faults == 0U && c.duty > 0.0f && c.duty < HB_DUTY_MAX);
    assert(c.saturation_error_duty == 0.0f && c.drive_direction == direction);

    for (unsigned k = 0; k < 10000U; ++k)
        HB_Control_Step(&c, 2048U, command, 1U);
    assert(c.saturation_error_duty > 0.0f);
    HB_Control reversing = c;
    HB_Control_Step(&reversing, 2048U, -command, 1U);
    assert(reversing.gates_enabled == 0U && reversing.saw_idle_run_low == 0U);
    assert(reversing.integrator == 0.0f && reversing.saturation_error_duty == 0.0f);
    HB_Control_Step(&c, 2048U, 0.0f, 1U);
    assert(c.gates_enabled == 0U && c.duty == 0.0f && c.reference_A == 0.0f);
    assert(c.integrator == 0.0f && c.saturation_error_duty == 0.0f);
    printf("PASS upper/lower duty saturation, tracking recovery and stop, direction=%+d\n", direction);
}

static void test_averaged_motor_model(double resistance, int direction)
{
    HB_Control c;
    calibrate(&c, 1U);
    double current = 0.0;
    double first = 0.0;
    const double dt = 1.0 / (double)HB_PWM_HZ;
    const float command = (float)direction * 0.2f;
    for (unsigned k = 0; k < 80000U; ++k) {
        /* Averaged RL model, one-tick output delay, approximate 1 us loss.
         * Not a switching, mechanical, RC-filter or real-motor validation. */
        const double emf = k >= 40000U ? 2.4 : 0.0;
        double effective_duty = (double)c.duty - 1.0e-6 * HB_PWM_HZ;
        if (effective_duty < 0.0 || c.gates_enabled == 0U) effective_duty = 0.0;
        current += dt * (HB_ASSUMED_BUS_V * effective_duty
                         - resistance * current - emf)
                         / HB_ASSUMED_MOTOR_L_H;
        if (current < 0.0) current = 0.0; /* The plant uses current magnitude in the running direction. */
        long raw = lround(2048.0 + direction * current * HB_SENSOR_SENSITIVITY_V_A
                         / HB_ADC_VREF_V * HB_ADC_MAX_COUNT);
        assert(raw >= 0 && raw <= (long)HB_ADC_MAX_COUNT);
        HB_Control_Step(&c, (uint16_t)raw, command, 1U);
        assert(c.faults == 0U && isfinite(c.duty));
        assert(c.duty >= 0.0f && c.duty <= HB_DUTY_MAX);
        if (k == 39999U) first = current;
    }
    assert(fabs(first - 0.2) < 0.01);
    assert(fabs(current - 0.2) < 0.01);
    assert(c.drive_direction == direction && c.reference_A == command);
    printf("PASS averaged RL, R=%.2f ohm, command=%+.3f A: %+.4f A, after 2.4 V BEMF step %+.4f A\n",
           resistance, command, direction * first, direction * current);
}

static void test_command_limits(void)
{
    HB_Control c;
    calibrate(&c, 1U);
    const HB_Control idle = c;
    const float bad_limits[] = {0.0f, -0.1f, NAN, INFINITY, -INFINITY};
    for (unsigned k = 0; k < sizeof(bad_limits) / sizeof(bad_limits[0]); ++k) {
        c = idle;
        HB_Control_StepLimited(&c, 2048U, HB_MODE_DUTY, 0.25f, 1U, bad_limits[k], 1.0f);
        assert(c.faults == HB_FAULT_COMMAND && c.gates_enabled == 0U);
        c = idle;
        HB_Control_StepLimited(&c, 2048U, HB_MODE_DUTY, 0.25f, 1U, 0.5f, bad_limits[k]);
        assert(c.faults == HB_FAULT_COMMAND && c.gates_enabled == 0U);
    }
    c = idle;
    HB_Control_StepLimited(&c, 2048U, HB_MODE_DUTY, 0.25f, 1U, 0.901f, 1.0f);
    assert(c.faults == HB_FAULT_COMMAND && c.gates_enabled == 0U);
    c = idle;
    HB_Control_StepLimited(&c, 2048U, HB_MODE_DUTY, 0.25f, 1U, 0.5f, 1.501f);
    assert(c.faults == HB_FAULT_COMMAND && c.gates_enabled == 0U);

    const float bad_voltages[] = {10.81f, -10.81f, NAN, INFINITY, -INFINITY};
    for (unsigned k = 0; k < sizeof(bad_voltages) / sizeof(bad_voltages[0]); ++k) {
        c = idle;
        HB_Control_StepMode(&c, 2048U, HB_MODE_VOLTAGE, bad_voltages[k], 1U);
        assert(c.faults == HB_FAULT_COMMAND && c.gates_enabled == 0U);
    }
    puts("PASS invalid voltage and live limit inputs stop the drive");
}

static void test_live_limits(uint32_t mode, float command)
{
    HB_Control c;
    calibrate(&c, 1U);
    for (unsigned k = 0; k < HB_PWM_HZ; ++k) {
        HB_Control_StepLimited(&c, 2048U, mode, command, 1U, 0.25f, 0.8f);
        assert(c.faults == 0U && c.duty <= 0.25f);
    }
    assert(c.state == HB_STATE_RUNNING && c.duty == 0.25f);
    HB_Control_StepLimited(&c, 2048U, mode, command, 1U, 0.10f, 0.8f);
    assert(c.duty == 0.10f && fabsf(c.integrator) <= 0.10f);
    const uint16_t trip_raw = command > 0.0f ? 2260U : 1836U; /* ±0.85 A. */
    HB_Control_StepLimited(&c, trip_raw, mode, command, 1U, 0.10f, 0.8f);
    assert(c.faults == HB_FAULT_OVERCURRENT && c.gates_enabled == 0U && c.duty == 0.0f);
}

int main(void)
{
    test_calibration_and_interlock();
    test_faults();
    test_saturation(1);
    test_saturation(-1);
    test_command_limits();
    test_live_limits(HB_MODE_CURRENT, -0.75f);
    test_live_limits(HB_MODE_DUTY, 0.75f);
    test_live_limits(HB_MODE_VOLTAGE, -9.0f);
    puts("PASS live duty and current ceilings in current, duty and voltage modes");
    const double resistances[] = {0.8, HB_ASSUMED_MOTOR_R_OHM, 2.0};
    for (unsigned k = 0; k < sizeof(resistances) / sizeof(resistances[0]); ++k) {
        test_averaged_motor_model(resistances[k], 1);
        test_averaged_motor_model(resistances[k], -1);
    }
    return 0;
}
