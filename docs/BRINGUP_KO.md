# 처음 시험하는 순서

현재 저장본은 실제 모터에서 시험한 펌웨어가 아닙니다. `HB_HARDWARE_VERIFIED=0`으로 부팅하면 영점 보정·측정만 하고 모터 구동 요청은 거부합니다. 출력 허용 설정을 바꾸는 절차는 아래와 같습니다.

## 1. 배선·부품부터 확인

- [실제 커넥터 표](HARDWARE_REVIEW_KO.md)대로 네 게이트 입력과 센서 출력을 배선합니다. J1 핀 2/5는 `3.3GND`입니다.
- 전류 센서 실장 마킹이 **A3B**인지 확인합니다. library ID A2와 Value A3가 다릅니다. A2라면 센서 감도부터 수정해야 합니다.
- 모터 12 V, 게이트 15 V, 로직 3.3 V의 각 공급을 구분합니다. NUCLEO GND는 `3.3GND`에 연결합니다.
- 현재 하드웨어에는 MCU 제어 EN·외부 과전류 break 선이 없습니다. DT도 floating입니다. 네 입력을 단순 GPIO 반전으로 대체하지 않습니다.

## 2. 기본 빌드에서 측정 확인

모터용 DCV1 전원을 분리하고 모터가 멈춘 상태에서 MCU·로직·센서만 구동합니다. 다음 값을 Live Expressions에 추가합니다.

```text
hb_request.run
hb_request.mode
hb_request.duty
hb_request.current_A
hb_request.voltage_V
hb_request.duty_limit
hb_request.current_limit_A
hb_status.state
hb_status.faults
hb_status.calibrated
hb_status.adc_raw
hb_status.offset_count
hb_status.current_A
hb_status.filtered_A
hb_status.reference_A
hb_status.duty
hb_status.gates_enabled
hb_status.adc_irq_count
```

모터 전류가 실제로 0 A일 때 20 kHz ADC 표본으로 영점을 구합니다. 보정 중 일정한 작은 전류가 흐르면 그 값까지 영점에 포함될 수 있습니다. 첫 10 ms는 센서 안정화를 기다리고, 이어서 1,024개 표본(51.2 ms)의 평균과 최대·최소 차이를 계산합니다. 평균이 1800~2300 count이고 최대·최소 차이가 64 count 이하면 `state=2`(IDLE), `calibrated=1`, `faults=0`이 됩니다. 이때 `current_A`는 0 A 근처여야 합니다.

첫 평균이 정상 범위이고 최대·최소 차이만 64 count를 초과하면, 양 끝값이 각각 평균에서 0.20 A 상당(약 49.6 count) 이내인지 확인합니다. 이 조건을 만족하면 새 표본 1,024개로 한 번 더 보정합니다. 새 표본도 원래 평균·폭 기준을 모두 통과해야 합니다. 네 게이트 입력은 보정 내내 LOW이며 첫 ADC 표본부터 보정이 끝날 때까지 약 61.2 ms, 재측정 시 약 112.4 ms입니다. 성공 후에도 기동하려면 `run=0`을 한 번 확인해야 합니다.

`adc_irq_count`는 초당 약 20,000 증가해야 합니다. 기본 guard=0에서 `run=1`과 0이 아닌 지령으로 기동하면 fault `0x10`으로 정지하는 것이 정상입니다. 이 오류를 냈다면 다음 시험 전 MCU를 reset합니다.

## 3. 모터 버스 없이 개루프 PWM 확인

**DCV1 모터 버스를 물리적으로 분리**하고 1·2단계에서 배선과 센서 측정을 확인합니다. 검증용 빌드는 `hb_config.h`의 `HB_HARDWARE_VERIFIED`를 1로 설정하고 다시 빌드·다운로드합니다. 센서 출력은 PA0에 계속 연결합니다. 고정 듀티 모드에서도 영점 보정, ADC 감시, 과전류·역극성 차단이 동작합니다.

