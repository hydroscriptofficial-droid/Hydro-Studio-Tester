from pathlib import Path
import json
import re

ROOT = Path(__file__).resolve().parent.parent
REGISTRY = ROOT / "runtime" / "registry.json"

PACKAGE_RE = re.compile(
    r'^\s*import\s+pkg(?:\s+official)?\s+"([^"]+)"\s*$'
)
IMP_RE = re.compile(r'^\s*imp\s+"([^"]+)"\s*$')


class SyncEngine:
    def __init__(self, root=ROOT):
        self.root = Path(root).resolve()
        self.errors = []
        self.warnings = []
        self.graph = {}
        self.states = {}
        self.visited = set()
        self.registry = self._load_registry()

    def _load_registry(self):
        if not REGISTRY.exists():
            return {"installed_runtimes": {}}
        try:
            return json.loads(REGISTRY.read_text(encoding="utf-8"))
        except Exception:
            return {"installed_runtimes": {}}

    def _error(self, file, line, message):
        self.errors.append({
            "file": str(file),
            "line": line,
            "message": message
        })

    def _runtime_available(self, path):
        ext = path.suffix.lower()
        if ext == ".hydro":
            return True

        installed = self.registry.get("installed_runtimes", {})
        return ext in installed.get("extensions", [])

    def _scan(self, file):
        file = Path(file).resolve()

        if file in self.visited:
            return
        self.visited.add(file)

        if not file.is_file():
            self._error(file, 0, "Imported file not found")
            return

        self.states[file] = "loading"
        lines = file.read_text(encoding="utf-8").splitlines()

        imports = []
        seen_imports = set()
        seen_packages = set()
        code_started = False

        for number, raw in enumerate(lines, 1):
            line = raw.strip()

            if not line or line.startswith("#"):
                continue

            package = PACKAGE_RE.match(raw)
            imp = IMP_RE.match(raw)

            if package:
                if code_started:
                    self._error(
                        file, number,
                        "Package imports must be at the top of the file"
                    )

                spec = package.group(1)
                base_name = spec.split("(", 1)[0].strip()

                if base_name in seen_packages:
                    self._error(
                        file, number,
                        f"Duplicate package import: {base_name}"
                    )
                else:
                    seen_packages.add(base_name)

                if "(" in spec and not spec.endswith(")"):
                    self._error(file, number, "Invalid package instance syntax")

                if not spec:
                    self._error(file, number, "Empty package name")

                continue

            if line.startswith("import pkg"):
                if code_started:
                    self._error(
                        file, number,
                        "Package imports must be at the top of the file"
                    )
                else:
                    self._error(
                        file, number,
                        "Invalid package import syntax"
                    )
                continue

            if imp:
                target = Path(imp.group(1))
                if not target.is_absolute():
                    target = file.parent / target
                target = target.resolve()

                if target in seen_imports:
                    self._error(
                        file, number,
                        f"Duplicate file import: {target.name}"
                    )
                    continue

                seen_imports.add(target)
                imports.append((target, number))
                continue

            if line.startswith("imp "):
                self._error(file, number, "Invalid imp syntax")
                continue

            code_started = True

        self.graph[str(file)] = [str(x[0]) for x in imports]

        for target, line_number in imports:
            if not target.exists():
                self._error(
                    file, line_number,
                    f"Imported file not found: {target}"
                )
                continue

            if not self._runtime_available(target):
                self._error(
                    file, line_number,
                    f"Runtime not installed for {target.suffix} files"
                )
                continue

            self._scan(target)

        self.states[file] = "loaded"

    def sync(self, entry):
        entry = Path(entry)
        if not entry.is_absolute():
            entry = self.root / entry
        entry = entry.resolve()

        self.errors.clear()
        self.warnings.clear()
        self.graph.clear()
        self.states.clear()
        self.visited.clear()

        self._scan(entry)

        return {
            "success": len(self.errors) == 0,
            "entry": str(entry),
            "files_scanned": len(self.visited),
            "errors": self.errors,
            "warnings": self.warnings,
            "import_graph": self.graph
        }

    def report(self, result):
        print("HYDRO SYNC ENGINE")
        print("=================")
        print("Entry:", result["entry"])
        print("Files scanned:", result["files_scanned"])
        print("")

        if result["errors"]:
            print("[SYNC ERROR]")
            for error in result["errors"]:
                print(
                    f'{error["file"]}:{error["line"]}: '
                    f'{error["message"]}'
                )
            print("\nExecution blocked.")
        else:
            print("[SYNC SUCCESS]")
            print("No blocking import errors.")
            print("Execution is not implemented yet.")

        print("\n[IMPORT GRAPH]")
        for source, targets in result["import_graph"].items():
            print(source)
            for target in targets:
                print("  ->", target)

        return result["success"]
