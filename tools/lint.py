"""Check source style and consistency between the build tables.

    python3 tools/lint.py [--format CLANG_FORMAT] FILE...

Pass source files and headers under src/ and sdk/. Use --format to check
C and C++ with clang-format. The table checks run even without files.
"""

import argparse
import re
import subprocess
from collections import Counter
from pathlib import Path
from typing import NamedTuple

import imagebld
import readonly
from config import ADDRESS, CONFIG, code_ranges, disc_ranges, fail, macros, recorded, rows, splits, symbols

# Consecutive // lines form one comment. A trailing comment belongs to its line.
PARTS = re.compile(r'^[ \t]*//[^\n]*(?:\n[ \t]*//[^\n]*)*|//[^\n]*|/\*.*?\*/|'
                   r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.M | re.S)
ASSEMBLY_COMMENT = re.compile(r';[^\n]*')
MULTILINE_DEFINE = re.compile(r'^[ \t]*(#)[ \t]*define\b(?:[^\n]*\\\n)+[^\n]*', re.M)
NUMBER = re.compile(r'\b(?:0[xX]([0-9a-fA-F]+)|([1-9][0-9]*))[uUlL]*\b')
WORD = re.compile(r'[A-Za-z_][A-Za-z0-9_]*')
PLACEHOLDER = re.compile(r'(?:fun|dat|unread|unk|pad)_[0-9a-f]+')
PLACEHOLDER_TAKEN = re.compile(r'(?:W?TEXT|VALUE)_[0-9]+(?:_LENGTH)?')
ADDRESS_PART = re.compile(r'(?=[0-9a-f]*[0-9])[0-9a-f]{5,}')
KINDS = {'hack': ('implicit', 'type', 'redundant', 'spelling', 'link'),
         'bug': ('memory', 'uninitialized', 'logic', 'arithmetic', 'mismatched-call'),
         'asm': ('opcode', 'operand', 'abi', 'name', 'open')}
TAG = re.compile(r'@(hack|bug|asm)\b(.*)')
REGISTER = re.compile(r'\b(?:e[abcd]x|e[sd]i|e[sb]p|xmm[0-7]|st\([0-7]\))\b')
MARK = re.compile(r'@(?:address|called|data)\b')
INCLUDE = re.compile(r'^[ \t]*(#)[ \t]*include[ \t]*([<"])([^>"]+)[>"]', re.M)
FORMAT_CHANGE = re.compile(r'^(.+?):([0-9]+):[0-9]+: (?:warning|error): code should be clang-formatted[^\n]*'
                           r'(?:\n[^\n]*\n[ \t]*\^~*)?', re.M)
MATCHING = re.compile(
    r'\bnon-?matching\b|\bbyte[- ]for[- ]byte\b'
    r'|\bmatch(?:es|ed|ing)?\b[^.;]{0,30}\b(?:original|retail|target|binary|image|bytes|the game\'s code)\b'
    r'|\b(?:original|retail|target|binary|image|the game\'s code)\b[^.;]{0,30}\bmatch(?:es|ed|ing)?\b'
    r'|\b(?:does not|doesn\'t|did not|didn\'t|won\'t|would not|wouldn\'t|to make it|until it) match(?:es)?\s*(?:[.;:,)]|$)'
    r'|\b[0-9]+ (?:more |fewer |other )?(?:lines?|bytes?|instructions?)\b[^.;]{0,40}\bdiffer'
    r'|\bdiffer(?:s|ing)?\b[^.;]{0,40}\b[0-9]+ (?:lines?|bytes?|instructions?)\b'
    r'|[(,] ?[0-9]+ lines?\)?\.?\s*$'
    r'|\bbatch(?:es)?\b|\bround [0-9]+\b'
    r'|\b[\w/.-]+\.py\b|\b(?:objdiff|decomp\.me|permuter|m2c|ghidra|xecomp)\b'
    r'|\b(?:19|20)[0-9]{2}-[0-9]{2}-[0-9]{2}\b'
    r'|\b(?:Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec)[a-z]* [0-9]{1,2}(?:st|nd|rd|th)?\b', re.I | re.M)
WIDTH = 80
# Check common words only. Names, registers and instructions keep their case.
ORDINARY = frozenset("""
a about above across after again against all also although always an and any are around as at back because
before behind below between both but by called calls can cannot check checks clear clears compare compares
copies copy could count counts create creates do does done draw draws during each either else end ends even
every except fill fills find finds first for free frees from get gets give gives go goes had has have here how
however if in init initialize initializes instead into is it its just keep keeps last later load loads look
looks make makes many may more most move moves must never new next no none not note nothing now of on once one
only or other otherwise our out over read reads release releases remove removes reset resets return returns
run runs same save saves see set sets should since so some start starts step steps still stop stops store
stores such take takes test tests than that the their then there these they this those though three through
to two under unless until up update updates use used uses was we were what when where whether which while
who why will with within without write writes yes you zero
""".split())


