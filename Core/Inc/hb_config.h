#ifndef HB_CONFIG_H
#define HB_CONFIG_H

/* 전류제어 설정 모음. #define 값을 바꾸면 다시 빌드하고 MCU에 다운로드해야 합니다.
 * 듀티는 0~1의 비율이며 0.50은 50%입니다. 운전 중 지령은 hb_request로 입력합니다. */

/* 출력 허용 설정: 0=측정/영점 보정만 허용, 1=기동 요청에 따른 구동 허용.
 * docs/BRINGUP_KO.md의 배선/파형 확인 후 변경합니다. 자동 하드웨어 진단값이 아닙니다. */
#ifndef HB_HARDWARE_VERIFIED
#define HB_HARDWARE_VERIFIED 0U
#endif

/* 전류 센서/ADC 환산 기준. 실제 실장 IC3가 A3B인지 확인합니다.
 * 회로 Value는 A3, library ID는 A2로 서로 다릅니다. */
#define HB_ADC_VREF_V              3.3f   /* ADC 기준 전압 [V]. 실제 VDDA/VREF+와 맞춰야 전류 환산이 정확합니다. */
#define HB_SENSOR_SUPPLY_V         3.3f   /* 센서 전원 가정값 [V]. 전원 자동 측정/보정 기능은 아닙니다. */
#define HB_SENSOR_SENSITIVITY_V_A   0.200f /* A3B 감도 [V/A]. 전류 1 A 변화에 센서 출력이 0.200 V 변합니다. */
#define HB_CURRENT_SIGN            1.0f   /* 전류 부호. 현재 OUT+ -> 모터 -> OUT- 방향이 양수입니다. */
#define HB_ADC_MAX_COUNT           4095U  /* 12 bit ADC 최대값. ADC count를 전압으로 바꿀 때 사용합니다. */

/* PWM/ADC 동기 타이밍. 실제 초기화 값과 일치해야 합니다.
 * 데드타임 HB_DEADTIME_TICKS는 중복 없이 main.h에서만 정의합니다. */
#define HB_PWM_HZ                  20000U    /* PWM/정상 제어 주파수 [Hz]. 20 kHz -> 제어 주기 50 us. */
#define HB_TIMER_CLOCK_HZ          72000000U /* TIM1 입력 클럭 [Hz]. 주파수/실제 설정 일치 검사에 사용합니다. */
#define HB_PWM_PERIOD_TICKS        3600U     /* PWM 한 주기의 count 수 [tick]. ARR=3599, 듀티 20% -> 비교값 720. */
#define HB_ADC_TRIGGER_TICKS       (3U * HB_PWM_PERIOD_TICKS / 4U) /* 정지·듀티 50% 이하: 37.5 us, 하측 순환 구간. */
#define HB_ADC_ON_TRIGGER_TICKS    (HB_PWM_PERIOD_TICKS / 4U)      /* 듀티 50% 초과: 12.5 us, 상측 구동 구간. */

#define HB_BUS_V                   12.0f  /* 전압 지령을 듀티로 환산할 때 쓰는 모터 버스 전압 [V]. 버스 실측값에 맞춥니다. */

/* 평균 RL 모의시험의 모터 모델. Ra는 측정 범위의 임시 중간값입니다.
 * 시험 결과를 PI 이득과 전류 제한 검토에 사용합니다. */
#define HB_ASSUMED_BUS_V           HB_BUS_V /* 모델에도 제어기와 같은 모터 버스 전압을 사용합니다. */
#define HB_ASSUMED_MOTOR_RATED_A    0.5f   /* 정격 전류 가정 [A]. 초기 모델용이며 실제 허용 전류를 뜻하지 않습니다. */
#define HB_ASSUMED_MOTOR_R_OHM      1.4f   /* 측정 범위 0.8~2.0 ohm의 임시 중간값 [ohm]. */
#define HB_ASSUMED_MOTOR_L_H        0.0002f /* 단자에서 측정한 200 uH [H]. */
#define HB_ASSUMED_MOTOR_STALL_A    (HB_ASSUMED_BUS_V / HB_ASSUMED_MOTOR_R_OHM) /* 12 V 직결, 정지 상태 모델의 계산값 [A]. */

