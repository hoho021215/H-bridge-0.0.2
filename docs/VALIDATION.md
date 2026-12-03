# 검증 기록과 범위

실제 NUCLEO·전력단·모터가 연결되지 않은 Cloud 환경에서 검증했습니다. 아래는 코드·빌드·설계 연결 검증이며 실물 전류 추종이나 안전 정격의 검증이 아닙니다.

## 통과한 항목

### 1. 하드웨어 독립 제어 로직

```sh
python3 tests/run_tests.py
```

Host GCC에서 `-std=c11 -O2 -Wall -Wextra -Werror -Wpedantic`으로 빌드했습니다.

- 무전류 대기·1024표본 offset 보정과 보정 중 출력 OFF
- 부팅 중 유지된 run=1의 자동 시작 차단, IDLE run-low 후 시작
- 100표본 bootstrap, 운전·정지·재기동 시 재충전
- 기본 출력 허용 guard, latch fault, 필터 이전 과전류 검사
- 구동 방향과 반대인 측정 전류, 지령 절댓값 상한 초과, NaN/무한대 거부
- ADC rail, 잘못된 영점과 불안정 보정 거부
- 도달할 수 없는 지령에서 duty 포화와 적분항 제한, 양방향에서의 포화 보상과 회복
- 지령 0에서 적분·reference 초기화와 출력 OFF
- 세 모드에서 운전 중 듀티 상한을 낮춘 결과와 사용자 전류 차단값 초과 시 오류 유지

평균 RL 모델에서 L=200 µH, R=0.8·1.4·2.0 Ω 각각에 ±0.200 A 지령을 시험했습니다. 역기전력 2.4 V 변화 전후 모든 경우 전류의 절댓값이 약 **0.1994~0.1995 A**였습니다. 모델은 12 V 버스, 1 표본 지연, 1 µs 손실 근사, ADC 양자화를 사용합니다. 실제 PWM 전류 리플과 기계적 방향 전환은 실물 계측 대상입니다.

### 2. App 모의 HAL 76개 시나리오

동일 test runner가 `HB_HARDWARE_VERIFIED=0/1` 두 빌드를 실행했습니다.

- ADC 1회 arm, timer base 1회 시작, 초기 MOE OFF
- 교정 중 MOE OFF, bootstrap에서 CCR1/CCR2=0
- 첫 영점 수집에서 2005~2083 count로 흔들린 뒤 새 1,024표본으로 보정 성공, 같은 흔들림이 반복되면 오류 2로 출력 차단
- 평균 범위를 벗어나거나 한쪽으로 크게 튄 영점 표본 거부, 재측정 중 유지한 `run=1`로 자동 기동 차단
- 입력 111의 레일 오류와 구동 중 역극성 오류에서 최초 ADC 표본 보존, 오류 후 실시간 ADC 갱신
- 양수 지령에서 CCR1 PWM, 음수 지령에서 CCR2 PWM, 정지와 오류에서 MOE OFF
- 고정 듀티에서 정·역방향 비교값, 같은 방향의 듀티 갱신, 모드 전환 시 정지와 명시적인 재기동
- 고정 듀티 모드의 잘못된 지령, 원시 과전류, 역극성, ADC 오류 및 콜백 중단 시 출력 차단
- 12 V 버스 설정에서 ±3 V와 ±10.8 V를 각각 25%, 90%로 환산하고 정·역방향 레지스터에 적용
- 양방향에서 듀티가 50% 경계를 넘나들 때 PWM 비교값과 ADC 비교값(2700 또는 900) 확인
- 운전 중 부호 전환 차단, `run=0` 후 재기동, 0 A를 거친 부호 전환 차단
- ADC driver 오류·샘플 중단·비상 정지, PRIMASK 저장/복원
- CH2 PWM2 오설정, ADC rank/differential 오설정 거부
- TIM1 PLL ×2 경로·잘못된 주파수 거부, APB prescaler 계산
- ADC/timer 시작 API 실패 시 출력 OFF

`tests/fakes/main.h`는 레지스터·HAL을 모의합니다. MCU의 실제 파형·인터럽트 지연을 재현한 시험은 아닙니다.

### 3. 실제 ARM 컴파일·링크