class Comment(NamedTuple):
    """Offsets in words are relative to start, including on continuation lines."""

    start: int
    words: str


class File(NamedTuple):
    """Both views preserve source offsets. The code view masks comments and
    literals. The words view masks only literals.
    """

    path: str
    text: str
    comments: list
    code: str
    words: str

    def line(self, offset):
        return self.text.count('\n', 0, offset) + 1


def read(path, text):
    comments = []
    code, words = list(text), list(text)
    for part in (ASSEMBLY_COMMENT if path.endswith('.asm') else PARTS).finditer(text):
        body = part.group().lstrip()
        comment = body.startswith(('/*', '//', ';'))
        if comment:
            if body.startswith('//'):
                said = re.sub(r'^([ \t]*)//', r'\1  ', body, flags=re.M)
            elif body.startswith('/*'):
                said = '  ' + body[2:-2]
            else:
                said = ' ' + body[1:]
            comments.append(Comment(part.end() - len(body), said))
        for at in range(part.start(), part.end()):
            if text[at] != '\n':
                code[at] = ' '
                if not comment:
                    words[at] = ' '
    return File(path, text, comments, ''.join(code), ''.join(words))


def slashes(file, tree):
    # The preprocessor splices lines before it removes // comments.
    # Only a continued #define can use a block comment.
    defines = [m.span() for m in MULTILINE_DEFINE.finditer(file.text) if file.code[m.start(1)] == '#']
    for comment in file.comments:
        if file.text.startswith('/*', comment.start):
            if not any(start <= comment.start < end for start, end in defines):
                yield file.line(comment.start), 'use // outside multiline macros'
        elif file.text.startswith('//', comment.start):
            for splice in re.finditer(r'\\[ \t]*$', comment.words, re.M):
                yield file.line(comment.start + splice.start()), 'a trailing backslash comments out the next line'


def opening(file, tree):
    for comment in file.comments:
        text = comment.words.lstrip(' \t\n*`("\'')
        word = text.split(maxsplit=1)
        if not word or not word[0][0].isupper():
            continue
        word = word[0].rstrip('`\'",.:;)')
        if word.lower() in ORDINARY:
            start = comment.start + len(comment.words) - len(text)
            yield file.line(start), f'start the comment with {word.lower()}'


def period(file, tree):
    for comment in file.comments:
        words = comment.words.rstrip()
        if words.endswith('.') and not words.endswith('..'):
            yield file.line(comment.start + len(words) - 1), 'omit the final period'


def matching(file, tree):
    for comment in file.comments:
        for said in MATCHING.finditer(comment.words):
            yield file.line(comment.start + said.start()), f'leave matching history out of comments: "{said[0].strip()}"'


def width(file, tree):
    lines = file.text.split('\n')
    seen = set()
    for comment in file.comments:
        first = file.line(comment.start)
        for number in range(first, first + comment.words.count('\n') + 1):
            if number not in seen and len(lines[number - 1]) > WIDTH:
                seen.add(number)
                yield number, f'line with comment spans {len(lines[number - 1])} columns (limit {WIDTH})'


def addresses(file, tree):
    # Page-aligned values often double as sizes or masks.
    for number in NUMBER.finditer(file.text):
        value = int(number[1], 16) if number[1] else int(number[2])
        if value in tree.addresses and value % 0x1000:
            yield file.line(number.start()), f'{number.group()} is an address in config/symbols.txt'


def marks(file, tree):
    for comment in file.comments:
        for mark in MARK.finditer(comment.words):
            yield file.line(comment.start + mark.start()), f'{mark.group()} belongs in the config/ tables'


def names(file, tree):
    seen = set()
    for word in WORD.finditer(file.words):
        name = word[0]
        if PLACEHOLDER.fullmatch(name) or not any(ADDRESS_PART.fullmatch(part) for part in name.split('_')):
            continue
        line = file.line(word.start())
        if (name, line) not in seen:
            seen.add((name, line))
            yield line, f'{name}: only fun_, dat_, unread_, unk_ and pad_ placeholders may contain addresses'


# A strike, a move list and an action can share the same ID. Check the
# operand that names the action, including nested move lookups.
FIELD = (r'\b(?:action|action_next|action_before|action_last|dealt_action|scene_wait_action|stance|'
         r'blow_stance_rule|position_mode|previous_action(?:_next)?\s*\[[^;\]{}]*\])(?!\w)')
