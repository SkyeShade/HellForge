"""Feed the actual Browse category declarations to the native target fixture."""
from pathlib import Path
import re
import sys

source = (Path(sys.argv[1]) / "src/HellForge.Core/EditorCatalog.cs").read_text()
decl = re.search(r"\bCategories\s*=\s*\[(.*?)\];", source, re.S)
assert decl, "EditorCatalog.Categories not found"
categories = re.findall(r'\("([a-z]+)"\s*,', decl[1])
assert categories and len(categories) == len(set(categories)), "missing or duplicated Browse category"
Path(sys.argv[2]).write_text("\n".join(f'"{item}",' for item in categories) + "\n")
print(f"Generated {len(categories)} Browse categories from EditorCatalog.Categories")
