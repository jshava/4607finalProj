# Developer notes

These notes are for someone opening the project without its earlier design
history. We follow one sensor sample from the handheld Pico to the live plot and
CSV, then map the files responsible for each step.

## Telemetry flow

1. `main.c` reads the MPU-6050, filters roll and pitch, and formats a
   newline-delimited `ATTITUDE` record. It writes the record to USB serial and,
   when connected, to the handheld's Wi-Fi client.
2. The handheld's `wifi_module.c` hosts the `AttitudeTrainer` access point and
   accepts one TCP telemetry client. With the two-Pico setup, that client is
   `wifi_receiver.c`; the receiver forwards the raw stream to the laptop over
   USB without parsing it.
3. `ground_station.py` reads either USB serial or a direct Wi-Fi TCP stream. It
   parses `ATTITUDE` records for the rolling plots and writes the full session
   to CSV.
4. The `RECORDING,ON/OFF` messages are annotations, not a sensor-data gate. We
   keep sampling, plotting, and logging while recording is off; the CSV status
   column marks the selected interval. The calibration button instead updates
   the roll/pitch reference used by later `ATTITUDE` records.


### Why the project reports roll and pitch, but not yaw

The MPU-6050 is a six-axis sensor: it measures acceleration on X/Y/Z and
rotation rate on X/Y/Z. Gravity gives us a direction reference, so the firmware
can estimate roll and pitch from acceleration and combine that with the
gyroscope in a complementary filter. Yaw is rotation around the gravity axis;
turning that way does not change the gravity measurement. The gyro's Z-axis
rate (`gz_dps`) is available, but adding it up to estimate yaw accumulates
sensor-bias error and drifts. There is no magnetometer or other absolute heading
reference in this hardware, so the project does not claim a stable yaw angle.

### How the firmware reads the MPU-6050

`main.c` uses I2C controller `i2c1` on GP6 (SDA) and GP7 (SCL), at address
`0x68`. It first checks the sensor's identity register and wakes/configures the
device. Every 50 ms it selects the accelerometer's first output register and
reads six bytes for X/Y/Z, then reads six gyroscope bytes. Adjacent high/low
bytes are combined into signed 16-bit values and scaled into g and degrees per
second. A complementary filter produces roll and pitch; the code subtracts the
calibration reference before sending those angles to the display and host.

The OLED does **not** read the MPU itself. `main.c` formats the latest
measurements and status into text rows, then calls the display driver's
`oled_display_write_line`. The OLED driver uses a separate I2C controller,
`i2c0` on GP8/GP9, so its screen updates do not share the MPU's I2C bus.


### What turns the LEDs on and off

The main loop decides the LED states and writes them to the GPIO output pins:

- The GP19 status LED is solid when either the laptop's USB serial connection
  is open or the handheld has an active Wi-Fi TCP client. Otherwise the loop
  toggles it every 500 ms. The two-Pico receiver counts as a host through its
  TCP connection to the handheld, even though its USB cable goes to the laptop.
- The handheld checks for a stale TCP client that has stopped acknowledging
  telemetry. After the five-second timeout it closes that connection; the
  status LED then returns to its waiting blink until a client reconnects.
- The GP18 reset-indicator LED is on for one second after startup. Pressing the
  calibration button starts the same one-second pulse. It is not the Pico's
  physical reset input.

The buttons are active-low and use the shared debounce helper; a press is
reported once after the input has remained stable for 30 ms.

### How the two Picos communicate

The handheld is the Wi-Fi access point and TCP server. It advertises
`AttitudeTrainer` at `192.168.4.1` and listens for telemetry clients on TCP port
`4242`. The second Pico joins that network as a station at static address
`192.168.4.2`, opens a TCP connection to `192.168.4.1:4242`, and forwards each
received byte to its USB serial port. No wire connects the Pico boards; their
data path is Wi-Fi, IP, and TCP.

The firmware sends newline-terminated text records such as `ATTITUDE`, which
carry the angles, acceleration, and gyro values. TCP preserves byte order, but
one TCP packet is not necessarily one complete text line; the receiver
therefore forwards bytes without assuming packet boundaries, and the laptop's
line reader splits on newline. In this setup, connect only the receiver Pico to
the laptop. The handheld accepts one TCP client, and the ground station reads
the receiver's USB serial stream.

### DHCP, IP addresses, and lwIP in plain language

The two-Pico receiver uses static address `192.168.4.2` because it previously
had trouble obtaining a lease from the handheld's DHCP service. The handheld's
DHCP server is still useful for a laptop joining the access point directly.
lwIP is the embedded TCP/IP networking library used by both Pico firmwares:
the handheld uses it to accept and send TCP data, while the receiver uses it to
join the AP and receive that data. A TCP control block represents a connection;
lwIP's packet buffers (`pbuf`s) can contain one or more chunks of incoming
bytes.

