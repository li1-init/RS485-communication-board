# RS485 controller firmware (STC12C5A60S2)

Open `RS485_Controller.uvproj` in Keil uVision 5. Select the
`STC12C5A60S2` target and press F7. The project uses Keil's installed
8XC52 compiler target for portability. STC-specific SFR definitions come
from the unmodified `STC12C5A60S2.H` exported by the official STC-ISP
v6.97C tool. `board.h` contains only this board's pin aliases and APIs.
Do not include `REG52.H` alongside the STC header.
The generic Keil compiler target does **not** change the physical MCU type.
The intended target is the STC12C5A60S2-35I-LQFP44 on the supplied PCB.

Keil uVision is used here to compile and generate the Intel HEX file. It is
not the STC ISP programmer for this board. After a successful build, use
STC-ISP with the USB-TTL H1 port or the onboard CH340K Type-B port to write
`Objects\RS485_Controller.hex` into the MCU.

## Module layout

Each firmware module has a matching `.c` implementation and `.h` interface.
`main.c` includes the module headers and only coordinates initialization and
the main loop.

| Module | Responsibility |
| --- | --- |
| `board.c` / `board.h` | Pin mapping, isolated digital IO and ADC hardware access |
| `adc.c` / `adc.h` | Periodic four-channel, five-sample acquisition and validity |
| `timer.c` / `timer.h` | 1 ms system tick |
| `serial.c` / `serial.h` | USB UART1, RS485 UART2 and RTU frame buffering |
| `modbus.c` / `modbus.h` | Modbus RTU requests, register/coil map and output fail-safe |

To add or remove a module, update both its `#include` usage and the source/header
entries in `RS485_Controller.uvproj`.

The hardware and software design assume an **11.0592 MHz external crystal**,
UART1 and UART2 at 9600, 8 data bits, no parity, one stop bit. The STC-ISP
clock selection must match. Do not flash a HEX configured for a different
clock or MCU variant.

## Hardware map

This map was read from the five-page JLCEDA schematic netlist opened on
2026-11-17. `AI` and `OUT` are schematic signal names, not ADC channels.

| Function | MCU pin | Net / circuit |
| --- | --- | --- |
| USB serial RX/TX | P3.0 / P3.1 | CH340K TXD/RXD, UART1 |
| RS485 RX/TX | P1.2 / P1.3 | MAX485 RO/DI, UART2 |
| RS485 direction | P1.0 | MAX485 /RE and DE tied, 0=receive |
| ADC1..4 | P1.4..P1.7 | physical ADC channels 4..7 |
| isolated AI1..4 | P4.1, P4.4, P2.7, P2.6 | active low |
| isolated AI5..8 | P2.1, P2.0, P4.0, P3.7 | active low |
| isolated AI9..12 | P3.2, P3.3, P3.4, P3.5 | active low |
| physical OUT1..4 | P0.3, P0.2, P0.1, P0.0 | MCU active low |
| physical OUT5..8 | P0.4, P0.5, P0.6, P0.7 | MCU active low |
| physical OUT9..12 | P2.5, P2.4, P2.3, P2.2 | MCU active low |

