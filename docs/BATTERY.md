# Battery life: stock firmware and discfw

discfw uses less battery current than the FiiO stock firmware. To find the causes, the unchanged FiiO V2.57 software ran on the same player. The fuel gauge gave the battery current each second.

The conditions were the same for the 2 firmwares:

- The player was on battery power.
- The screen was off.
- Wi-Fi was off.
- Bluetooth was on, with no connection.
- The player played the same MP3 album.

| State | Stock | discfw |
|---|---|---|
| Stopped or paused, DAC on | 106 mA | 74 mA |
| Stopped or paused, DAC off | 84 mA | 66 mA |
| Playback | 112 mA | 100 mA |

## Why the stock firmware uses more current

1. **The DAC stays on for 5 minutes after playback stops: +22 mA.** The delay is fixed in the code of FiiO's player. discfw powers down the DAC after the time in `dac_off_s` of the power profile ([USAGE.md](USAGE.md#battery-and-power)). On discfw, the DAC on costs only 8 mA (74 mA against 66 mA). The cause of this difference is not known. The DAC health checks are probably not the cause ([DAC health checks](#dac-health-checks)).
2. **Bluetooth is always discoverable and listens for connections each 160 ms: approximately 8 mA.** With Bluetooth off, the stock firmware used 8 mA less. discfw listens each 1.28 s, which is the Bluetooth default. discfw is discoverable only in Bluetooth receiver mode.
3. **The DAC power supply always stays on: approximately 9 mA, estimated.** The "DAC off" state of the stock firmware is a low-power mode, and the DAC power supply stays on. discfw closes the DAC driver, and the driver then turns off the supply. This is probably the cause of the remaining difference, but there was no separate measurement. Refer to [DAC power-down](#dac-power-down).
4. **The screen comes on for approximately 60 s each time you connect or disconnect USB: approximately +40 mA during that minute.** discfw turns on the screen only when you push a button.

During playback, the difference is 12 mA. There was no more analysis of this difference. It includes the Bluetooth current and the DAC health checks. Also, the decoder threads of the stock player used approximately 8.7 % of 1 CPU core. discfw used approximately 2 %.

## DAC power-down

The DAC has 2 CS43131 chips. The FiiO kernel driver controls 5 GPIO pins of the DAC: PB08 DAC power, PA12 reset, PB05 analog mute, PB09 and PB12 output amplifiers. There is no schematic, thus it is not known which supplies PB08 turns on.

The driver has 3 methods to power down the DAC:

| Method | Chips | Amplifiers | Reset | DAC power (PB08) |
|---|---|---|---|---|
| `_IO(0x2f)`, low power | mute, low-power mode | off | released | on |
| `_IO(0x30)`, power down | mute, power-down mode | off | released | on |
| Close of `/dev/cs43131` | mute, power-down mode | off | held | off |

- The stock firmware uses `_IO(0x2f)`. After the stock player powered down the DAC, PB08 was still 1.
- discfw closes the 2 DAC nodes. The supply goes off, and the reset holds the 2 chips. A listen test with 30 Ω headphones found no click.
- After a close, the DAC must do a full initialization. Then the first track starts approximately 1.3 s late. If the DAC is on, the delay is 0.07 s. The time to wake up from `_IO(0x2f)` was not measured.
- The 9 mA has no separate measurement. On the stock firmware, this measurement must change PB08 while FiiO's player controls the DAC. This test was not done. On discfw, a test can compare `_IO(0x2f)` with a close.

For the driver data, refer to [STOCK_KERNEL.md](STOCK_KERNEL.md#dac-cs43131-driver).

## DAC health checks

While the DAC is on, FiiO's player does a health check of the 2 DAC chips each second, also during playback. It does the checks only when the output is the DAC. Each check reads 7 registers of each chip on I2C-3, thus 14 reads each second. On discfw, 1 read caused 2 interrupts. Thus, the checks cause approximately 28 interrupts each second. The test of the stock firmware showed approximately 30 interrupts each second on I2C-3, and they stopped when the player powered down the DAC.

discfw does not do these checks. With the DAC on, I2C-3 had 0 interrupts in 20 s. The checks are probably not the cause of the 14 mA difference in DAC current (22 mA against 8 mA). The stock UI program wakes the CPU approximately 450 times each second, but when it was frozen, the current changed by 3 mA or less.

## Wi-Fi without a link

The stock Wi-Fi configuration sets `mpc=0`. With this setting, the Wi-Fi chip keeps its radio on while Wi-Fi has no link, for example when no saved network is in range. This setting was measured on discfw, not on the stock firmware. With `mpc=0`, the idle player used 104 mA. With `mpc=1`, it used 66 mA, approximately 2 mA more than with Wi-Fi off. discfw sets `mpc=1`. The setting has no effect while Wi-Fi has a link ([STOCK_KERNEL.md](STOCK_KERNEL.md#other-workarounds)).

## What made no difference

Each of these changes had an effect of 3 mA or less on the current of the stock firmware:

- The stock UI program was frozen. This program wakes the CPU approximately 450 times each second.
- The touch controller and the display panel went into sleep mode.
- The display engine was stopped.

On discfw, these changes also had no measurable effect:

- A lower CPU clock, from 1200 MHz down to 200 MHz, idle and during playback.
- The low-power mode of the Bluetooth chip.
- Removal of the USB gadget while no USB cable is connected.

In the 2 firmwares, the CPU load is approximately 1 % when the player is idle.

## Not measured

These items were not measured:

- The stock firmware with playback paused.
- The stock firmware with Wi-Fi on.
- The charge protection of the stock firmware.

All the values are from 1 player.
