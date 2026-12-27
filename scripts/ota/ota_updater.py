from __future__ import print_function
import os
import asyncio
import sys
import re
from pathlib import Path

from bleak import BleakClient, BleakScanner
# from bleak.exc import BleakError

header = """#####################################################################
    ------------------------BLE OTA update---------------------
    Arduino code @ https://github.com/fbiego/ESP32_BLE_OTA_Arduino
#####################################################################"""

UART_SERVICE_UUID = "fe590001-54ae-4a28-9f74-dfccb248601d"
UART_RX_CHAR_UUID = "fe590002-54ae-4a28-9f74-dfccb248601d"
UART_TX_CHAR_UUID = "fe590003-54ae-4a28-9f74-dfccb248601d"

PART = 19000
MTU = 250
PROGRESS_PREFIX = 'Upload progress:'

OTA_TIMEOUT = 300


async def start_ota(ble_address: str, filename: str):
    try:
        await asyncio.wait_for(transfer(ble_address, filename), timeout=OTA_TIMEOUT)
    except asyncio.TimeoutError as exc:
        raise RuntimeError("BLE OTA timed out") from exc


async def transfer(ble_address, filename):
    device = await BleakScanner.find_device_by_address(ble_address, timeout=20.0)
    if not device:
        raise ConnectionError(f"Device {ble_address} not found")
    file_content = Path(filename).read_bytes()
    file_parts = (len(file_content) + PART - 1) // PART
    if not 0 < file_parts <= 65535:
        raise ValueError("Invalid firmware size")

    requests = asyncio.Queue()
    result = asyncio.get_running_loop().create_future()
    mode = None

    def handle_disconnect(_):
        if not result.done():
            result.set_result("Disconnected before OTA success")

    def handle_rx(_, data):
        nonlocal mode
        if result.done() or not data:
            return
        if data[0] == 0xF2:
            result.set_result(None)
        elif data[0] == 0x0F:
            result.set_result("OTA failed: " + data[1:].decode(errors="replace"))
        elif data[0] == 0xAA and mode is None:
            if len(data) < 2 or data[1] not in (0, 1):
                result.set_result("Invalid transfer mode")
                return
            mode = data[1]
            requests.put_nowait(0)
        elif data[0] == 0xF1 and mode == 0 and len(data) >= 3:
            requests.put_nowait(int.from_bytes(data[1:3], "big"))

    def print_progress_bar(iteration: int, total: int, prefix: str = '', suffix: str = '', decimals: int = 1, length: int = 100, filler: str = '█', print_end: str = "\r"):
        """
        Call in a loop to create terminal progress bar
        @params:
            iteration   - Required  : current iteration (Int)
            total       - Required  : total iterations (Int)
            prefix      - Optional  : prefix string (Str)
            suffix      - Optional  : suffix string (Str)
            decimals    - Optional  : positive number of decimals in percent complete (Int)
            length      - Optional  : character length of bar (Int)
            filler      - Optional  : bar fill character (Str)
            print_end   - Optional  : end character (e.g. "\r", "\r\n") (Str)
        """
        percent = ("{0:." + str(decimals) + "f}").format(100 *
                                                         (iteration / float(total)))
        filled_length = (length * iteration) // total
        bar = filler * filled_length + '-' * (length - filled_length)
        print(f'\r{prefix} |{bar}| {percent} % {suffix}', end=print_end)
        # Print new line upon complete
        if iteration == total:
            print()

    async def send_part(position: int, data: bytearray, client: BleakClient):
        start = position * PART
        end = (position + 1) * PART
        # print(locals())
        if len(data) < end:
            end = len(data)

        data_length = end - start
        parts = data_length // MTU
        for part_index in range(parts):
            to_be_sent = bytearray([0xFB, part_index])
            for mtu_index in range(MTU):
                to_be_sent.append(
                    data[(position*PART)+(MTU * part_index) + mtu_index])
            await send_data(client, to_be_sent)

        if data_length % MTU:
            remaining = data_length % MTU
            to_be_sent = bytearray([0xFB, parts])
            for index in range(remaining):
                to_be_sent.append(
                    data[(position*PART)+(MTU * parts) + index])
            await send_data(client, to_be_sent)

        await send_data(client, bytearray([0xFC, data_length//256, data_length %
                                           256, position//256, position % 256]), True)

    async def send_data(client: BleakClient, data: bytearray, response: bool = False):
        # print(f'{locals()["data"]}')
        await client.write_gatt_char(UART_RX_CHAR_UUID, data, response)

    async def upload(client):
        await client.start_notify(UART_TX_CHAR_UUID, handle_rx)
        await send_data(client, b"\xfe" + len(file_content).to_bytes(4, "big"))
        await send_data(client, b"\xff" + file_parts.to_bytes(2, "big") + MTU.to_bytes(2, "big"))
        await send_data(client, b"\xfd")
        for index in range(file_parts):
            if not index or mode == 0:
                if await requests.get() != index:
                    raise RuntimeError("Unexpected OTA part request")
            if result.done():
                return
            await send_part(index, file_content, client)
            print_progress_bar(index + 1, file_parts, prefix=PROGRESS_PREFIX, suffix='Complete', length=50)
        await asyncio.shield(result)

    async with BleakClient(device, disconnected_callback=handle_disconnect) as client:
        # A reboot may interrupt the final write immediately after the success notification.
        sender = asyncio.create_task(upload(client))
        try:
            await asyncio.wait([sender, result], return_when=asyncio.FIRST_COMPLETED)
            if not result.done():
                await sender  # propagate write errors
            error = result.result()
            if error:
                raise RuntimeError(error)
        finally:
            sender.cancel()
            await asyncio.gather(sender, return_exceptions=True)
    print("-----------Complete--------------")


def is_valid_address(value: str = None) -> bool:
    # Regex to check valid MAC address
    regex_0 = (r"^([0-9A-Fa-f]{2}[:-])"
               r"{5}([0-9A-Fa-f]{2})|"
               r"([0-9a-fA-F]{4}\\."
               r"[0-9a-fA-F]{4}\\."
               r"[0-9a-fA-F]{4}){17}$")
    regex_1 = (r"^[{]?[0-9a-fA-F]{8}"
               r"-([0-9a-fA-F]{4}-)"
               r"{3}[0-9a-fA-F]{12}[}]?$")

    # Compile the ReGex
    regex_0 = re.compile(regex_0)
    regex_1 = re.compile(regex_1)

    # If the string is empty return false
    if value is None:
        return False

    # Return if the string matched the ReGex
    if re.search(regex_0, value) and len(value) == 17:
        return True

    return re.search(regex_1, value) and len(value) == 36


if __name__ == "__main__":
    print(header)
    # Check if the user has entered enough arguments
    # sys.argv.append("C8:C9:A3:D2:60:8E")
    # sys.argv.append("firmware.bin")

    if len(sys.argv) < 3:
        print("Specify the device address and firmware file")
        import sys
        import os
        filename = os.path.join(os.path.dirname(
            __file__), '.pio', 'build', 'esp32doit-devkit-v1', 'firmware.bin')
        filename = filename if os.path.exists(filename) else "firmware.bin"
        print(
            f"$ {sys.executable} \"{__file__}\" \"C8:C9:A3:D2:60:8E\" \"{filename}\"")
        exit(1)

    print("Trying to start OTA update")
    ble_address = sys.argv[1]
    filename = sys.argv[2]

    # Check if the address is valid
    if not is_valid_address(ble_address):
        print(f"Invalid Address: {ble_address}")
        exit(2)

    # Check if the file exists
    if not os.path.exists(filename):
        print(f"File not found: {filename}")
        exit(3)

    try:
        # Start the OTA update
        asyncio.run(start_ota(ble_address, filename))
    except KeyboardInterrupt:
        print("\nExiting...")
        exit(0)
    except OSError:
        print("\nExiting (OSError)...")
        exit(1)
    except Exception:
        import traceback
        traceback.print_exc()
        exit(2)