The output rows are in physical terminal order and account for the LTV-846S
internal channel pairs. `OptocouplerTest` uses this mapping. The existing
`RS485_Controller` implementation in `board.c` still uses sequential port
bits. Apply the physical mapping and verify each terminal before using
that firmware to operate loads on this board. See the
[output-stage notes](../rs485通讯板技术资料/输出级改造方案.md#4-输出通道结构).

Every output is initialized off. The first port to turn on a direct
output or software command owns control until all such states are off
or its lease expires. Only valid requests from that controlling port
renew the 5-second lease; reads from the other port do not keep outputs
energized. The other port may read and turn states off, but an ON write
returns Modbus exception 06 (busy). When the lease expires, all six
direct outputs and five software commands turn off. The six
internal-logic physical outputs remain off pending the missing
logic/conditions table. No host command may write these six directly.

## Modbus RTU map

Slave 1, 9600 8N1, zero-based addresses. Both the USB/UART1 and
RS485/UART2 ports accept the same protocol. Use only one controlling
master at a time; the other link can monitor. Frame separation is 5 ms.
Invalid CRC/address and incomplete frames are discarded.

| Function | Address | Meaning |
| --- | --- | --- |
| FC04 | 0..19 | ADC1 sample 0..4, ADC2 sample 0..4, etc.; raw 10-bit codes |
| FC04 | 20 | bit 0: ADC cycle valid; bit 1: recent valid communication; bit 2: control lease held |
| FC02 | 0..4 | software command states 1..5 |
| FC02 | 5..11 | isolated physical AI1..AI7 |
| FC02 | 12..23 | extended read-only view of physical AI1..AI12 |
| FC01 | 0..5 | direct physical OUT1..OUT6 states |
| FC01 | 6..11 | internal outputs, currently always off |
| FC01 | 12..16 | software command states 1..5 |
| FC05 | 0..5 | set direct physical OUT1..OUT6 |
| FC05 | 12..16 | set software command state 1..5 |
| FC03 | 0..3 | firmware version, slave ID, fail-safe seconds, pin-map revision |
| FC06 | 2 | set volatile fail-safe seconds, 2..30 (default 5) |

FC05 accepts only `FF00` (on) or `0000` (off). Register and coil data
are big-endian; CRC16 uses polynomial A001, low CRC byte first.
FC05 6..11 returns Modbus exception 02 (illegal address).
Physical AI8..AI12 are wired. The extended FC02 range exposes all
twelve physical channels without changing the existing 12-bit input
map used by the PC application. The final role of those extra inputs
still needs a protocol/UI decision.

ADC register groups represent one acquisition cycle. The MCU discards
one conversion after each channel switch, then retains five conversions
per channel approximately every 2 seconds; the host software calculates
and displays their mean. New samples replace the old set only after
all four channels succeed. If any ADC conversion times out, all twenty
registers read `FFFF` and status bit 0 clears so the PC must not run
automatic rules on stale or mixed data. The reference voltage and calibration
must be checked on actual hardware before interpreting codes as volts.

## Before a physical test

1. Confirm STC-ISP oscillator configuration is the external 11.0592 MHz
   crystal and that P4.4 is configured as GPIO, not a reset function.
2. Verify USB and RS485 receive independently with FC03/FC04. Do not
   attach two masters that issue control writes concurrently.
3. With loads disconnected, test FC05 on OUT1 alone, check that
   OFF=`0000` and ON=`FF00` match the expected optocoupler polarity.
4. Check each isolated input and each ADC voltage within 0..5 V.
5. Only after the complete internal-logic conditions, delays, reset,
   latching and interlocks are supplied, implement and validate OUT7..12.
   This firmware deliberately does not invent those safety rules.

Keil compilation is not an electrical or end-to-end Modbus validation.
The generated HEX must not be treated as a production release before
the tests above.

## Reference projects

The uVision project format and STC12 device definition were checked
against `tomazas/ledcube8x8x8` (MIT license). The UART2/BRT and ADC
register setup was cross-checked against `IOsetting/HML_FwLib_STC12`
(GPL-3.0); its library code is **not** included in this project.
No third-party source code is incorporated in this firmware.

## USB Type-B download and Modbus use

The Type-B connector `USB2` is connected to the onboard `CH340K`. The
CH340K UART pins are crossed to the MCU UART1 pins:

- CH340K `TXD` -> MCU `P3.0/RXD`
- CH340K `RXD` -> MCU `P3.1/TXD`
- USB ground -> MCU ground

The Windows device should appear as a `USB-SERIAL CH340K` COM port. The
same UART1 is used for both STC-ISP programming and runtime Modbus RTU.
Programming and runtime communication are separate states. Close the
Modbus host before downloading, select `STC12C5A60S2` and the CH340K COM
port in STC-ISP, load `Objects\RS485_Controller.hex`, then power-cycle or
reset the board when STC-ISP asks for the target. After programming,
close STC-ISP and open the COM port in the Modbus host at 9600, 8N1,
slave address 1.

USB runtime requests use the same map as RS485. For example, a read of
four holding registers can be sent as `01 03 00 00 00 04 CRC_LO CRC_HI`.
The firmware also polls the RS485 UART2 port in the same main loop, so USB
and RS485 can be connected at the same time. Only one link should issue
control writes while the other link monitors.

The board includes a USB VBUS-to-5 V diode path, but the power available
from a PC USB port has not been validated for the complete board and
external loads. Use the specified 12--24 V DC input for normal hardware
testing and verify the 5 V rail before relying on USB-only power.

## ADC parameters and DMA clarification

This MCU firmware does not use DMA. The STC12C5A60S2 ADC is started and
read by the CPU, while UART reception is interrupt-buffered. Four channels
with five samples per channel every two seconds are within the available
CPU time, so no DMA peripheral setup is required.

The following macros in `adc.h` are software configuration values.

| Macro | Meaning |
| --- | --- |
| `ADC_TRIGGER_THRESHOLD` | Reserved software ADC-code threshold, currently `20`. It is not an ADC hardware trigger register. It will be used when the internal OUT7--OUT12 rule table is supplied. |
| `ADC_CAL_ZERO_CODE` | Measured zero-point ADC code, currently `0`. |
| `ADC_CAL_FULL_SCALE_CODE` | Measured full-scale ADC code, currently `1023`. |
| `ADC_REFERENCE_MV` | Actual ADC reference in millivolts, currently `5000`. |
| `ADC_DIVIDER_TOP_OHM` | Upper input divider resistor, currently `4700 ohm`. |
| `ADC_DIVIDER_BOTTOM_OHM` | Lower divider resistor, currently `100000 ohm`. |
| `ADC_DISPLAY_DECIMALS` | Suggested host display precision, currently three decimal places. |
| `ADC_OVERRANGE_CODE` | Invalid or over-range marker, currently `0xFFFF`. |

The host continues to calculate the mean of the five raw samples and apply
zero/full-scale calibration plus the resistor-divider ratio. FC04 continues to
return the twenty raw ADC values, so the existing host protocol does not change.
The default calibration values are placeholders until a real board is measured.

## Current output ownership

OUT1--OUT6 are host-controlled through FC05. OUT7--OUT12 are reserved for
internal MCU logic and remain off because the hardware engineer has not yet
provided the logic conditions, delays, interlocks, reset behavior, or latching
rules. No automatic rule has been invented for those six outputs.

## STC-ISP download checklist

1. Close the Modbus host and every other program that may have opened the CH340K COM port.
2. Power the board from the specified 12--24 V input and verify the board 5 V rail.
3. In STC-ISP select `STC12C5A60S2`, select the `USB-SERIAL CH340K` COM port, and load `Objects\RS485_Controller.hex`.
4. Keep the Type-B cable connected directly to the board. Do not also connect an active H1 USB-TTL adapter because both use UART1.
5. Start download, then power-cycle the board or press reset when STC-ISP begins target detection. If automatic RTS reset is enabled and detection hangs, disable the RTS reset option and use this manual cold-start sequence.
6. Wait for the success message before closing STC-ISP. Afterward reopen the host at 9600, 8N1, slave address 1.

If STC-ISP remains at “正在检测目标单片机”, the remaining diagnosis requires the complete log, board input voltage, measured 5 V rail, reset-button behavior, and confirmation that the fitted MCU marking is `STC12C5A60S2`. The current screenshot shows an interrupted detection, not a confirmed programming failure.