1. J1의 게이트 입력 신호를 측정할 수 있게 연결합니다. 보정 후 `hb_request.run=0`, `hb_status.state=2`(IDLE), `hb_status.faults=0`을 확인합니다.
2. Live Expressions에서 `hb_request.mode=1`(`HB_MODE_DUTY`), `hb_request.duty=0.05`, 마지막으로 `hb_request.run=1`을 입력합니다. 이때 0.05는 정방향 **5% 듀티**입니다. 이 모드에서는 `hb_request.current_A`를 사용하지 않습니다.
3. 약 5 ms 부트스트랩 충전 동안 상측 두 입력은 LOW, 하측 두 입력은 HIGH입니다. 운전이 시작되면 TIM1 CCR1에 듀티가 적용되어 J1의 PWMA/PWMA~에 20 kHz 상보 PWM이 나오고 PWMB는 LOW, PWMB~는 HIGH여야 합니다. `state=4`(RUNNING)에서 `hb_request.duty`를 0.06으로 바꾸면 같은 방향의 새 듀티가 램프 없이 적용됩니다.
4. `hb_request.run=0`을 입력하고 IDLE·네 입력 LOW를 확인합니다. 모터가 연결된 경우 축이 완전히 멈춘 뒤 `hb_request.duty=-0.05`, `hb_request.run=1` 순서로 입력합니다. 이번에는 충전 후 CCR2에 5%가 적용되어 PWMB/PWMB~에서 상보 PWM이 나오고 PWMA는 LOW, PWMA~는 HIGH여야 합니다.
5. 각 방향에서 상·하측 PWM 입력 사이의 약 1 µs 데드타임을 확인하고 `hb_request.run=0`으로 정지합니다. `hb_status.duty`에는 부호를 제외한 듀티 크기가 표시됩니다.

5% 지령이면 선택한 채널의 비교값은 180이고, 주기 50 µs 중 내부 PWM 기준 펄스는 2.5 µs입니다. TIM1이 상측의 켜지는 에지를 1 µs 늦추므로 정상 운전 중 J1에서 예상하는 상측 HIGH 폭은 약 1.5 µs입니다.

허용 듀티 입력은 **−0.90~+0.90**이며 0은 출력을 끕니다. 고정 듀티에서는 출력 전류가 인가 전압·속도·부하에 따라 달라집니다. 모드나 방향을 바꾸려면 먼저 `run=0`으로 정지합니다. 운전 중 `run=1`을 유지하고 모드나 부호를 바꾸면 출력이 차단되며, 지령이 0을 거쳐 반대 부호가 되어도 명시적인 `run=0`을 기다립니다.

**전압 지령과 두 제한값을 함께 시험**할 때도 DCV1을 분리한 채 PWM을 관측합니다. 아래 값은 Live Expressions에서 한 항목씩 순서대로 입력합니다.

```c
hb_request.run = 0;               // IDLE·gates_enabled=0 확인
hb_request.mode = HB_MODE_VOLTAGE; // Live Expressions에서는 2
hb_request.voltage_V = 1.2f;       // 12 V 설정에서 요청 듀티 10%
hb_request.duty_limit = 0.05f;     // 적용할 듀티는 최대 5%
hb_request.current_limit_A = 0.5f; // 원시 전류 절댓값이 0.5 A 초과 시 정지
hb_request.run = 1;               // 충전 후 hb_status.duty=0.05 및 A 다리 파형 확인
```

버스를 연결해 운전할 때 전압 모드는 `voltage_V / HB_BUS_V`로 듀티를 계산합니다. `HB_BUS_V`는 12.0 V로 설정되어 있으며 실제 버스 전압을 측정해 맞출 수 있습니다. 제어기가 피드백하는 전기량은 권선 전류입니다. 전압 지령에서 실제 모터 단자 평균 전압은 계측으로 확인합니다.

## 4. 전류 제한 전원에서 전류 PI 제어 시험

