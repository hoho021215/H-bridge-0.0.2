# H-bridge 0.0.2 — STM32 브러시 DC 모터 제어

Hbridge PCB와 **NUCLEO-F303ZE**로 **12 V 브러시 DC 모터**를 양방향으로 구동합니다. 전류 PI, 고정 듀티, 평균 전압 지령 중 한 가지를 선택합니다. 양수 지령은 TIM1 CH1 쪽, 음수 지령은 CH2 쪽을 PWM으로 구동합니다.

회로의 UCC21331CDR 두 개에 **4개 독립 게이트 입력**을 제공합니다. TIM1 상보 PWM·1 µs dead time, 20 kHz ADC 동기 측정, TMCS1108A3B 영점 보정, 지령 ramp, PI anti-windup, 부트스트랩 충전, 소프트웨어 과전류·ADC 중단 감시를 포함합니다. 정지 시 MOE를 해제해 네 입력을 LOW로 합니다.

기본 `HB_HARDWARE_VERIFIED=0` 빌드는 센서 측정과 영점 보정을 수행하고 출력을 차단합니다. 실제 보드의 구동 파형은 검증 전입니다. 평균 RL 시험 모델에 측정 인덕턴스 **200 µH**와 저항 범위 **0.8~2.0 Ω**의 임시 대표값 **1.4 Ω**을 사용합니다. 모터 정격 전류는 미확인입니다. **±1.0 A 전류 지령**과 **1.5 A 소프트웨어 차단**은 임시 시험 상한입니다. [첫 시험 절차](docs/BRINGUP_KO.md) · [모터 모델 가정](docs/MOTOR_ASSUMPTIONS_KO.md)

## 먼저 읽을 문서

1. [회로·PCB 분석과 실제 커넥터](docs/HARDWARE_REVIEW_KO.md)
2. [STM32CubeMX 설정 순서](docs/CUBEMX_KO.md)
3. [CubeIDE 가져오기와 코드를 넣을 위치](docs/INTEGRATION_KO.md)
4. [모터 추정값·제어 파라미터](docs/MOTOR_ASSUMPTIONS_KO.md)
5. [처음 켜는 순서와 지령 입력](docs/BRINGUP_KO.md)
6. [빌드와 시험 결과](docs/VALIDATION.md)

## 배선 요약

| Hbridge 커넥터 | NUCLEO MCU 신호 | ST morpho | 기본 Zio |
|---|---|---|---|
| J1.1 `PWMA` | PC0 / TIM1_CH1 AF2 | CN11.38 | CN9.3 (A1) |
| J1.3 `PWMA~` | PA7 / TIM1_CH1N AF6 | CN12.15 | CN7.14 (D11) |
| J1.4 `PWMB` | PC1 / TIM1_CH2 AF2 | CN11.36 | — |
| J1.6 `PWMB~` | PE10 / TIM1_CH2N AF2 | CN12.47 | CN10.24 (D40) |
| Currentsensor1.1 | PA0 / ADC1_IN1 | CN11.28 | CN10.29 (D32) |
| J1.2·J1.5·Currentsensor1.2 | NUCLEO GND → `3.3GND` | 예: CN11.19 | 예: CN10.22 |