공식 ST HAL·CMSIS를 고정 revision에서 다운로드하고 **Arm GNU GCC 12.2.1**로 Cortex-M4 hard-float 빌드를 수행했습니다. `hb_runtime.c` 삭제 후에는 GCC 기본 CRT와 표준 newlib-nano/nosys(`--specs=nano.specs --specs=nosys.specs`)로 링크합니다.

```sh
python3 scripts/fetch_vendor.py
make CROSS_COMPILE=/path/to/arm-none-eabi-
```

현재 표준 runtime의 기본 출력 차단 빌드에서 ELF·HEX·BIN 생성에 성공했습니다. ELF는 ARM EABI5 hard-float이며 `arm-none-eabi-nm -u` 결과 unresolved symbol이 없습니다. `__libc_init_array`와 메모리 함수는 표준 C 라이브러리, `_init`은 표준 CRT에서 제공하며 대체 사용자 runtime 소스는 추가하지 않았습니다. 이전 버전에서는 기본/출력 허용 두 ARM 빌드도 확인했고, 현재 host 시험은 출력 허용 0/1 양쪽을 계속 검사합니다.

| 항목 | 결과 |
|---|---|
| text | 12,916 B |
| data | 20 B |
| bss | 4,492 B, 4 KiB stack 예약 포함 |
| FLASH 사용량 | 12,936 B / 512 KiB |
| RAM 사용량 | 4,504 B / 64 KiB |

CCM 16 KiB는 이 linker script에서 사용하지 않습니다. 이전 사용자 runtime의 object를 재사용하지 않는 새 build 디렉터리에서 표준 라이브러리 링크를 확인했습니다. Makefile 빌드에는 GCC뿐 아니라 newlib-nano/nosys 라이브러리도 필요하며 CI 설치 목록에 포함했습니다. 다른 GCC 버전·옵션에서는 크기와 파일 hash가 달라질 수 있습니다. 생성 binary는 Git에 커밋하지 않으며 workflow에서 기본 출력 차단 빌드를 생성할 수 있습니다. 원격 workflow 실행 성공은 별도의 상태입니다.

사용자가 사용할 경로는 [CubeMX 생성 → 파일 5개 추가 → CubeIDE Build](INTEGRATION_KO.md)입니다. 사용자가 제공한 생성 소스에서 `HB_App_Init()` 호출을 연결하고 양방향 파일 5개를 적용한 뒤, STM32CubeF3 v1.11.6으로 Debug·Release에 해당하는 ARM GCC 옵션에서 링크를 확인했습니다.

### 4. 회로도·PCB 연결

사용자 업로드 원본을 로컬 `hardware/`에 넣고 실행했습니다.

```sh
python3 scripts/check_hardware_nets.py
```

공유하는 **178개 pad 연결 그룹 일치**와 J1/전원/센서/EN/DT 계약 확인에 통과했습니다. 원본은 공개 Git 업로드 대상에서 제외했습니다. 스크립트·원본 SHA-256·검토 방법은 [하드웨어 문서](HARDWARE_REVIEW_KO.md)에 있습니다. 원본이 없는 clone에서는 이 항목을 실행하려면 파일을 별도로 넣어야 합니다.

## 아직 확인하지 않은 항목

- CubeMX GUI에서 `.ioc` 열기·마이그레이션·Generate Code
- CubeIDE GUI project import·ST-LINK 다운로드·debug launch
- 실장품 A3B 감도와 R13 값, 실제 전원·부품·배선 상태
- PCB routing DRC/ERC, 절연·열·허용 전류
- 실제 4개 gate–source 파형, dead time, bootstrap 전압
- ADC 측정 위상을 바꿀 때 실제 표본 간격과 다음 PWM update까지의 변환·ISR 시간 여유
- 90% 듀티에서 부트스트랩 전압과 실제 권선 전류 피크, 모터·전력단의 연속 운전 온도
- 실제 모터 정격/스톨/온도/속도 조건과 PI 안정성·추종 오차
- 단락 차단 성능, 회생 시 버스 과전압, 독립 하드웨어 OCP

`>3 ms` ADC timeout은 매 PWM 주기의 deadline 감시가 아닙니다. 출력 정지는 정상 callback에서 실행되며 ADC가 멈추면 약 4–5 ms 수준의 SysTick 감시를 거칩니다. CPU가 halt/lockup한 모든 경우를 이 코드가 보장하지는 않습니다.