파형 확인 후 시험용 제한 전원을 사용해 12 V 모터 버스를 연결합니다. 임시 모터 가정은 [별도 문서](MOTOR_ASSUMPTIONS_KO.md)에 기록했습니다. 실제 부품·모터의 허용 조건을 확인해 초기 전류 제한을 정합니다.

MOSFET의 gate–source 전압과 bootstrap `VDDA−VSSA`를 적절한 차동/절연 계측 방법으로 확인합니다. 상측 source는 스위칭하므로 접지형 오실로스코프의 GND를 상측 source에 임의로 연결하지 않습니다. 독립 전류계와 센서 값·부호를 비교합니다.

보정 완료 후 다음 순서로 시작합니다.

```c
hb_request.run = 0;
hb_request.mode = HB_MODE_CURRENT; // Live Expressions에서는 0 입력
hb_request.duty_limit = 0.10f;     // 예시: 초기 최대 듀티 10%
hb_request.current_limit_A = 0.5f; // 예시: 원시 전류 차단 0.5 A
hb_request.current_A = 0.05f;      // 0.05 A부터 시험
hb_request.run = 1;
```

이후 상태는 `3(BOOTSTRAP)` 약 5 ms → `4(RUNNING)`입니다. 지령은 0.5 A/s로 증가합니다. 필요하면 0.1 A, 0.2 A로 단계적으로 올려 `reference_A`, `current_A`, `duty`를 비교합니다. 실제 ADC 값이 노이즈·리플 때문에 지령과 완전히 동일하지는 않습니다.

```c
hb_request.run = 0; // 다음 ADC 콜백에서 정지
```

정상적인 run 정지는 다음 ADC callback에서 처리합니다. ADC가 중단된 경우 이 시간은 성립하지 않고 SysTick의 별도 timeout을 거칩니다. 전류는 인덕턴스·body diode·부하에 따라 감쇠하므로 입력 LOW가 즉시 권선 전류 0을 의미하지는 않습니다.

방향을 바꾸려면 **`run=0` → 축 정지 확인 → 반대 부호의 전류 지령 → `run=1`** 순서로 실행합니다. `run=1` 상태에서 부호를 바꾸면 출력을 끄고 명시적 `run=0`을 기다립니다. 0 A를 거쳐도 같은 제약이 적용됩니다. 영전류 상태에서도 축은 관성으로 돌 수 있으므로 기동 전에 직접 정지 여부를 확인합니다.

200 µH 모터에서는 PWM 펄스 동안 전류가 빠르게 변할 수 있습니다. ADC는 PWM 주기당 한 시점의 전류를 읽으므로 독립 계측으로 주기 내 피크 전류도 확인합니다. 90%에서 상측 OFF 지령 시간은 5 µs이고 데드타임을 적용한 하측 HIGH 시간은 약 4 µs입니다. 듀티를 올리는 동안 부트스트랩 전압과 전류 피크를 확인합니다. 실물에서 90% 연속 운전은 미검증입니다.

## 상태·오류 읽기

| state | 의미 |
|---|---|
| 0 | 센서 안정 대기, 출력 OFF |
| 1 | 무전류 offset 보정, 출력 OFF |
| 2 | IDLE, 출력 OFF |
| 3 | 양 하측 ON으로 bootstrap 충전 |
| 4 | 선택한 방향으로 운전 중. 전류 PI, 고정 듀티 또는 평균 전압 지령 적용 |
| 5 | 오류 latch, 출력 OFF |

`hb_status.faults`는 bit mask입니다. 복수 원인이 함께 표시될 수 있습니다.

