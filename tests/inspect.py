"""Exercise the installed command with the independent STD-FIELD-001 vector."""
from pathlib import Path
import hashlib
import subprocess
import sys
import tempfile


def main():
    fixture = Path(__file__).parent / "fixtures" / "standard-field.hex"
    data = bytes.fromhex(fixture.read_text())
    assert hashlib.sha256(data).hexdigest() == (
        "d54a8ea1de85d91fef4804d33976f8bd24c282dc85f999c29ead806919eafce7"
    )
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "sample.ddm"
        path.write_bytes(data)

        def run(*args):
            return subprocess.run([sys.argv[1], *map(str, args)], capture_output=True, text=True)

        valid = run("validate", path)
        assert valid.returncode == 0 and valid.stdout == "Valid StandardDDM field root\n", valid
        field = run("field", path, 2)
        assert field.returncode == 0 and field.stdout == "UINT 1 bytes 14\n", field
        assert run("field", path, 4).returncode == 3
        assert run("field", path, -1).returncode == 2
        path.write_bytes(data[:-1])
        assert run("field", path, 1).returncode == 0
        broken = run("validate", path)
        assert broken.returncode == 1 and "truncated_input at byte 57" in broken.stderr, broken


if __name__ == "__main__":
    main()