/* 초기 시험 제한값/PI 이득. 실제 전원/모터/센서 응답을 측정해 조정합니다.
 * Kp가 커지면 같은 순간 오차에 대한 듀티 변화가 커지고, Ki가 커지면 오차가 더 빨리 누적됩니다.
 * 지나치게 큰 이득은 전류 진동/과도 응답을 만들 수 있으므로 초기값부터 실측하며 조정합니다.
 * ADC 기반 소프트웨어 정지는 별도의 하드웨어 단락 보호를 대신하지 않습니다. */
#define HB_CURRENT_COMMAND_MAX_A    1.0f   /* 임시 시험용 전류 지령 절댓값 상한 [A]. */
#define HB_SOFTWARE_TRIP_A          1.5f   /* 임시 시험용 차단 상한 [A]. 필터 전 측정 전류의 절댓값에 적용합니다. */
#define HB_DUTY_MAX_PERCENT         90U    /* 세 모드에서 허용하는 듀티 상한 [%]. */
#define HB_DUTY_MAX                 (HB_DUTY_MAX_PERCENT / 100.0f)
#define HB_VOLTAGE_COMMAND_MAX_V    (HB_BUS_V * HB_DUTY_MAX_PERCENT / 100.0f) /* 12 V 버스에서 ±10.8 V까지 허용. */
#define HB_PI_KP_DUTY_PER_A         0.05f  /* 비례 이득 [duty/A]. 현재 전류 오차에 즉시 비례하는 듀티 보정량. */
#define HB_PI_KI_DUTY_PER_A_S       5.0f   /* 적분 이득 [duty/(A*s)]. 오차*제어주기를 누적해 지속 오차를 줄입니다. */
#define HB_CURRENT_LPF_ALPHA        0.2f   /* 전류 제어용 필터 계수. 새 측정값 20% + 이전 필터값 80%. 과전류 검사는 필터 전. */
#define HB_REFERENCE_SLEW_A_S       0.5f   /* 전류 지령 변화율 제한 [A/s]. 단, 지령 0/정지 요청은 즉시 출력 OFF. */
#define HB_POLARITY_TRIP_A         (-0.2f) /* 지령 방향 기준으로 환산한 전류가 이 값 [A]보다 작으면 정지. */

/* 보정/기동 시간은 20 kHz ADC 표본 수를 기준으로 정합니다. */
#define HB_SENSOR_SETTLE_SAMPLES   200U  /* 센서 안정 대기 [표본]. 약 10 ms 동안 모든 게이트 입력 LOW. */
#define HB_OFFSET_SAMPLES          1024U /* 영점 평균 [표본]. 약 51.2 ms, 모터가 멈추고 실제 전류가 0이어야 합니다. */
#define HB_OFFSET_MIN_COUNT        1800U /* 허용 영점 ADC 평균의 하한 [count]. 3.3 V 센서의 중간 전압 근처인지 확인. */
#define HB_OFFSET_MAX_COUNT        2300U /* 허용 영점 ADC 평균의 상한 [count]. */
#define HB_OFFSET_MAX_SPAN_COUNT   64U   /* 영점으로 채택할 1024개 표본의 최대값-최소값 상한 [count]. */
#define HB_OFFSET_RETRY_DEVIATION_A 0.20f /* 첫 회차 폭 초과 시 재측정을 허용할 평균 대비 최대 편차 [A 환산]. */
#define HB_ADC_RAIL_LOW_COUNT      124U  /* ADC 입력이 하단 레일에 가까운지 판단하는 경계 [count]. 미만이면 정지. */
#define HB_ADC_RAIL_HIGH_COUNT     3971U /* ADC 입력이 상단 레일에 가까운지 판단하는 경계 [count]. 초과하면 정지. */
#define HB_BOOTSTRAP_SAMPLES        100U /* 부트스트랩 충전 [표본]. 약 5 ms 동안 Q1/Q3 OFF, Q2/Q4 ON. */
#define HB_ADC_TIMEOUT_MS           3U   /* 마지막 ADC 시각과의 tick 차이가 이 값 [ms]을 초과하면 정지. PWM 매 주기 감시는 아님. */

/* 서로 모순되는 PWM 주기/ADC 위치는 컴파일 단계에서 거부합니다. */
#if HB_PWM_PERIOD_TICKS != (HB_TIMER_CLOCK_HZ / HB_PWM_HZ)
#error "PWM clock and period are inconsistent"
#endif
#if HB_ADC_TRIGGER_TICKS >= HB_PWM_PERIOD_TICKS
#error "ADC trigger must be inside the PWM period"
#endif
#endif