CALL = r'\((?:[^();{}]|\([^();{}]*\))*\)'
ARGUMENT = rf'(?:[^,();{{}}]|{CALL})+,'
OWNER = rf'(?:\b\w+\s*(?:(?:\[[^\];{{}}]*\]|{CALL})\s*)?(?:->|\.)\s*)*'
LOOKUP = rf'\b(?:unit_move_action|blow_stance)\s*{CALL}'
FIRST_ARG = (r'\b(?:player_(?:keyed|move)_rumble|ACTION_(?:IS_(?:TALLIED_)?PARRY|'
             r'COLUMN_ALONG_HEADING_UP|EMPTIES_HEALTH))')
SELECTOR = rf'(?:{OWNER}{FIELD}|{LOOKUP})'
OPERAND = rf'(?:{SELECTOR}|(?<!\w)\(\s*{SELECTOR}\s*\))'
INTEGER = r'(?:0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*\b(?!\.)'
VALUE = rf'(?P<paren>\(\s*)?(?P<value>{INTEGER}|[A-Z_]\w*)(?(paren)\s*\))'
SELECTOR_USE = re.compile(
    rf'(?:{OPERAND}\s*(?:==|!=|=(?!=))|{FIRST_ARG}\s*\(|'
    rf'\bunit_action_is_not\s*\({ARGUMENT}|\bunit_action_listed\s*\({ARGUMENT}{ARGUMENT})\s*{VALUE}')
REVERSED_TEST = re.compile(rf'(?<![.\w]){VALUE}\s*(?:==|!=)\s*{OPERAND}')
ACTION_ALIAS = re.compile(
    r'^[ \t]*#[ \t]*define[ \t]+(ACTION_(?:0[xX][\da-fA-F]+|\d[\da-fA-F]*|[a-fA-F][\da-fA-F]))\b', re.M)
LOCAL_ID = re.compile(rf'^[ \t]*#[ \t]*define[ \t]+([A-Z_]\w*)[ \t]+\(?{INTEGER}\)?[ \t]*$', re.M)
SWITCH = re.compile(rf'\bswitch\s*\(([^;{{}}]*)\)\s*\{{|[{{}}]|\bcase\s+{VALUE}\s*:')
HAS_SELECTOR = re.compile(rf'{FIELD}|{LOOKUP}|{FIRST_ARG}|\b(?:unit_action_(?:is_not|listed)|ACTION_)')


def selector_values(code):
    for pattern in (SELECTOR_USE, REVERSED_TEST):
        for use in pattern.finditer(code):
            yield use.start('value'), use['value'], 'selector'

    if 'switch' not in code:
        return
    # A case belongs to the nearest switch, even inside an ordinary block.
    selected = [False]
    for token in SWITCH.finditer(code):
        if token[1] is not None:
            selected.append(bool(re.fullmatch(OPERAND, token[1].strip())))
        elif token[0] == '{':
            selected.append(selected[-1])
        elif token[0] == '}':
            if len(selected) > 1:
                selected.pop()
        elif selected[-1]:
            yield token.start('value'), token['value'], 'case'


def selectors(file, tree):
    if not file.path.startswith('src/') or file.path.endswith('.asm'):
        return
    if not HAS_SELECTOR.search(file.code):
        return

    aliases = {alias[1]: alias.start(1) for alias in ACTION_ALIAS.finditer(file.code)}
    local = {m[1]: m.start(1) for m in LOCAL_ID.finditer(file.code)
             if file.path.endswith(('.cpp', '.c')) and 'ACTION' in m[1].split('_')}
    for offset, value, kind in selector_values(file.code):
        if value[0].isdigit():
            yield file.line(offset), f'use a named {kind} for {value}'
        elif value in local:
            aliases[value] = local[value]
    for name, offset in aliases.items():
        yield file.line(offset), f'use the action from character/actions.h instead of {name}'


def taken(file, tree):
    declared = tree.taken.get(file.path)
    if not declared:
        return
    offsets = {}
    for word in WORD.finditer(file.code):
        offsets.setdefault(word[0], word.start())
    for name, text in declared:
        if name not in offsets:
            yield 1, f'unused macro {name} in config/data.txt'
        elif PLACEHOLDER_TAKEN.fullmatch(name):
            yield file.line(offsets[name]), f'{name}: give this macro a descriptive name'
        elif text and not name.endswith('_TEXT'):
            yield file.line(offsets[name]), f'{name}: a string macro must end in _TEXT'


def tags(file, tree):
    for comment in file.comments:
        for tag in TAG.finditer(comment.words):
            line = file.line(comment.start + tag.start())
            kind, said = tag[1], tag[2]
            form = re.match(r' ([a-z-]+): \S', said)
            if not form or form[1] not in KINDS[kind]:
                yield line, f'@{kind} needs a kind and a colon: @{kind} <{"|".join(KINDS[kind])}>: <text>'
            elif kind == 'hack':
                # Stacked tags share a comment. Only @hack forbids register names.
                text = comment.words[tag.start(2):].partition('@')[0]
                named = REGISTER.search(text)
                if named:
                    yield line, f'omit register {named[0]} from @hack'


