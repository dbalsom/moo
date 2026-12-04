import contextlib
import importlib.util
import io
from pathlib import Path
import struct
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("moo2json_v12", ROOT / "python/moo2json.py")
converter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(converter)


class Moo12Tests(unittest.TestCase):
    def test_flags_queues_and_bus_names_in_each_version(self):
        raw = (ROOT / "crates/moo/tests/test_data/v1_2_8086.MOO").read_bytes()
        cycl = raw.index(b"CYCL")
        cycle_count = struct.unpack_from('<I', raw, cycl + 8)[0]
        names = ["INTA", "IOR", "IOW", "HALT", "CODE", "MEMR", "MEMW", "PASV"]
        for minor in (0, 1, 2):
            data = bytearray(raw)
            data[9] = minor
            if minor < 2:
                for index in range(cycle_count):
                    data[cycl + 12 + index * 15 + 11] = (0, 1, 2, 5, 6, 3, 4, 7)[index % 8]
            with contextlib.redirect_stdout(io.StringIO()):
                _, tests = converter.parse_moo_bytes(bytes(data))
            self.assertEqual(len(tests), 1)
            self.assertEqual(tests[0]["final"]["rmask"], {"flags": 0x0FD5})
            self.assertEqual(tests[0]["initial"]["queue"], [0xFB, 0x90])
            self.assertEqual(tests[0]["final"]["queue"], [0x90])
            for index, cycle in enumerate(tests[0]["cycles"]):
                self.assertEqual(cycle[0], index)  # Preserve every pin, including BUSY.
                self.assertIn(names[index % 8], cycle)
            self.assertIn("Tw", tests[0]["cycles"][5])


if __name__ == "__main__":
    unittest.main()
