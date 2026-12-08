import sys
import json
from pathlib import Path
from sync_engine import SyncEngine

ROOT = Path(__file__).resolve().parent.parent


def main():
    if len(sys.argv) < 3 or sys.argv[1] != "sync":
        print("Hydro Foundation v0.1")
        print("Usage: python src/hydro.py sync <file.hydro>")
        return 2

    engine = SyncEngine(ROOT)
    result = engine.sync(sys.argv[2])
    engine.report(result)

    report_path = ROOT / "Report.txt"
    report_path.write_text(
        json.dumps(result, indent=2, ensure_ascii=False),
        encoding="utf-8"
    )
    print("\nReport saved:", report_path)
    return 0 if result["success"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
