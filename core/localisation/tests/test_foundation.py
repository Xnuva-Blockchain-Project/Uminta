import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class LocalisationFoundationTests(unittest.TestCase):

    def setUp(self):
        self.identity = json.loads(
            (ROOT / "identity/uminta.json").read_text()
        )

        self.schema = json.loads(
            (ROOT / "schema/identity-v1.json").read_text()
        )

        self.mapping = json.loads(
            (
                ROOT / "migration/"
                "uminta-gui-source-keys.json"
            ).read_text()
        )

    def test_required_identity_fields(self):
        self.assertEqual(
            set(self.identity),
            set(self.schema["required"])
        )

    def test_schema_version(self):
        self.assertEqual(
            self.identity["schema_version"], 1
        )

    def test_coin_identity(self):
        self.assertEqual(
            self.identity["project_name"], "Uminta"
        )
        self.assertEqual(
            self.identity["ticker"], "UMTA"
        )

    def test_denomination_labels(self):
        self.assertEqual(
            self.identity["base_unit_singular"],
            "Prince"
        )
        self.assertEqual(
            self.identity["base_unit_plural"],
            "Princes"
        )

    def test_english_fallback(self):
        self.assertEqual(
            self.identity["fallback_language"], "en"
        )

    def test_executable_inventory(self):
        expected = {
            "uminta",
            "umintad",
            "uminta-cli",
            "uminta-qt",
            "uminta-wallet",
            "uminta-tx",
            "uminta-util"
        }

        self.assertEqual(
            set(self.identity["executables"].values()),
            expected
        )

    def test_migration_inventory(self):
        self.assertEqual(len(self.mapping), 15)

    def test_shared_template_source_inventory(self):
        import xml.etree.ElementTree as ET
        module = ROOT.parents[1] / "modules/localisation"
        templates = json.loads((module / "migration/common-templates-v2.json").read_text())
        values = dict(self.identity)
        values.update({f"executable_{k}": v for k, v in self.identity["executables"].items()})
        root = ET.parse(ROOT / "source-inventory.ts").getroot()
        active = {(c.findtext("name"), msg.findtext("source"))
                  for c in root.findall("context") for msg in c.findall("message")}
        for item in templates:
            with self.subTest(context=item["context"], source=item["old"]):
                target = re.sub(r"\{\{([a-z_]+)\}\}", lambda m: values[m.group(1)], item["template"])
                self.assertIn((item["context"], target), active)
                self.assertNotIn((item["context"], item["old"]), active)

    def test_unique_migration_keys(self):
        keys = [
            (item["context"], item["old"])
            for item in self.mapping
        ]

        self.assertEqual(len(keys), len(set(keys)))

    def test_migration_placeholders(self):
        pattern = r"%(?:L?\d+|Ln|n)"

        for item in self.mapping:
            with self.subTest(context=item["context"]):
                self.assertEqual(
                    sorted(re.findall(
                        pattern, item["old"]
                    )),
                    sorted(re.findall(
                        pattern, item["new"]
                    ))
                )

    def test_migration_changes_are_nonempty(self):
        for item in self.mapping:
            self.assertTrue(item["context"])
            self.assertTrue(item["old"])
            self.assertTrue(item["new"])

            self.assertNotEqual(
                item["old"], item["new"]
            )

    def test_inherited_catalogues_retained(self):
        locale = ROOT.parent / "src/qt/locale"

        self.assertEqual(
            len(list(locale.glob("*.ts"))),
            100
        )


if __name__ == "__main__":
    unittest.main()