def includes(file, tree):
    # Reordering headers within a group can change the generated code.
    found = [(found[2] == '"', found[3], found.start(1)) for found in INCLUDE.finditer(file.text)
             if file.code[found.start(1)] == '#' and not found[3].endswith('.inc')]
    for before, after in zip(found, found[1:]):
        if before[0] and not after[0]:
            yield file.line(after[2]), f'include <{after[1]}> before "{before[1]}"'


def formatted(files, program):
    """Report each source line once, even if several columns need changes."""
    for at in range(0, len(files), 200):
        try:
            result = subprocess.run([program, '--dry-run', '--Werror', *files[at:at + 200]],
                                    capture_output=True, text=True)
        except OSError as error:
            fail(f'{program}: {error.strerror}')
        changed = dict.fromkeys((m[1], int(m[2])) for m in FORMAT_CHANGE.finditer(result.stderr))
        # A style violation and a configuration error both exit with status 1.
        if result.returncode and (result.returncode != 1 or not changed or
                                  FORMAT_CHANGE.sub('', result.stderr).strip() or result.stdout.strip()):
            fail(f'{program} exited with status {result.returncode}', result.stderr, result.stdout)
        yield from changed


class Tree(NamedTuple):
    """Symbol addresses and each source's (macro, is_string) pairs."""

    addresses: set
    taken: dict = {}


RULES = {'slashes': slashes, 'opening': opening, 'period': period, 'matching': matching, 'width': width,
         'addresses': addresses, 'marks': marks, 'names': names, 'selectors': selectors,
         'taken': taken, 'tags': tags, 'includes': includes}


def problems(path, text, tree):
    file = read(path, text)
    found = [(line, rule, said) for rule, check in RULES.items() for line, said in check(file, tree)]
    return sorted(found)


def tables():
    try:
        symbols()
        listed = splits()
        found = [f'{row.where}: {row.source} isn\'t in config/splits.txt' for row in macros() if row.source not in listed]
        baseline = recorded()
        code_ranges()
        disc_ranges()
        if not list(readonly.real_layout()):
            found.append('config/reals.txt: empty floating-point layout')
        imagebld.settings()
    except SystemExit as said:
        return [line.split(': ', 1)[1] for line in str(said).splitlines()]
    sources = {str(path) for root in ('src', 'sdk') for path in Path(root).rglob('*')
               if path.suffix in ('.c', '.cpp', '.asm', '.def') and path.is_file()}
    found.extend(f'config/splits.txt: missing source {source}' for source in sorted(listed.keys() - sources))
    found.extend(f'config/splits.txt: unlisted source {source}' for source in sorted(sources - listed.keys()))
    expected = {source for source, ranges in listed.items() if ranges}
    found.extend(f'config/stub.txt: missing digest for {source}' for source in sorted(expected - baseline.keys()))
    found.extend(f'{baseline[source][1]}: no ranges for {source}' for source in sorted(baseline.keys() - expected))
    return found


def named():
    found = {}
    try:
        for row in macros():
            found.setdefault(row.source, []).append((row.name, row.kind in ('text', 'wide')))
    except SystemExit:
        # tables() reports the parse error.
        return {}
    return found


def placed():
    """Collect valid addresses even if another row fails to parse."""
    return {int(row[0], 16) for _, row, _ in rows(CONFIG / 'symbols.txt') if ADDRESS.fullmatch(row[0])}


def main():
    parser = argparse.ArgumentParser(usage=__doc__.split('\n\n')[1].strip())
    parser.add_argument('--format')
    parser.add_argument('files', nargs='*')
    arguments = parser.parse_args()
    tree = Tree(placed(), named())
    counted = Counter()
    for path in arguments.files:
        for line, rule, said in problems(path, Path(path).read_text('latin-1'), tree):
            print(f'{path}:{line}: {rule}: {said}')
            counted[rule] += 1
    if arguments.format:
        for path, line in formatted([path for path in arguments.files if not path.endswith('.asm')], arguments.format):
            print(f'{path}:{line}: format: run make format')
            counted['format'] += 1
    for line in tables():
        print(f'{line.split(": ", 1)[0]}: tables: {line.split(": ", 1)[1]}')
        counted['tables'] += 1
    if counted:
        width_ = max(len(f'{count:,}') for count in counted.values())
        print(f'lint: {sum(counted.values()):,} problems in {len(arguments.files):,} files, by rule:')
        for rule in [*RULES, 'format', 'tables']:
            if counted[rule]:
                print(f'  {counted[rule]:>{width_},}  {rule}')
        raise SystemExit(1)


if __name__ == '__main__':
    main()
