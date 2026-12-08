import hashlib
import json
import pathlib
import subprocess
import sys
import tempfile
import unittest


CLI = pathlib.Path(sys.argv.pop(1)).resolve()


class JitOptimizerCLI(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(dir=CLI.parent)
        self.addCleanup(temp.cleanup)
        directory = pathlib.Path(temp.name)
        self.source = directory / "输入 x64.bin"
        self.output = directory / "输出 x64.bin"

    def invoke(self, entry):
        self.assertTrue(CLI.is_file(), f"Standalone executable missing: {CLI}")
        return subprocess.run(
            [CLI, self.source, entry, self.output], capture_output=True, text=True
        )

    def test_rewrites_code_and_relocates_entry(self):
        original = bytes.fromhex("4d89c0 c3 4889c8 eb03 4d89c0 c3")
        self.source.write_bytes(original)
        result = self.invoke("0x4")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("status=optimized entry=1 ", result.stdout)
        self.assertEqual(self.output.read_bytes(), bytes.fromhex("c3 4889c8 eb00 c3"))
        self.assertEqual(self.source.read_bytes(), original)

    def test_preserves_unsupported_layout(self):
        original = bytes.fromhex("488b0500000000 c3")  # RIP-relative data reference.
        self.source.write_bytes(original)
        result = self.invoke("0")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("status=unchanged entry=0 ", result.stdout)
        self.assertEqual(self.output.read_bytes(), original)

    def test_rejects_invalid_entry_without_writing_output(self):
        self.source.write_bytes(b"\xc3")
        for entry in ("-1", "1", "0x", "0tail", "18446744073709551616"):
            with self.subTest(entry=entry):
                self.assertNotEqual(self.invoke(entry).returncode, 0)
                self.assertFalse(self.output.exists())

    def test_preserves_an_existing_output_file(self):
        self.source.write_bytes(b"\xc3")
        self.output.write_bytes(b"existing output")
        self.assertNotEqual(self.invoke("0").returncode, 0)
        self.assertEqual(self.output.read_bytes(), b"existing output")

    def make_simplexc_blob(self, text, slots=b""):
        data = bytes.fromhex("78 56 34 12 00 00 00 00")
        stub = bytes.fromhex("48b80000000000000000 ffe0")
        body = text.ljust(32, b"\xcc") + data + stub + b"\x90" * 4 + stub + slots
        blob = ((len(body) + 8) | (1 << 62)).to_bytes(8, "little") + body
        self.source.write_bytes(blob)
        offsets = self.source.with_suffix(".offsets")
        offsets.write_text(json.dumps({
            "version": 1, "artifact": {"len": len(blob), "sha256": hashlib.sha256(blob).hexdigest()},
            "header_len": 8, "code_size": len(body), "entry": 0,
            "body_end": 40, "stubs_base": 40, "slots_base": 68,
            "sections": [
                {"class": "text", "blob_off": 0, "size": len(text)},
                {"class": "data", "blob_off": 32, "size": 8},
            ],
        }), encoding="utf-8")
        return blob, offsets

    def invoke_simplexc(self, offsets):
        return subprocess.run([CLI, "--simplexc", self.source, offsets, self.output],
                              capture_output=True, text=True)

    def test_simplexc_preserves_rip_references_stub_and_blob_layout(self):
        original, offsets = self.make_simplexc_blob(bytes.fromhex(
            "488b0519000000 4889c1 4889c8 e826000000 c3"
        ))
        result = self.invoke_simplexc(offsets)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("status=optimized entry=0 ", result.stdout)
        self.assertEqual(self.output.read_bytes(), original[:18] + bytes.fromhex("0f1f00") + original[21:])

    def test_simplexc_does_not_rewrite_across_branch_target(self):
        original, offsets = self.make_simplexc_blob(bytes.fromhex("7403 4889c1 4889c8 c3"))
        result = self.invoke_simplexc(offsets)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("status=unchanged entry=0 ", result.stdout)
        self.assertEqual(self.output.read_bytes(), original)

    def test_simplexc_preserves_an_import_slot_and_its_rip_relative_call(self):
        original, offsets = self.make_simplexc_blob(
            bytes.fromhex("4889c1 4889c8 ff1538000000 c3"), slots=b"\0" * 8
        )
        result = self.invoke_simplexc(offsets)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("status=optimized entry=0 ", result.stdout)
        self.assertEqual(self.output.read_bytes(), original[:11] + bytes.fromhex("0f1f00") + original[14:])

    def test_simplexc_rejects_metadata_for_different_blob(self):
        original, offsets = self.make_simplexc_blob(b"\xc3")
        self.source.write_bytes(original[:-1] + b"\x90")
        result = self.invoke_simplexc(offsets)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(self.output.exists())

    def test_simplexc_preserves_unknown_indirect_target(self):
        original, offsets = self.make_simplexc_blob(bytes.fromhex("4889c1 4889c8 ffe0"))
        result = self.invoke_simplexc(offsets)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("status=unchanged entry=0 ", result.stdout)
        self.assertIn("reason=unsupported_control_flow_or_encoding", result.stdout)
        self.assertEqual(self.output.read_bytes(), original)


if __name__ == "__main__":
    unittest.main()
