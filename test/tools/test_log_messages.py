"""Every ASTRO_LOG/ASTRO_LOG_CODE message text in src/c must be unique.

Debug builds log without the file name and line (src/c/logging.h), so the text alone has to
identify the call site.
"""
from collections import defaultdict
from pathlib import Path
import re
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "src" / "c"
CALL = re.compile(r"\bASTRO_LOG(_CODE)?\s*\(")
STRING = re.compile(r'"(?:[^"\\\n]|\\.)*"')


def arguments(text, start):
    """The top-level arguments of the call whose '(' is at text[start - 1]."""
    depth, current, result, index = 0, [], [], start
    while index < len(text):
        char = text[index]
        if char == '"':
            literal = STRING.match(text, index)
            current.append(literal.group(0))
            index = literal.end()
            continue
        if char == "'":
            end = text.index("'", index + 1 + (text[index + 1] == "\\"))
            current.append(text[index:end + 1])
            index = end + 1
            continue
        if char in "([{":
            depth += 1
        elif char in ")]}":
            if depth == 0:
                result.append("".join(current).strip())
                return result
            depth -= 1
        elif char == "," and depth == 0:
            result.append("".join(current).strip())
            current = []
            index += 1
            continue
        current.append(char)
        index += 1
    raise ValueError("unterminated call")


def message(argument):
    """The message text of a format argument: its literals joined, other tokens kept as written."""
    parts = []
    for token in re.findall(r'"(?:[^"\\\n]|\\.)*"|#\s*\w+|\S+', argument):
        parts.append(token[1:-1] if token.startswith('"') else "{" + token + "}")
    return "".join(parts)


def log_messages(root=SOURCE):
    """{message text: [file:line, ...]} for every ASTRO_LOG and ASTRO_LOG_CODE call."""
    found = defaultdict(list)
    for path in sorted(root.rglob("*.[ch]")):
        if path.name == "logging.h":
            continue
        text = path.read_text(encoding="utf-8")
        for match in CALL.finditer(text):
            args = arguments(text, match.end())
            if len(args) < 2:
                raise AssertionError(f"{path}: ASTRO_LOG call without a message")
            if not args[1].lstrip().startswith('"'):
                raise AssertionError(f"{path}: ASTRO_LOG message must start with a literal")
            text_ = message(args[1]) + (": %d" if match.group(1) else "")
            line = text.count("\n", 0, match.start()) + 1
            found[text_].append(f"{path.relative_to(root)}:{line}")
    return found


class LogMessageTests(unittest.TestCase):
    def test_messages_are_unique(self):
        found = log_messages()
        self.assertGreater(len(found), 40)
        duplicates = {text: sites for text, sites in found.items() if len(sites) > 1}
        self.assertEqual(duplicates, {}, "ASTRO_LOG message texts must be unique")

    def test_scanner_finds_duplicates_and_code_messages(self):
        with tempfile.TemporaryDirectory() as directory:
            Path(directory, "a.c").write_text(
                'ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Could not %s", f(a, b));\n'
                'ASTRO_LOG_CODE(APP_LOG_LEVEL_ERROR, "Failed", code);\n'
                'ASTRO_LOG(APP_LOG_LEVEL_WARNING, "Fail" "ed: %d", code);\n'
                'ASTRO_LOG(APP_LOG_LEVEL_ERROR, "Invalid " #KEY ": %ld", (long)value);\n')
            found = log_messages(Path(directory))
        self.assertEqual(sorted(found), ["Could not %s", "Failed: %d", "Invalid {#KEY}: %ld"])
        self.assertEqual(len(found["Failed: %d"]), 2)


if __name__ == "__main__":
    unittest.main()