| 값 | 의미 |
|---|---|
| 0x001 | ADC 입력 rail 근처 |
| 0x002 | offset 범위 또는 보정 흔들림 |
| 0x004 | 필터 전 측정 전류 절댓값이 차단값 초과. 기본 1.5 A, 사용자 설정은 `current_limit_A` |
| 0x008 | 잘못된 모드, 활성 지령 또는 운전 제한값이 허용 범위를 벗어나거나 NaN/무한대 |
| 0x010 | 기본 출력 허용 guard=0 |
| 0x020 | HAL ADC 오류 |
| 0x040 | 구동 방향과 반대인 측정 전류 |
| 0x080 | ADC callback 중단 감시 |
| 0x100 | 타이머·ADC·클럭 설정 불일치 |
| 0x200 | Error_Handler/CPU 예외/비상 정지 함수 |

리셋 직후 `faults=2`가 간헐적으로 뜨거나 기동할 때 `faults=64`가 뜨면, **다시 리셋하기 전에** Live Expressions에 다음 값을 추가합니다.

| `hb_status` 필드 | 확인할 값 |
|---|---|
| `offset_attempt` | 첫 영점 표본 전에는 0, 첫 수집은 1, 재측정은 2 |
| `offset_min_count`, `offset_max_count` | 현재 또는 마지막 영점 수집의 양 끝값. 첫 영점 표본 전에는 둘 다 0 |
| `offset_count` | 첫 수집이 끝나기 전에는 초기값 2047.5, 이후에는 마지막으로 끝난 1,024표본의 평균. 채택 여부는 `calibrated`로 확인 |
| `rejected_span_count` | 재측정을 시작하게 만든 첫 수집의 최대·최소 차이. 재측정 이력이 없으면 0 |
| `fault_adc_raw`, `adc_raw` | 첫 오류 시점의 마지막 ADC 표본과 실시간 ADC 표본. ADC 변환 전 오류이면 `fault_adc_raw`는 0 |

예를 들어 첫 평균이 약 2041이고 최소 2005·최대 2083이면 폭은 78 count, 평균과의 거리는 약 36·42 count라 재측정합니다. 두 번째 폭도 64 count를 넘으면 `faults=2`로 정지합니다. `fault_adc_raw`가 111인 시점의 입력은 3.3 V 기준 약 0.089 V이며 영점 수집 중에도 하단 레일 오류(`faults=1`)로 즉시 차단됩니다. 이 값이 보이면 모터 전원을 분리한 채 PA0(D32)와 로직 GND 사이의 센서 전압을 확인합니다.

`faults=64`는 기동·운전 중 **지령 방향으로 환산한 필터 전 전류가 −0.2 A 미만**일 때 발생합니다. `fault_adc_raw`와 보정 평균으로 오류 직전 전류를 계산할 수 있습니다. 기본 설정에서 전류[A]는 `(fault_adc_raw - offset_count) × 3.3 / (4095 × 0.200)`입니다. 모터 버스가 분리된 시험에서 이 오류가 나면 PWM 선 연결 전후의 센서 출력과 PA0 전압을 비교합니다.

오류 원인을 해결하고 MCU를 reset합니다. `hb_status`나 내부 fault를 디버거에서 강제로 0으로 지워 계속 운전하지 않습니다.

## 계측과 디버깅의 한계

ADC·필터·ISR 지연을 거치는 소프트웨어 과전류 감시는 MOSFET 단락 보호 회로를 대신하지 않습니다. `>3 ms` ADC timeout은 샘플이 멈춘 후 tick 위상에 따라 약 4–5 ms 수준에서 작동하며, 50 µs 한 주기 누락이나 ADC 이후 12.5 µs 계산 마감을 감시하지 않습니다. 실제 ISR 실행 시간과 샘플 위상은 오실로스코프 또는 CPU cycle counter로 별도 확인해야 합니다.

디버거에서 CPU를 halt해도 이 코드가 자동으로 모든 게이트를 끄는 것은 아닙니다. PWM이 계속되거나, timer freeze 설정에 따라 한 상태에 멈출 수 있습니다. 모터 전원이 연결된 상태에서 breakpoint/halt를 전류제어의 정지 수단으로 사용하지 마세요. 전원을 분리한 상태에서 디버그 동작부터 확인합니다.