위 표는 CubeMX의 PC0·PA7·PC1·PE10 핀 배치를 기준으로 합니다. CN11·CN12의 ST morpho 헤더는 출고 시 미실장일 수 있습니다. 이 경우 PC1은 CN11의 36번 패드에 핀헤더나 신호선을 실장해 연결합니다. 신호마다 표의 연결 위치 중 한 곳을 사용합니다. [ST 보드 매뉴얼 UM1974, 표 14·22](https://www.st.com/resource/en/user_manual/um1974-stm32-nucleo144-boards-mb1137-stmicroelectronics.pdf)

모터 전원은 `DCV1`에 12 V, 별도 게이트 전원은 `15V1`에 15 V, 로직·센서 전원은 `3.3V1`에 3.3 V입니다. `3.3GND`와 `15GND`는 설계에서 분리되어 있습니다. IC3의 library ID에는 A2, Value에는 A3가 적혀 있으므로 실제 실장품의 감도를 확인하세요.

## CubeIDE에서 시작

**CubeMX Generate Code → 사용자 파일 5개 추가 → CubeIDE Build** 순서입니다. `hb_runtime.c`는 삭제했으며, CubeIDE가 제공하는 표준 C 실행환경을 사용합니다.

```text
Core/Inc/hb_config.h
Core/Inc/hb_control.h
Core/Inc/hb_app.h
Core/Src/hb_control.c
Core/Src/hb_app.c
```

생성된 `main.h`에는 데드타임 상수를, `main.c`에는 App 시작/대기 호출을, `stm32f3xx_it.c`에는 SysTick 감독과 오류 정지 호출을 연결합니다. 복사 위치와 정확한 USER CODE 예제는 [CubeIDE 통합 안내](docs/INTEGRATION_KO.md)에 있습니다. 생성된 main/MSP/HAL 설정/startup/linker 파일은 프로젝트의 것을 유지합니다.

CubeMX가 HAL/CMSIS를 생성한 일반 CubeIDE 프로젝트에는 `fetch_vendor.py`, Makefile, tests를 복사하거나 별도로 실행할 필요가 없습니다.

## 선택 사항: PC 명령행 빌드·검증

Python 3, GNU Make, 표준 newlib-nano/nosys 라이브러리를 포함한 Arm GNU Toolchain의 `arm-none-eabi-gcc`를 사용합니다.

```sh
python3 scripts/fetch_vendor.py
make
python3 tests/run_tests.py
```

이 보조 경로에서 공식 ST HAL·CMSIS는 고정된 Git revision에서 가져오며 라이선스도 함께 다운로드합니다. `Drivers/`와 vendor startup/system 파일은 Git에 중복 보관하지 않습니다. 명령행 생성 결과는 `build/hbridge_f303ze.elf`, `.hex`, `.bin`입니다. Makefile도 별도 사용자 runtime을 사용하지 않습니다.

`hbridge_f303ze.ioc`는 설정에 맞춰 **수작업으로 작성한 CubeMX 프로필**입니다. CubeMX GUI에서 열기·Generate Code는 이 환경에서 검증하지 않았습니다. 제공된 C 소스의 ARM 컴파일·링크와 GUI 코드 생성을 구분합니다.

## 지령 입력

CubeIDE Live Expressions에 `hb_request`와 `hb_status`를 추가합니다. 영점 보정 후 `state=2`(IDLE), `faults=0`을 확인합니다. 기본 모드는 전류 PI 제어입니다.

| `hb_request.mode` | 운전 중 바꿀 지령 | 허용 범위 |
|---|---|---|
| 0 (`HB_MODE_CURRENT`) | `hb_request.current_A`, 전류 PI가 듀티를 조절 | −1.0~+1.0 A |
| 1 (`HB_MODE_DUTY`) | `hb_request.duty`, 부호로 방향을 선택하고 크기를 직접 적용 | −0.90~+0.90 |
| 2 (`HB_MODE_VOLTAGE`) | `hb_request.voltage_V`, 평균 전압 지령을 버스 전압 설정값으로 나눠 듀티 계산 | 12 V 버스 설정에서 −10.8~+10.8 V |

세 지령값을 각각 저장하고 `mode`로 사용할 지령을 선택합니다. 세 모드 모두 `hb_request.duty_limit`(기본 0.90)으로 출력 듀티 크기를 제한하고, 필터 전 측정 전류의 절댓값이 `hb_request.current_limit_A`(기본 1.5 A)를 넘으면 오류 4로 출력을 차단합니다. 각 제한값은 0보다 크고 기본값 이하여야 합니다.

예를 들어 `mode=2`, `voltage_V=2.4`, `duty_limit=0.15`, `current_limit_A=0.5`를 함께 지정하면 12 V 기준 요청 듀티는 20%, 적용 듀티는 15%입니다. 이때 이상적인 평균 전압은 1.8 V이고, 측정 전류의 절댓값이 0.5 A를 초과하면 정지합니다. 실제 전력단을 사용할 때는 측정한 버스 전압에 맞춰 `hb_config.h`의 `HB_BUS_V`를 설정합니다. 모터 단자 전압은 데드타임·전압 강하·전원 변동에 따라 달라집니다.

**전류 제어**는 다음 순서로 시작합니다.

```c
hb_request.run = 0;          // 보정 후 run=0을 한 번 확인해야 시작 가능
hb_request.mode = HB_MODE_CURRENT;
hb_request.current_A = 0.1f; // 정방향 +0.1 A, 역방향 시험은 -0.1f
hb_request.run = 1;          // 5 ms bootstrap 후 전류 지령을 서서히 적용

hb_request.run = 0;          // 정지: 4개 게이트 입력 LOW
```

**고정 듀티 파형 시험**은 DCV1 모터 버스를 분리하고 출력 허용 검증용 빌드로 진행합니다. `hb_request.run=0`에서 `hb_request.mode=1`, `hb_request.duty=0.05`, `hb_request.run=1` 순서로 입력하면 충전 후 A 다리에서 5% PWM이 나옵니다. 같은 방향에서는 듀티 변경이 램프 없이 적용됩니다. 역방향 5%는 정지 후 `hb_request.duty=-0.05`로 기동해 B 다리에서 확인합니다. 고정 듀티에서도 영점 보정과 전류 보호가 동작합니다. [배선 및 단계별 파형 시험](docs/BRINGUP_KO.md)

모드나 방향을 바꿀 때는 먼저 `run=0`으로 정지하고, 역방향 기동 전에는 축이 완전히 멈췄는지 확인합니다. 운전 중 모드나 부호를 바꾸면 출력이 꺼지고 명시적인 `run=0`을 기다립니다. 오류는 MCU reset까지 유지됩니다. 기본 검증 guard=0에서 기동을 요청하면 `HB_FAULT_NOT_VERIFIED`로 정지합니다.

## 참고한 기존 예제

- 사용자 [`stm-buck-0.1.1`](https://github.com/hoho021215/stm-buck-0.1.1/tree/6722cf2ba08b38e582be48d7e6fc6c0efe49e5c5): 사용자 모듈·요청 변수·문서 구성
- 사용자 [`stm-buck-0.0.2`](https://github.com/hoho021215/stm-buck-0.0.2/tree/c8b6320a3db2230ddb80b11abbcf6bd11fab6271): F303ZE CubeMX 설정 설명 방식

기존 벅 회로의 센서 감도, 전압 PI 수치, GPIO EN, 50 kHz 설정은 이 보드에 재사용하지 않았습니다. 업로드한 두 KiCad 원본은 로컬 분석에 사용했습니다. 저장소에는 펌웨어·설정 안내·연결 검증 스크립트를 올리며, 원본 회로/PCB를 공개하는 작업은 포함하지 않습니다. 원본을 로컬 `hardware/`에 넣으면 `python3 scripts/check_hardware_nets.py`로 연결 검사를 재현할 수 있습니다.
