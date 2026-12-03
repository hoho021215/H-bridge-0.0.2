# STM32CubeMX 설정 방법

대상은 NUCLEO-F303ZE / STM32F303ZET6입니다. 제공한 `hbridge_f303ze.ioc`는 아래 설정을 기록한 수작성 프로필입니다. CubeMX GUI 열기·마이그레이션·Generate Code는 검증하지 않았으므로, 버전 경고나 누락이 있으면 아래 표로 설정을 다시 확인하세요. 실제 ARM 빌드에 사용한 초기화 코드는 `Core/Src/main.c`입니다.

## 1. 프로젝트 만들기

1. STM32CubeMX 또는 CubeIDE의 STM32 Project에서 Board Selector → `NUCLEO-F303ZE`를 선택합니다.
2. 보드 기본 주변장치 초기화를 모두 사용하지 않아도 됩니다. 이번 프로젝트에는 ADC1, TIM1, RCC, SYS만 필요합니다. USART·USB·RTOS·DMA는 사용하지 않습니다.
3. SYS → Debug를 `Serial Wire`로 설정해 PA13/PA14를 SWD용으로 둡니다.
4. Project Manager → Project Name `hbridge_f303ze`, Toolchain/IDE `STM32CubeIDE`, Keep User Code 활성화를 선택합니다.
5. 아래 GPIO·클럭·타이머·ADC 설정을 적용한 뒤 Generate Code를 수행하고 [코드 통합 방법](INTEGRATION_KO.md)을 따릅니다.

## 2. 핀 배치

핀 화면에서 같은 TIM1 기능이 여러 핀에 배치될 수 있으므로 **이 핀으로 직접 고정**합니다.

| MCU 핀 | 기능 | GPIO 설정 | 연결 |
|---|---|---|---|
| PC0 | TIM1_CH1, AF2 | Alternate push-pull / Pull-down / High speed | CN11.38 → J1.1 |
| PA7 | TIM1_CH1N, AF6 | 동일 | CN12.15 → J1.3 |
| PC1 | TIM1_CH2, AF2 | 동일 | CN11.36 → J1.4 |
| PE10 | TIM1_CH2N, AF2 | 동일 | CN12.47 → J1.6 |
| PA0 | ADC1_IN1 | Analog / No pull | CN11.28 ← Currentsensor1.1 |
| PA13, PA14 | SWD | Serial Wire | ST-LINK |
| PF0 OSC_IN | HSE 외부 클럭 입력 | Bypass | 보드 ST-LINK MCO 8 MHz |

