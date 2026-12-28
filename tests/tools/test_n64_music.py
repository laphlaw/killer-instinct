"""Check the cartridge music cache budget without game assets."""

from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "platform/n64/tools/packaging"))
from cart64_fmv import fit_music  # noqa: E402
from playable_audio import LOGPCM_STREAMS, bank_header  # noqa: E402


class MusicCacheTest(unittest.TestCase):
    def test_cache_and_decoder_table_agree(self):
        for select in (False, True):
            with self.subTest(select=select), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                cache = root / "logpcm"
                cache.mkdir()
                source = root / "audio-vadpcm-bank.h"
                header = root / "music-bank.h"
                frames = dict.fromkeys(LOGPCM_STREAMS, 256)
                source.write_text(bank_header(frames))
                for key in frames:
                    (cache / f"{key}.pcm").write_bytes(bytes(32768))
                fit_music(root, source, header, 90000, select)
                remaining = {p.stem: frames[p.stem] for p in cache.glob("*.pcm")}
                self.assertEqual(header.read_text(), bank_header(remaining))
                self.assertEqual(source.read_text(), bank_header(frames))
                self.assertEqual(len(frames) - len(remaining), 3)
                self.assertEqual("361ae2" in remaining, not select)
                self.assertIn("04edac", remaining)


if __name__ == "__main__":
    unittest.main()
