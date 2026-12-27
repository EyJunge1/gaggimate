import sys
import unittest
from unittest.mock import AsyncMock, MagicMock, patch

with patch.dict(sys.modules, bleak=MagicMock()):
    import ota_updater as ota


class TransferTest(unittest.IsolatedAsyncioTestCase):
    mode = 1
    outcome = b'\xf2\x00\x02'

    async def run_transfer(self):
        parts = []
        client = MagicMock()
        client.__aenter__.return_value = client
        client.start_notify = AsyncMock()

        async def write(uuid, data, response):
            notify = client.start_notify.call_args.args[1]
            disconnect = ota.BleakClient.call_args.kwargs['disconnected_callback']
            if data[0] == 0xFD:
                notify(None, bytes([0xAA, self.mode]))
            if data[0] == 0xFC:
                parts.append(int.from_bytes(data[3:], 'big'))
                if len(parts) == 1:
                    notify(None, bytes([0xF1, 0, 1 if not self.mode else 99]))
                elif self.outcome != 'timeout':
                    if self.outcome:
                        notify(None, self.outcome)
                    disconnect(client)

        client.write_gatt_char = write
        ota.BleakClient.return_value = client
        ota.BleakScanner.find_device_by_address = AsyncMock(return_value='device')
        with patch.object(ota.Path, 'read_bytes', return_value=b'x' * (ota.PART + 1)), patch.object(ota, 'OTA_TIMEOUT', 0.3):
            await ota.start_ota('address', 'image')
        self.assertEqual(parts, [0, 1])

    async def test_success_and_reboot(self):
        await self.run_transfer()
        self.mode = 0
        await self.run_transfer()

    async def test_failure(self):
        self.outcome = b'\x0fflash'
        with self.assertRaisesRegex(RuntimeError, 'flash'):
            await self.run_transfer()

    async def test_disconnect(self):
        self.outcome = None
        with self.assertRaisesRegex(RuntimeError, 'Disconnected'):
            await self.run_transfer()

    async def test_timeout(self):
        self.outcome = 'timeout'
        with self.assertRaisesRegex(RuntimeError, 'timed out'):
            await self.run_transfer()


if __name__ == '__main__':
    unittest.main()
