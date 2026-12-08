"""Inspect the native v16 settings vector in a Stage 0 playtest save."""

import hashlib
import json
from pathlib import Path
import struct
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "circuit"))
from circuit_format import Reader, snappy


def read_save(path: Path, fixture_settings_profile: str | None = None,
              wire_dynamic_fixture: bool = False) -> dict:
    encoded = path.read_bytes()
    if encoded[0] != 16:
        raise ValueError(f"expected v16, found v{encoded[0]}")
    reader = Reader(snappy.decompress(encoded[1:]))

    def skip_string():
        reader.take(reader.u16())

    palette = reader.i64()
    reader.take(29)
    reader.take(8 * reader.u16())
    skip_string()
    reader.take(3)
    skip_string()
    skip_string()
    if palette:
        reader.take(512)

    components = []
    fixture_settings = []
    for _ in range(reader.i64()):
        kind, x, y, rotation, identity = (
            reader.u16(), reader.i16(), reader.i16(), reader.u8(), reader.i64()
        )
        skip_string()
        skip_string()
        settings_start = reader.pos
        settings = [int.from_bytes(reader.take(8), "little") for _ in range(reader.u16())]
        if kind == 125 and settings:
            fixture_settings.append((settings_start, reader.pos))
        reader.take(10)
        word_size = reader.i64()
        reader.take(19)
        for _ in range(reader.u16()):
            reader.take(16)
            skip_string()
            reader.take(16)
        for _ in range(reader.u16()):
            skip_string()
            skip_string()
        if kind == 0x4E:
            reader.take(8)
            reader.take(16 * reader.u16())
        components.append(dict(kind=kind, x=x, y=y, rotation=rotation, id=identity,
                               settings=settings, word_size=word_size))

    wires = []
    wire_count_offset = reader.pos
    for _ in range(reader.i64()):
        reader.u8()
        skip_string()
        x, y = reader.i16(), reader.i16()
        segments = []
        while (segment := reader.u16()) & 0x1FFF:
            segments.append(segment)
        wires.append(dict(x=x, y=y, segments=segments))
    if reader.pos != len(reader.data):
        raise ValueError("unexpected trailing v16 data")

    sidecar = path.with_name(path.name + ".tcmod.json")
    bindings = None
    if sidecar.is_file():
        bindings = json.loads(sidecar.read_text(encoding="utf-8"))
        if bindings["circuit_sha256"].lower() != hashlib.sha256(encoded).hexdigest():
            raise ValueError("the circuit and kind-binding hashes differ")
    if wire_dynamic_fixture:
        fixture = [component for component in components if component["kind"] == 125]
        if (wires or not bindings or
                bindings["bindings"] != [dict(kind=125, local_id=9, mod_id="test.phase0-fixture")] or
                [(c["x"], c["y"], c["word_size"]) for c in fixture] != [(-28, 22, 8), (-20, 22, 8)]):
            raise ValueError("expected a fresh, unwired v16 dynamic-width fixture")
        # One eastbound segment, from the source output to the sink input.
        raw = reader.data[:wire_count_offset] + struct.pack("<qBHhhHH", 1, 0, 0, -26, 22, 4, 0)
        encoded = b"\x10" + snappy.compress(raw)
        path.write_bytes(encoded)
        bindings["circuit_sha256"] = hashlib.sha256(encoded).hexdigest()
        sidecar.write_text(json.dumps(bindings, indent=2), encoding="utf-8")
        return read_save(path)
    if fixture_settings_profile:
        if not bindings or bindings["bindings"] != [dict(kind=125, local_id=9, mod_id="test.phase0-fixture")]:
            raise ValueError("expected exactly the Stage 0 fixture binding")
        if len(fixture_settings) != 2:
            raise ValueError("expected two independent settings vectors with values")
        profiles = {
            "empty": ((), ()),
            "different-counts": ((109,), (110, 210, 0, 2**64 - 1)),
        }
        raw = bytearray(reader.data)
        vectors = profiles[fixture_settings_profile]
        for (start, end), values in reversed(list(zip(fixture_settings, vectors))):
            raw[start:end] = len(values).to_bytes(2, "little") + b"".join(
                value.to_bytes(8, "little") for value in values
            )
        encoded = b"\x10" + snappy.compress(bytes(raw))
        path.write_bytes(encoded)
        bindings["circuit_sha256"] = hashlib.sha256(encoded).hexdigest()
        sidecar.write_text(json.dumps(bindings, indent=2), encoding="utf-8")
        return read_save(path)
    return dict(components=components, wires=wires, sidecar=bindings)


if __name__ == "__main__":
    flags = {(): None, ("--clear-fixture-settings",): "empty", ("--vary-fixture-settings",): "different-counts"}
    args = tuple(sys.argv[2:])
    dynamic = args == ("--wire-dynamic-fixture",)
    print(json.dumps(read_save(Path(sys.argv[1]), None if dynamic else flags[args], dynamic), indent=2))
