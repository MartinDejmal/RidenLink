import copy
from contextlib import redirect_stderr, redirect_stdout
import io
import json
from pathlib import Path
import tempfile
import unittest

import profile_library as library


EXAMPLE = Path(__file__).with_name("example.json")


class ProfileLibraryTest(unittest.TestCase):
    def setUp(self):
        self.document = library.read_library(EXAMPLE)

    def rejected(self, change):
        document = copy.deepcopy(self.document)
        change(document)
        with self.assertRaises(library.ProfileError):
            library.validate_document(document)

    def test_example_normalized(self):
        self.assertEqual(self.document["loads"][0]["max_power_mw"], 10_000)
        self.assertEqual(self.document["profiles"][0]["voltage_mv"], 5000)
        self.assertEqual(self.document["profiles"][0]["current_ma"], 500)
        self.assertEqual(library.canonical_text(self.document), EXAMPLE.read_text(encoding="utf-8-sig"))
        self.assertEqual(
            library.validate_document({"schema_version": 1, "loads": [], "profiles": []}),
            {"schema_version": 1, "loads": [], "profiles": []},
        )

    def test_units_and_bounded_numbers(self):
        for value in (1.0, "5000", True, False, None, -10, 5001, 2**32):
            with self.subTest(value=value):
                self.rejected(lambda d: d["profiles"][0].update(voltage_mv=value))
        for value in (0.5, "500", True, None, -1, 2**32):
            with self.subTest(value=value):
                self.rejected(lambda d: d["profiles"][0].update(current_ma=value))
        for field in ("max_voltage_mv", "max_current_ma", "max_power_mw"):
            for value in (0, -1, True, 1.0, "1000", 2**32):
                with self.subTest(field=field, value=value):
                    self.rejected(lambda d: d["loads"][0].update({field: value}))
        self.rejected(lambda d: d["loads"][0].update(load_id=0))
        self.rejected(lambda d: d["profiles"][0].update(load_id=True))
        self.rejected(lambda d: d["profiles"][0].update(load_id=2))

    def test_all_limits_and_exact_power(self):
        for voltage, current in ((12_010, 10), (1000, 2001), (10_000, 1001)):
            with self.subTest(voltage=voltage, current=current):
                self.rejected(
                    lambda d: d["profiles"][0].update(voltage_mv=voltage, current_ma=current)
                )
        document = copy.deepcopy(self.document)
        document["profiles"][0].update(voltage_mv=10_000, current_ma=1000)
        library.validate_document(document)  # 10 W exactly.
        document["profiles"][0].update(voltage_mv=0, current_ma=0)
        library.validate_document(document)

        document["loads"][0].update(max_voltage_mv=60_000, max_current_ma=6000, max_power_mw=120_000)
        document["profiles"][0].update(voltage_mv=28_000, current_ma=4000)
        library.validate_document(document)
        for voltage, current in ((28_010, 1), (10, 4001)):
            document["profiles"][0].update(voltage_mv=voltage, current_ma=current)
            library.validate_document(document)
            with self.assertRaises(library.ProfileError):
                library.validate_document(document, {"max_voltage_mv": 28_000, "max_current_ma": 4000})

        # 1.02 mW must not be rounded down into an explicit 1 mW limit.
        document["loads"][0].update(max_voltage_mv=1000, max_current_ma=100, max_power_mw=1)
        document["profiles"][0].update(voltage_mv=10, current_ma=100)
        library.validate_document(document)
        document["profiles"][0].update(voltage_mv=20, current_ma=51)
        with self.assertRaises(library.ProfileError):
            library.validate_document(document)

    def test_optional_limits_and_import_bounds(self):
        for limits in ({"max_voltage_mv": 4999}, {"max_current_ma": 499}, {"max_power_mw": 2499}, {"max_current_ma": 0}, {"unknown": 1}):
            with self.subTest(limits=limits), self.assertRaises(library.ProfileError):
                library.validate_document(self.document, limits)
        library.validate_document(self.document, {"max_voltage_mv": 5000, "max_current_ma": 500, "max_power_mw": 2500})
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "oversized.json"
            path.write_bytes(b" " * (library.MAX_INPUT_BYTES + 1))
            with self.assertRaises(library.ProfileError):
                library.read_library(path)
        self.rejected(lambda d: d.update(profiles=[d["profiles"][0]] * (library.MAX_ITEMS + 1)))

    def test_schema_refuses_extra_or_missing_fields(self):
        for field in ("auto_on", "memory", "password", "token", "enabled", "voltage_v", "current_a"):
            with self.subTest(field=field):
                self.rejected(lambda d: d["profiles"][0].update({field: True}))
        self.rejected(lambda d: d["loads"][0].update(api_key="fiction"))
        self.rejected(lambda d: d.update(notes="fiction"))
        self.rejected(lambda d: d["profiles"][0].pop("voltage_mv"))
        self.rejected(lambda d: d["loads"][0].pop("max_power_mw"))
        for version in (0, 2, True, "1"):
            self.rejected(lambda d: d.update(schema_version=version))
        self.rejected(lambda d: d.update(loads={}))
        self.rejected(lambda d: d.update(profiles=None))

    def test_duplicate_names_ids_and_normalization(self):
        document = copy.deepcopy(self.document)
        document["profiles"][0]["name"] = "  Žárovka  "
        normalized = library.validate_document(document)
        self.assertEqual(normalized["profiles"][0]["name"], "Žárovka")
        self.assertEqual(document["profiles"][0]["name"], "  Žárovka  ")
        duplicate = dict(document["profiles"][0], name="z\u030ca\u0301rovka")
        document["profiles"].append(duplicate)
        with self.assertRaises(library.ProfileError):
            library.validate_document(document)
        self.rejected(lambda d: d["loads"].append(dict(d["loads"][0], name="Jiná")))
        self.rejected(lambda d: d["loads"].append(dict(d["loads"][0], load_id=2)))
        for name in ("", " ", "\tprofil", "x\u202ey", "x\u200by", 1, "x" * 81):
            self.rejected(lambda d: d["profiles"][0].update(name=name))

    def test_normalization_order(self):
        document = copy.deepcopy(self.document)
        document["loads"].insert(0, dict(document["loads"][0], load_id=2, name="Druhá"))
        document["profiles"].insert(0, dict(document["profiles"][0], load_id=2, name="Zeta"))
        document["profiles"].append(dict(document["profiles"][0], name="Alfa"))
        canonical = library.canonical_text(document)
        parsed = json.loads(canonical)
        self.assertEqual([x["load_id"] for x in parsed["loads"]], [1, 2])
        self.assertEqual(
            [x["name"] for x in parsed["profiles"]],
            ["Alfa", "Fiktivní profil 5 V 500 mA", "Zeta"],
        )
        self.assertEqual(canonical, library.canonical_text(parsed))

    def test_raw_json_rejects_duplicates_and_noninteger_tokens(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "raw.json"
            text = library.canonical_text(self.document)
            invalid = (
                text.replace('"schema_version": 1', '"schema_version": 1, "schema_version": 1'),
                text.replace('"load_id": 1', '"load_id": 1, "load_id": 1'),
                text.replace('"voltage_mv": 5000', '"voltage_mv": 5000, "voltage_mv": 6000'),
                text.replace('"voltage_mv": 5000', '"voltage_mv": 5000.0'),
                text.replace('"voltage_mv": 5000', '"voltage_mv": 5e3'),
                text.replace('"voltage_mv": 5000', '"voltage_mv": NaN'),
                text.replace('"voltage_mv": 5000', '"voltage_mv": Infinity'),
                text[:30],
            )
            for sample in invalid:
                path.write_text(sample, encoding="utf-8")
                with self.assertRaises(library.ProfileError):
                    library.read_library(path)
            path.write_bytes(b"\xff\xfe")
            with self.assertRaises(library.ProfileError):
                library.read_library(path)
            path.write_text(text, encoding="utf-8-sig")
            self.assertEqual(library.read_library(path), self.document)

    def test_cli_round_trip_and_no_overwrite(self):
        def call(*args):
            with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
                return library.main(args)

        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "source.json"
            imported = Path(directory) / "imported.json"
            exported = Path(directory) / "exported.json"
            source.write_text(json.dumps(self.document, ensure_ascii=True), encoding="utf-8")
            source_before = source.read_bytes()
            self.assertEqual(call("check", str(source)), 0)
            self.assertEqual(call("import", str(source), str(imported)), 0)
            self.assertEqual(call("export", str(imported), str(exported)), 0)
            self.assertEqual(imported.read_bytes(), exported.read_bytes())
            self.assertEqual(source.read_bytes(), source_before)
            self.assertEqual(call("import", str(source), str(imported)), 1)
            self.assertEqual(call("export", str(source), str(source)), 1)
            self.assertEqual(source.read_bytes(), source_before)
            self.assertEqual(imported.read_bytes(), exported.read_bytes())
            missing_output = Path(directory) / "invalid-output.json"
            source.write_text("invalid", encoding="utf-8")
            self.assertEqual(call("import", str(source), str(missing_output)), 1)
            self.assertFalse(missing_output.exists())
            self.assertEqual(call("check", str(source)), 1)
            self.assertEqual(call("check", str(missing_output)), 1)


if __name__ == "__main__":
    unittest.main()