### How to launch the ground station

Install the packages listed in `requirements.txt` (`pyserial` and
`matplotlib`). For the two-Pico setup, plug only the receiver Pico into the
laptop and launch `Launch Ground Station.command`, or run
`python3 attitude_trainer/ground_station.py` from the repository root. With no
arguments, the Python program uses pyserial to find exactly one Pico-like USB
serial port, opens it at 115200 baud, and errors rather than guessing if it
finds multiple devices. Stop VS Code's Serial Monitor first if it has the port
open.

For a laptop connected directly to the handheld access point, use
`Launch Wi-Fi Ground Station.command` or run
`python3 attitude_trainer/ground_station.py --wifi`. That mode opens a TCP
socket to `192.168.4.1:4242`; it is not the mode for the two-Pico bridge. (STILL IN
DEVELOPMENT!)

The receiver loop handles incoming lines, updates the live Matplotlib plot, and
writes every pass to a full-session CSV under
`~/Documents/AttitudeTrainer`. Deques retain only the recent 20-second display
window; the CSV is not trimmed. The `RECORDING` state marks samples in the CSV
but does not stop logging.

### Is this concurrency?

If we needed true software concurrency, a reasonable next design would use an
RTOS with separate periodic sensor/control and display tasks, plus bounded
queues for telemetry and a latest-sample snapshot for the screen. The Wi-Fi
stack must be migrated to an RTOS/thread-safe lwIP configuration first, or kept
owned by one network task: the current raw lwIP callbacks must not be called
arbitrarily from multiple tasks. On the laptop, a serial-reader worker could
place samples on a queue while the GUI thread remains responsible for
Matplotlib; CSV writing could consume the same samples. Queues need an explicit
full-buffer policy so slow display or logging work cannot silently corrupt
sensor timing.

## Files to start with

| File | Responsibility |
|---|---|
| `main.c` | Handheld firmware entry point: buttons, LEDs, sensor reads, roll/pitch filtering, display updates, and telemetry output. |
| `board_pins.h` | Shared GPIO assignments, including the MPU I2C pins, used by firmware and the peripheral test. |
| `button_debounce.c`, `button_debounce.h` | Active-low button setup and one-shot press detection after the input is stable. |
| `wifi_module.c`, `wifi_module.h` | Handheld access point, DHCP/TCP server, telemetry writes, and stale-client timeout. |
| `wifi_receiver.c` | Second-Pico station client. It uses static IP `192.168.4.2` and bridges the TCP byte stream to USB serial. |
| `lcd_display.c`, `lcd_display.h` | Character-LCD driver used by the default `attitude_trainer` target. |
| `oled_display.c`, `oled_display.h` | SSD1306 OLED driver used by `attitude_trainer_oled`; it maps text rows onto the display framebuffer. |
| `ground_station.py` | Laptop entry point for USB or Wi-Fi input, live plots, and full-session CSV logging. |
| `test_ground_station.py` | Host-side tests for TCP line framing, default CSV paths, and command-line selection. |
| `plot_ground_station.py` | Separate offline utility for plotting an existing CSV; it is not the live receiver. |
| `peripheral_test.c` | Standalone LCD/button/LED test that runs without the MPU-6050 or Wi-Fi. |
| `CMakeLists.txt` | Defines the LCD, OLED, receiver-bridge, and peripheral-test firmware targets. |
| `requirements.txt` | Python packages required by the live receiver and plotting tools. |
| Root `Launch Ground Station.command` / `Launch Wi-Fi Ground Station.command` | Convenience launchers for the matching USB or Wi-Fi mode of `ground_station.py`. |

## Build and configuration support

The usual outputs are `attitude_trainer.uf2` (LCD handheld),
`attitude_trainer_oled.uf2` (OLED handheld), and `attitude_receiver.uf2`
(second-Pico bridge). `peripheral_test.uf2` is only for checking the local
buttons, LEDs, and LCD.

`dhcpserver.c` and `dhcpserver.h` provide the handheld access point's DHCP
service. `lwipopts.h` configures the Pico SDK's lwIP stack, while
`pico_sdk_import.cmake` loads the SDK. These support the active build but are
not part of the sensor-to-dashboard application logic.

When changing the telemetry format, update the producer in `main.c`, the
consumer in `ground_station.py`, and any CSV expectations together. Keep the
newline delimiter: both the serial reader and `SocketLineReader` use it to
separate messages from a byte stream.
