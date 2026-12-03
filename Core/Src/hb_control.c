#include "hb_control.h"
#include "hb_config.h"
#include <float.h>
#include <math.h>

/* 값 x를 lo~hi 안으로 제한합니다. 출력/적분/지령 변화량의 공통 제한 함수입니다. */
static float clamp(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static void stop_output(HB_Control *c)
{
    /* 계산 상태만 정지합니다. 실제 네 입력 LOW 처리는 App의 MOE 차단에서 수행합니다. */
    c->gates_enabled = 0U;
    c->duty = 0.0f;
    c->reference_A = 0.0f;
    c->integrator = 0.0f;
    c->saturation_error_duty = 0.0f;
}

void HB_Control_Init(HB_Control *c, uint32_t hardware_verified)
{
    HB_Control initial = {0};
    *c = initial;
    c->state = HB_STATE_SENSOR_SETTLE;
    c->offset_count = (float)HB_ADC_MAX_COUNT * 0.5f;
    c->hardware_verified = hardware_verified != 0U ? 1U : 0U;
    if (!(HB_BUS_V > 0.0f && HB_BUS_V <= FLT_MAX &&
          HB_VOLTAGE_COMMAND_MAX_V > 0.0f && HB_VOLTAGE_COMMAND_MAX_V <= FLT_MAX)) {
        HB_Control_Trip(c, HB_FAULT_CONFIGURATION);
    }
}

void HB_Control_Trip(HB_Control *c, uint32_t faults)
{
    if (c->faults == 0U && faults != 0U) {
        c->fault_adc_raw = c->adc_raw;
    }
    c->faults |= faults;
    c->state = HB_STATE_FAULT;
    stop_output(c);
}

static void collect_offset(HB_Control *c, uint16_t raw)
{
    if (c->phase_count == 0U) {
        c->offset_attempt++;
        c->offset_sum = 0U;
        c->offset_min = raw;
        c->offset_max = raw;
    }
    c->offset_sum += raw;
    if (raw < c->offset_min) c->offset_min = raw;
    if (raw > c->offset_max) c->offset_max = raw;
    if (++c->phase_count < HB_OFFSET_SAMPLES) return;

    c->offset_count = (float)c->offset_sum / (float)HB_OFFSET_SAMPLES;
    if (c->offset_count < (float)HB_OFFSET_MIN_COUNT ||
        c->offset_count > (float)HB_OFFSET_MAX_COUNT) {
        HB_Control_Trip(c, HB_FAULT_OFFSET);
        return;
    }
    const uint32_t span = c->offset_max - c->offset_min;
    if (span > HB_OFFSET_MAX_SPAN_COUNT) {
        /* 평균이 정상이고 첫 회차 양 끝의 편차도 작을 때만, 출력 OFF 상태로
         * 새 표본 1024개를 한 번 더 수집합니다. 두 회차의 표본은 섞지 않습니다. */
        const float retry_deviation_count = HB_OFFSET_RETRY_DEVIATION_A
            * HB_SENSOR_SENSITIVITY_V_A * (float)HB_ADC_MAX_COUNT / HB_ADC_VREF_V;
        if (c->offset_attempt == 1U &&
            c->offset_count - (float)c->offset_min <= retry_deviation_count &&
            (float)c->offset_max - c->offset_count <= retry_deviation_count) {
            c->rejected_span_count = span;
            c->phase_count = 0U;
            return;
        }
        HB_Control_Trip(c, HB_FAULT_OFFSET);
        return;
    }
    c->calibrated = 1U;
    c->phase_count = 0U;
    c->state = HB_STATE_IDLE;
}

void HB_Control_Step(HB_Control *c, uint16_t raw,
                     float command_A, uint32_t run_request)
{
    HB_Control_StepMode(c, raw, HB_MODE_CURRENT, command_A, run_request);
}

void HB_Control_StepMode(HB_Control *c, uint16_t raw, uint32_t mode,
                         float command, uint32_t run_request)
{
    HB_Control_StepLimited(c, raw, mode, command, run_request,
                           HB_DUTY_MAX, HB_SOFTWARE_TRIP_A);
}

void HB_Control_StepLimited(HB_Control *c, uint16_t raw, uint32_t mode,
                            float command, uint32_t run_request,
                            float duty_limit, float current_limit_A)
{
    c->sample_count++;
    c->adc_raw = raw;
    if (c->faults != 0U) {
        stop_output(c);
        return;
    }
    if (raw < HB_ADC_RAIL_LOW_COUNT || raw > HB_ADC_RAIL_HIGH_COUNT) {
        HB_Control_Trip(c, HB_FAULT_ADC_RAIL);
        return;
    }

    if (c->state == HB_STATE_SENSOR_SETTLE) {
        /* 시작 직후 약 10 ms는 측정값이 안정되도록 기다리며 출력을 켜지 않습니다. */
        if (++c->phase_count >= HB_SENSOR_SETTLE_SAMPLES) {
            c->phase_count = 0U;
            c->state = HB_STATE_OFFSET_CALIBRATION;
        }
        return;
    }
    if (c->state == HB_STATE_OFFSET_CALIBRATION) {
        collect_offset(c, raw);
        return;
    }

    /* ADC count -> 전류 [A]: 영점 차분 * ADC 기준 전압 / (최대 count * 센서 V/A).
     * raw를 float로 바꾼 뒤 빼므로 영점 아래의 음수 전류도 표현할 수 있습니다. */
    c->current_A = HB_CURRENT_SIGN * ((float)raw - c->offset_count)
                 * HB_ADC_VREF_V
                 / ((float)HB_ADC_MAX_COUNT * HB_SENSOR_SENSITIVITY_V_A);
    /* 제어용 1차 필터: 새 필터값 = 0.8*이전값 + 0.2*이번 측정값. */
    c->filtered_A += HB_CURRENT_LPF_ALPHA * (c->current_A - c->filtered_A);

    /* 과전류는 위 소프트웨어 필터 전 값으로 검사해 추가 필터 지연을 피합니다.
     * 센서 자체/R13-C20/ADC 변환 지연까지 없애는 하드웨어 보호는 아닙니다. */
    const float measured_magnitude_A = fabsf(c->current_A);
    if (measured_magnitude_A > HB_SOFTWARE_TRIP_A ||
        (current_limit_A > 0.0f && measured_magnitude_A > current_limit_A)) {
        HB_Control_Trip(c, HB_FAULT_OVERCURRENT);
        return;
    }
    float command_limit;
    switch (mode) {
    case HB_MODE_CURRENT:
        command_limit = HB_CURRENT_COMMAND_MAX_A;
        break;
    case HB_MODE_DUTY:
        command_limit = HB_DUTY_MAX;
        break;
    case HB_MODE_VOLTAGE:
        command_limit = HB_VOLTAGE_COMMAND_MAX_V;
        break;
    default:
        HB_Control_Trip(c, HB_FAULT_COMMAND);
        return;
    }
    /* 지령은 선택한 모드의 단위로, 두 운전 상한은 모든 모드에서 검사합니다. */
    if (!(command >= -command_limit && command <= command_limit) ||
        !(duty_limit > 0.0f && duty_limit <= HB_DUTY_MAX) ||
        !(current_limit_A > 0.0f && current_limit_A <= HB_SOFTWARE_TRIP_A)) {
        HB_Control_Trip(c, HB_FAULT_COMMAND);
        return;
    }

    const int32_t requested_direction = command > 0.0f ? 1 : -1;
    const uint32_t drive_changed = c->drive_direction != 0 &&
        (mode != c->drive_mode || (command != 0.0f && c->drive_direction != requested_direction));
    if (run_request == 0U || command == 0.0f || drive_changed != 0U) {
        if (run_request == 0U) {
            c->saw_idle_run_low = 1U;
            c->drive_direction = 0;
        } else if (drive_changed != 0U) {
            /* 0 지령을 거쳐도 방향과 모드를 기억하며, 전환 시 run=0을 기다립니다. */
            c->saw_idle_run_low = 0U;
        }
        c->state = HB_STATE_IDLE;
        c->phase_count = 0U;
        stop_output(c);
        return;
    }
    /* 부팅/보정 중 run=1이 들어 있어도 자동 시작하지 않습니다.
     * 보정 후 run=0을 한 번 확인하고 새 기동 요청을 받아야 합니다. */
    if (c->saw_idle_run_low == 0U) return;
    if (c->hardware_verified == 0U) {
        HB_Control_Trip(c, HB_FAULT_NOT_VERIFIED);
        return;
    }
    if ((float)requested_direction * c->current_A < HB_POLARITY_TRIP_A) {
        HB_Control_Trip(c, HB_FAULT_CURRENT_POLARITY);
        return;
    }

    if (c->state == HB_STATE_IDLE) {
        c->drive_direction = requested_direction;
        c->drive_mode = (HB_Mode)mode;
        c->state = HB_STATE_BOOTSTRAP;
        c->phase_count = 0U;
        c->gates_enabled = 1U;
        return; /* 듀티 0 + 출력 허용 => Q1/Q3 OFF, Q2/Q4 ON으로 부트스트랩 충전. */
    }
    if (c->state == HB_STATE_BOOTSTRAP) {
        /* 약 5 ms 충전 중 듀티는 0입니다. 매번 재기동 시 이 단계를 거칩니다. */
        if (++c->phase_count >= HB_BOOTSTRAP_SAMPLES) {
            c->state = HB_STATE_RUNNING;
        }
        return;
    }

    if (c->drive_mode != HB_MODE_CURRENT) {
        /* 전압 모드는 부호로 방향을 고르고, |평균전압 지령| / 버스전압으로 듀티를 구합니다. */
        float magnitude = fabsf(command);
        if (c->drive_mode == HB_MODE_VOLTAGE) magnitude /= HB_BUS_V;
        c->duty = clamp(magnitude, 0.0f, duty_limit);
        return;
    }

    /* 지령 ramp: 1초 변화량[A/s] * 주기[s]만큼만 내부 지령을 갱신합니다.
     * 지령 0/정지 요청은 위에서 즉시 OFF 처리하므로 이 ramp를 기다리지 않습니다. */
    const float ts = 1.0f / (float)HB_PWM_HZ;
    const float slew = HB_REFERENCE_SLEW_A_S * ts;
    c->reference_A += clamp(command - c->reference_A, -slew, slew);
    /* 전류 지령과 피드백은 부호를 유지하고, PI는 선택한 방향의 듀티 크기를 계산합니다. */
    const float error = (float)c->drive_direction * (c->reference_A - c->filtered_A);
    /* 이전 주기에 듀티 한계를 벗어난 양을 적분항에서 되돌립니다.
     * 주기당 보정 비율은 (Ki/Kp)*Ts이며 현재 설정에서 0.005입니다.
     * 한 주기에 잔차의 100%까지만 보정하며, Kp=0인 적분 제어에서는 전량 보정합니다. */
    const float tracking_fraction = HB_PI_KP_DUTY_PER_A > 0.0f
        ? clamp(HB_PI_KI_DUTY_PER_A_S * ts / HB_PI_KP_DUTY_PER_A, 0.0f, 1.0f)
        : 1.0f;
    const float integral_step = HB_PI_KI_DUTY_PER_A_S * error * ts
                              - tracking_fraction * c->saturation_error_duty;
    c->integrator = clamp(c->integrator + integral_step, -duty_limit, duty_limit);
    const float requested_duty = HB_PI_KP_DUTY_PER_A * error + c->integrator;
    c->duty = clamp(requested_duty, 0.0f, duty_limit);
    c->saturation_error_duty = requested_duty - c->duty;
}