CN11·CN12는 NUCLEO의 ST morpho 헤더입니다. 헤더 미실장 시 PC1은 CN11 36번 패드에 연결하고, 나머지 신호는 [README 배선표](../README.md#배선-요약)의 Zio 헤더를 사용해도 됩니다. H-브리지 J1의 1번 표시를 확인합니다. `PWMA~`와 `PWMB~`는 각각 TIM1_CH1N과 TIM1_CH2N에 연결합니다. [ST 보드 매뉴얼 UM1974, 표 14·22](https://www.st.com/resource/en/user_manual/um1974-stm32-nucleo144-boards-mb1137-stmicroelectronics.pdf)

## 3. RCC와 Clock Configuration

| 설정 | 값 |
|---|---|
| RCC High Speed Clock | Bypass Clock Source |
| HSE 입력 | 8 MHz, NUCLEO ST-LINK MCO |
| PLL source / predivider / multiplier | HSE / 1 / ×9 |
| System Clock source | PLLCLK |
| SYSCLK, HCLK | 72 MHz |
| APB1 divider / PCLK1 | /2 / 36 MHz |
| APB2 divider / PCLK2 | /1 / 72 MHz |
| TIM1 clock source | PCLK2/HCLK 경로, 72 MHz (`RCC_TIM1CLK_HCLK`) |
| TIM1 PLL ×2 선택 | 사용하지 않음 |
| ADC1/2 clock | Synchronous HCLK / 2 = 36 MHz |

현재 HSE 코드는 ST-LINK MCO 8 MHz가 실제로 공급되는 보드 상태를 전제로 합니다. ST-LINK를 분리하거나 해당 연결을 바꾸면 클럭 설정을 함께 수정해야 합니다. HSE 설정 실패 시 `Error_Handler()`에서 출력을 정지합니다.

## 4. TIM1

Mode 화면에서 `Internal Clock`, `PWM Generation CH1 CH1N`, `PWM Generation CH2 CH2N`을 선택합니다. Channel 4는 내부 ADC 트리거용 `PWM Generation No Output`으로 사용하며 외부 핀을 할당하지 않습니다. CubeMX 버전에 해당 메뉴가 없으면 CH4를 외부 핀에 억지로 연결하지 마세요. `HB_App_Init()`가 PWM2 CH4와 TRGO를 직접 구성합니다.

| TIM1 기본 설정 | 값 |
|---|---|
| Prescaler | 0 |
| Counter Mode | Up, edge aligned |
| Counter Period (ARR) | 3599 |
| Clock Division | DIV1 |
| Repetition Counter | 0 |
| Auto-reload preload | Enable |
| CH1, CH2 Mode | **PWM mode 1** |
| CH1, CH2 Pulse | 0 |
| CH1, CH2 Polarity | High |
| CH1N, CH2N Polarity | High |
| CH1/CH2 output idle state | Reset/LOW |
| CH1N/CH2N idle state | Reset/LOW |
| Fast Mode | Disable |
| CH4 Mode / 초기 Pulse | PWM mode 2 / 2700 (운전 중 펌웨어가 적용 듀티에 맞춰 갱신) |
| Master Output Trigger (TRGO) | OC4REF |
| TRGO2 / Master-Slave | Reset / Disable |

Break and Dead Time에서는 다음과 같이 설정합니다.

| 설정 | 값 |
|---|---|
| Dead Time | **72 ticks** |
| Off State Run Mode (OSSR) | Enable |
| Off State Idle Mode (OSSI) | Enable |
| Lock Level | Off |
| Automatic Output (AOE) | Disable |
| Break 1, Break 2 | Disable — 제공 PCB에 연결된 fault/break 선 없음 |

`72 MHz / 3600 = 20 kHz`, 주기는 50 µs입니다. CKD=DIV1, DTG=72는 직접 선형 구간이므로 dead time은 `72/72 MHz = 1 µs`입니다. App이 CH1·CH2·CH4의 compare preload를 설정해 PWM 듀티와 해당 ADC 측정 시점을 같은 update에서 적용합니다.

C 코드의 `HB_DEADTIME_TICKS`는 `Core/Inc/main.h`의 USER CODE Private defines에서만 정의합니다. CubeMX가 main.h를 새로 만들면 [통합 안내](INTEGRATION_KO.md)에 따라 이 정의를 추가합니다. CubeMX Dead Time 설정과 이 상수는 동일해야 하며, App의 초기 설정 검사가 둘의 불일치를 거부합니다.

CH1/CH1N은 Q1/Q2, CH2/CH2N은 Q3/Q4를 상보 구동합니다. 양수 지령은 CCR1, 음수 지령은 CCR2에 듀티를 쓰고 반대쪽 CCR은 0으로 둡니다. PWM1에서 CCR이 0이면 해당 다리의 상측은 OFF, 하측은 ON입니다. 초기 설정 검사는 두 채널이 PWM1인지 확인합니다.

Center-aligned로 변경하면 샘플·update 횟수와 제어 주기가 달라집니다. 현재의 `Ts=50 µs` 코드를 그대로 사용하지 않습니다.

## 5. ADC1

| 설정 | 값 |
|---|---|
| Channel / Rank | IN1 (PA0) / Regular Rank 1 |
| Input | Single ended |
| Resolution / Alignment | 12 bit / Right |
| Clock Prescaler | Synchronous / 2 |
| Sampling Time | 19.5 cycles |
| Scan / Continuous / Discontinuous | 모두 Disable |
| Number Of Conversion | 1 |
| External Trigger Source | TIM1 Trigger Out event, TRGO |
| External Trigger Edge | Rising |
| EOC Selection | Single Conversion |
| DMA Continuous Requests / Low Power Auto Wait | Disable |
| Overrun | Data preserved |
| Hardware channel offset | None |

NVIC → `ADC1 and ADC2 global interrupt`를 Enable, Preemption Priority 1, Subpriority 0으로 둡니다. `System tick timer`(SysTick)의 Preemption Priority는 3, Subpriority는 0으로 둡니다. HAL의 SysTick 주기는 1 ms입니다. TIM1 update/compare interrupt와 DMA interrupt는 이번 루프에 필요하지 않습니다.

CH4 PWM2의 OC4REF 상승 에지에서 ADC를 시작합니다. 펌웨어는 PWM에 쓴 비교값을 기준으로 스위칭 에지에서 떨어진 시점을 선택합니다.

| PWM 비교값 (적용 듀티) | CCR4 | PWM 주기 시작 후 | 모터 직렬 전류 측정 구간 |
|---|---|---|---|
| 0~1800 (50% 이하) | 2700 | 37.5 µs | 상측 OFF 구간 |
| 1801~3240 (50% 초과~90%) | 900 | 12.5 µs | 상측 ON 구간 |

같은 위상에서는 50 µs마다 측정합니다. 50% 경계를 위로 넘으면 두 표본 간격이 한 번 25 µs로 줄고, 아래로 넘으면 한 번 75 µs가 됩니다. PWM 주기는 계속 50 µs입니다. 36 MHz에서 19.5+12.5 cycles 변환 시간은 약 0.89 µs이며, 트리거에서 다음 타이머 update까지 남은 시간은 최소 12.5 µs입니다. 센서·R13/C20에 따른 지연과 ADC·ISR 실행 시간은 실측으로 확인합니다. 표본은 해당 위상의 순간 전류이며 주기 평균·최댓값은 별도 계측이 필요합니다.

## 6. 초기화·시작 코드 확인

`MX_*_Init()`은 설정만 해야 합니다. 별도로 아래를 추가하지 않습니다.

```c
/* 이 보드에서 초기화 직후 호출하면 MOE를 켜므로 사용하지 않습니다. */
HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);
HAL_TIMEx_PWMN_Start(&htim1, TIM_CHANNEL_1);
HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_4);
```

출력 소유자는 `HB_App`입니다. ADC calibration → `HAL_ADC_Start_IT()` 1회 → `HAL_TIM_Base_Start()` 1회로 샘플만 시작합니다. Counter는 동작하지만 MOE는 OFF입니다. 보정·출력 허용 검사·기동 요청이 모두 충족된 뒤에만 MOE를 켜고 5 ms bootstrap 상태로 들어갑니다.
