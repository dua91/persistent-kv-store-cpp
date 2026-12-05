import os
import subprocess
import tempfile
import unittest
from pathlib import Path

SOURCE_DIR = Path(__file__).resolve().parents[1]
BINARY = SOURCE_DIR / "database"


class KeyValueStoreTests(unittest.TestCase):
    def run_db(self, commands, cwd):
        return subprocess.run(
            [str(BINARY)],
            input=commands,
            text=True,
            capture_output=True,
            cwd=cwd,
            check=True,
        ).stdout.splitlines()

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.cwd = self.temp.name

    def tearDown(self):
        self.temp.cleanup()

    def test_set_get_and_restart(self):
        self.assertEqual(
            self.run_db("SET greeting Hello World\nGET greeting\nEXIT\n", self.cwd),
            ["OK", "Hello World"],
        )
        self.assertEqual(
            self.run_db("GET greeting\nEXIT\n", self.cwd),
            ["Hello World"],
        )

    def test_delete_and_exists(self):
        output = self.run_db(
            "SET color blue\nEXISTS color\nDEL color\nEXISTS color\nGET color\nEXIT\n",
            self.cwd,
        )
        self.assertEqual(output, ["OK", "1", "1", "0", "(nil)"])

    def test_multi_set_get(self):
        output = self.run_db(
            "MSET a one b two\nMGET a b missing\nEXIT\n", self.cwd
        )
        self.assertEqual(output, ["OK", "one", "two", "(nil)"])

    def test_hash_and_list(self):
        output = self.run_db(
            "HSET user name Ada Lovelace\nHGET user name\n"
            "RPUSH queue first\nLPUSH queue zero\nLRANGE queue 0 -1\nEXIT\n",
            self.cwd,
        )
        self.assertEqual(output, ["OK", "Ada Lovelace", "1", "2", "zero", "first"])

    def test_expiration_and_ttl(self):
        output = self.run_db(
            "SET short lived\nEXPIRE short 0\nGET short\nTTL short\nEXIT\n",
            self.cwd,
        )
        self.assertEqual(output, ["OK", "1", "(nil)", "-2"])

    def test_commit_and_flush(self):
        output = self.run_db(
            "BEGIN\nSET committed yes\nCOMMIT\nGET committed\n"
            "FLUSHDB\nGET committed\nEXIT\n",
            self.cwd,
        )
        self.assertEqual(output, ["OK", "OK", "OK", "yes", "OK", "(nil)"])

    def test_hash_and_list_persistence(self):
        first = self.run_db(
            "HSET profile name Ada Lovelace\nRPUSH tasks first item\n"
            "RPUSH tasks second item\nEXIT\n",
            self.cwd,
        )
        self.assertEqual(first, ["OK", "1", "2"])
        second = self.run_db(
            "HGET profile name\nLRANGE tasks 0 -1\nEXIT\n",
            self.cwd,
        )
        self.assertEqual(second, ["Ada Lovelace", "first item", "second item"])

    def test_counter_range_and_transaction(self):
        output = self.run_db(
            "SET count 4\nINCR count\nDECR count\n"
            "SET apple red\nSET banana yellow\nRANGE apple banana\n"
            "BEGIN\nSET temporary value\nABORT\nGET temporary\nEXIT\n",
            self.cwd,
        )
        self.assertEqual(
            output,
            ["OK", "5", "4", "OK", "OK", "apple red", "banana yellow",
             "OK", "OK", "OK", "(nil)"],
        )


if __name__ == "__main__":
    unittest.main()
