"""Offline RidenLink profile library validator and converter."""

import argparse
import json
from pathlib import Path
import sys
import unicodedata

SCHEMA_VERSION = 1
MAX_UINT32 = 2**32 - 1
MAX_INPUT_BYTES = 1024 * 1024
MAX_ITEMS = 1000
ASSEMBLY_LIMIT_FIELDS = ("max_voltage_mv", "max_current_ma", "max_power_mw")


class ProfileError(ValueError):
    """Invalid or unsupported profile library."""


def _unique_pairs(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ProfileError("Duplicitní klíč JSON.")
        result[key] = value
    return result


def _reject_float(_value):
    raise ProfileError("Číselné položky musí být zapsány jako celá čísla.")


def _reject_constant(_value):
    raise ProfileError("NaN a nekonečno nejsou platná čísla.")


def _fields(obj, expected, location):
    if not isinstance(obj, dict):
        raise ProfileError(f"{location} musí být objekt JSON.")
    if set(obj) != set(expected):
        raise ProfileError(f"{location} musí obsahovat přesně pole {', '.join(expected)}.")


def _integer(value, location, minimum=0, maximum=MAX_UINT32):
    # bool is a subclass of int in Python, but is a JSON logical value.
    if type(value) is not int or not minimum <= value <= maximum:
        raise ProfileError(
            f"{location} musí být celé číslo v rozsahu {minimum} až {maximum}."
        )
    return value


def _name(value, location):
    if not isinstance(value, str) or any(
        unicodedata.category(char).startswith("C")
        or (char.isspace() and char != " ")
        for char in value
    ):
        raise ProfileError(f"{location} musí být čitelný text bez řídicích znaků.")
    name = unicodedata.normalize("NFC", value).strip(" ")
    if not 1 <= len(name) <= 80:
        raise ProfileError(f"{location} musí mít délku 1 až 80 znaků.")
    return name


def _name_key(name):
    return unicodedata.normalize("NFC", name.casefold())


def _check_unique_name(name, seen, location):
    key = _name_key(name)
    if key in seen:
        raise ProfileError(f"{location} má duplicitní název.")
    seen.add(key)


def _load(obj, location):
    fields = ("load_id", "name", "max_voltage_mv", "max_current_ma", "max_power_mw")
    _fields(obj, fields, location)
    return {
        "load_id": _integer(obj["load_id"], f"{location}.load_id", 1),
        "name": _name(obj["name"], f"{location}.name"),
        "max_voltage_mv": _integer(obj["max_voltage_mv"], f"{location}.max_voltage_mv", 1),
        "max_current_ma": _integer(obj["max_current_ma"], f"{location}.max_current_ma", 1),
        "max_power_mw": _integer(obj["max_power_mw"], f"{location}.max_power_mw", 1),
    }


def _profile(obj, location, loads, limits):
    fields = ("name", "load_id", "voltage_mv", "current_ma")
    _fields(obj, fields, location)
    load_id = _integer(obj["load_id"], f"{location}.load_id", 1)
    if load_id not in loads:
        raise ProfileError(f"{location}.load_id odkazuje na neznámou zátěž.")
    load = loads[load_id]
    voltage = _integer(obj["voltage_mv"], f"{location}.voltage_mv")
    current = _integer(obj["current_ma"], f"{location}.current_ma")
    if voltage % 10:
        raise ProfileError(f"{location}.voltage_mv musí být násobkem 10 mV.")
    if voltage > min(limits.get("max_voltage_mv", MAX_UINT32), load["max_voltage_mv"]):
        raise ProfileError(f"{location} překračuje mez napětí.")
    if current > min(limits.get("max_current_ma", MAX_UINT32), load["max_current_ma"]):
        raise ProfileError(f"{location} překračuje mez proudu.")
    # mV * mA gives microwatts. Compare exactly to mW * 1000.
    if voltage * current > min(limits.get("max_power_mw", MAX_UINT32), load["max_power_mw"]) * 1000:
        raise ProfileError(f"{location} překračuje mez výkonu U×I.")
    return {
        "name": _name(obj["name"], f"{location}.name"),
        "load_id": load_id,
        "voltage_mv": voltage,
        "current_ma": current,
    }


def _assembly_limits(limits):
    if limits is None:
        return {}
    if not isinstance(limits, dict) or set(limits) - set(ASSEMBLY_LIMIT_FIELDS):
        raise ProfileError("Neplatné meze sestavy.")
    return {field: _integer(value, f"Meze sestavy.{field}", 1) for field, value in limits.items()}


def validate_document(document, limits=None):
    """Return a new, normalized library object after strict validation."""
    limits = _assembly_limits(limits)
    _fields(document, ("schema_version", "loads", "profiles"), "Knihovna")
    _integer(document["schema_version"], "schema_version", SCHEMA_VERSION, SCHEMA_VERSION)
    if not isinstance(document["loads"], list) or not isinstance(document["profiles"], list):
        raise ProfileError("loads a profiles musí být pole JSON.")

    if len(document["loads"]) > MAX_ITEMS or len(document["profiles"]) > MAX_ITEMS:
        raise ProfileError(f"Knihovna smí obsahovat nejvýše {MAX_ITEMS} zátěží a {MAX_ITEMS} profilů.")

    loads = {}
    load_names = set()
    for index, obj in enumerate(document["loads"]):
        location = f"loads[{index}]"
        item = _load(obj, location)
        if item["load_id"] in loads:
            raise ProfileError(f"{location} má duplicitní load_id.")
        _check_unique_name(item["name"], load_names, location)
        loads[item["load_id"]] = item

    normalized_profiles = []
    profile_names = set()
    for index, obj in enumerate(document["profiles"]):
        location = f"profiles[{index}]"
        item = _profile(obj, location, loads, limits)
        _check_unique_name(item["name"], profile_names, location)
        normalized_profiles.append(item)

    return {
        "schema_version": SCHEMA_VERSION,
        "loads": [loads[load_id] for load_id in sorted(loads)],
        "profiles": sorted(normalized_profiles, key=lambda item: _name_key(item["name"])),
    }


def read_library(path, limits=None):
    """Read UTF-8 JSON (optionally with BOM), rejecting duplicate keys."""
    try:
        # Distinguish parse errors from file access failures.
        with Path(path).open("rb") as source:
            data = source.read(MAX_INPUT_BYTES + 1)
        if len(data) > MAX_INPUT_BYTES:
            raise ProfileError("Soubor knihovny přesahuje 1 MiB.")
        document = json.loads(
            data.decode("utf-8-sig"),
            object_pairs_hook=_unique_pairs,
            parse_float=_reject_float,
            parse_constant=_reject_constant,
        )
    except (UnicodeError, json.JSONDecodeError, RecursionError) as error:
        raise ProfileError("Soubor neobsahuje platný UTF-8 JSON.") from error
    except ValueError as error:
        if isinstance(error, ProfileError):
            raise
        # The Python decoder rejects unreasonably long integer literals.
        raise ProfileError("Neplatná číselná hodnota JSON.") from error
    return validate_document(document, limits)


def canonical_text(document, limits=None):
    """Canonical spelling of a library independent of source key/list ordering."""
    normalized = validate_document(document, limits)
    return json.dumps(normalized, ensure_ascii=False, indent=2, allow_nan=False) + "\n"


def write_new_library(document, destination, limits=None):
    """Create a new UTF-8 JSON file without replacing an existing path."""
    data = canonical_text(document, limits)
    # Exclusive creation also rejects an existing symlink.
    with Path(destination).open("x", encoding="utf-8", newline="\n") as target:
        target.write(data)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Kontrola lokální knihovny profilů RidenLink.")
    commands = parser.add_subparsers(dest="command", required=True)
    check = commands.add_parser("check", help="Ověření vstupního souboru bez zápisu.")
    check.add_argument("source", type=Path)
    for command, help_text in (
        ("import", "Přenese knihovnu do nového normalizovaného souboru."),
        ("export", "Vytvoří nový normalizovaný přenosný soubor."),
    ):
        subparser = commands.add_parser(command, help=help_text)
        subparser.add_argument("source", type=Path)
        subparser.add_argument("destination", type=Path)

    for subparser in commands.choices.values():
        for field in ASSEMBLY_LIMIT_FIELDS:
            subparser.add_argument("--" + field.replace("_", "-"), type=int)

    args = parser.parse_args(argv)
    limits = {field: getattr(args, field) for field in ASSEMBLY_LIMIT_FIELDS if getattr(args, field) is not None}
    try:
        document = read_library(args.source, limits)
        if args.command != "check":
            write_new_library(document, args.destination, limits)
    except (OSError, ProfileError) as error:
        print(f"Chyba: {error}", file=sys.stderr)
        return 1
    print(f"Platná knihovna. Zátěže {len(document['loads'])}, profily {len(document['profiles'])}.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
