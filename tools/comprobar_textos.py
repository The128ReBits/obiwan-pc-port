"""Verify the five localization columns and their formatting arguments."""

import ast
from pathlib import Path
import re
import sys


TOOLS = Path(__file__).resolve().parent
LANGUAGES = ('es', 'en', 'fr', 'de', 'it')
PRINTF = re.compile(
    r'%%|%(?:\d+\$)?[-+ #0\']*(?:\*(?:\d+\$)?|\d+)?'
    r'(?:\.(?:\*(?:\d+\$)?|\d*))?(?:I64|I32|hh|ll|[hljztLIw])?'
    r'[diouxXfFeEgGaAcCsSpnZ]'
)
C_TOKEN = re.compile(
    r'(?P<comment>//[^\n]*|/\*[\s\S]*?\*/)|'
    r'(?P<string>(?:u8|[LuU])?"(?:\\.|[^"\\\n])*")|'
    r"(?P<char>(?:[LuU])?'(?:\\.|[^'\\\n])*')|"
    r'(?P<id>[A-Za-z_]\w*)|(?P<punct>\S)'
)


def c_tokens(text):
    return [token for token in C_TOKEN.finditer(text) if token.lastgroup != 'comment']


def c_string(tokens, macros):
    parts = []
    for token in tokens:
        value = token.group()
        if token.lastgroup == 'string':
            parts.append(ast.literal_eval(value[value.index('"'):]))
        elif value in macros:
            parts.append(macros[value])
        else:
            raise ValueError(f'expected a string literal, found {value!r}')
    return ''.join(parts)


def c_calls(source, name):
    # Ignore the function-like macro definition itself in setup_obiwan.c.
    source = re.sub(rf'(?m)^([ \t]*#[ \t]*define[ \t]+){name}(?=\()', r'\1_', source)
    tokens = c_tokens(source)
    for i, token in enumerate(tokens[:-1]):
        if token.group() != name or tokens[i + 1].group() != '(':
            continue
        line = source.count('\n', 0, token.start()) + 1
        columns = [[]]
        for item in tokens[i + 2:]:
            value = item.group()
            if value == ')':
                yield line, columns
                break
            if value == ',':
                columns.append([])
            else:
                columns[-1].append(item)
        else:
            raise ValueError(f'line {line}: unterminated {name} call')


def printf_fields(text):
    return tuple(('printf', match.group()) for match in PRINTF.finditer(text))


def check_columns(columns):
    if len(columns) != len(LANGUAGES):
        raise ValueError(f'expected {len(LANGUAGES)} language columns, found {len(columns)}')
    for language, fields in zip(LANGUAGES[1:], columns[1:]):
        if fields != columns[0]:
            raise ValueError(f'es has {columns[0]}, but {language} has {fields}')


def check_c(path, name, has_identifier=False):
    source = path.read_text(encoding='utf-8')
    macros = {}
    for key, value in re.findall(r'(?m)^#define[ \t]+(\w+)[ \t]+([^\n]+)', source):
        tokens = c_tokens(value)
        if tokens and all(token.lastgroup == 'string' for token in tokens):
            macros[key] = c_string(tokens, {})
    if has_identifier:
        codes = re.search(r'(?m)^#define[ \t]+TX_IDIOMAS[ \t]+([^\n]+)', source)
        if not codes or tuple(re.findall(r'"([^"]+)"', codes[1])) != LANGUAGES:
            raise ValueError(f'{path.name}: TX_IDIOMAS must specify {LANGUAGES}')

    count = 0
    for line, args in c_calls(source, name):
        count += 1
        try:
            if has_identifier:
                identifier = args.pop(0)
                if len(identifier) != 1 or identifier[0].lastgroup != 'id':
                    raise ValueError('expected a TX identifier before the language columns')
            columns = [c_string(arg, macros) for arg in args]
            if not all(columns):
                raise ValueError('empty language column')
            check_columns([printf_fields(column) for column in columns])
        except ValueError as error:
            raise ValueError(f'{path.name}:{line}: {name}: {error}') from error
    if not count:
        raise ValueError(f'{path.name}: no {name} rows found')
    return count


def setting_texts(source):
    """(key, texts) for every row of aj_defs, with its row macros expanded."""
    source = source.replace('\r\n', '\n').replace('\\\n', ' ')
    body = source[source.index('aj_defs[] = {'):]
    body = body[body.index('{') + 1:body.index('\n};')]
    macros = {}
    for name, params, value in re.findall(r'(?m)^#define[ \t]+(AJ_\w+)\(([^)]*)\)([^\n]*)', body):
        macros[name] = ([param.strip() for param in params.split(',')], c_tokens(value))
    body = re.sub(r'(?m)^#[^\n]*', '', body)

    def split(tokens):
        fields, depth = [[]], 0
        for token in tokens:
            depth += (token.group() == '(') - (token.group() == ')')
            if token.group() == ',' and not depth:
                fields.append([])
            else:
                fields[-1].append(token)
        return fields

    def rows(tokens):
        i = 0
        while i < len(tokens):
            opener = tokens[i].group()
            macro = macros.get(opener)
            if macro:
                i += 1
            elif opener != '{':
                i += 1
                continue
            close = ')' if macro else '}'
            depth, end = 1, i + 1
            while depth:
                depth += (tokens[end].group() == tokens[i].group()) - (tokens[end].group() == close)
                end += 1
            fields = split(tokens[i + 1:end - 1])
            if macro:
                arguments = dict(zip(macro[0], fields))
                expanded = [item for token in macro[1] for item in arguments.get(token.group(), [token])]
                yield from rows(expanded)
            else:
                yield fields
            i = end

    def text(field):
        return ''.join(ast.literal_eval(token.group()) for token in field if token.lastgroup == 'string')

    for row in rows(c_tokens(body)):
        yield text(row[1]), [text(row[i]) for i in (9, 10, 11, 12, 13, 14)]


def check_settings():
    path = TOOLS / 'configurador_obiwan_ajustes_tr.h'
    known = {}
    for line, args in c_calls(path.read_text(encoding='utf-8'), 'TR'):
        columns = [c_string(arg, {}) for arg in args]
        if len(columns) != 4 or not all(columns):
            raise ValueError(f'{path.name}:{line}: expected en, fr, de and it')
        if columns[0] in known:
            raise ValueError(f'{path.name}:{line}: repeated text {columns[0]!r}')
        known[columns[0]] = columns
    program = (TOOLS / 'configurador_obiwan.c').read_text(encoding='utf-8')
    own = set(re.findall(r'\{ "(\w+)", T_AJ_', program))
    used, count = set(), 0
    for key, (_, name, _, help_text, options_es, options) in setting_texts(
            (TOOLS / 'obiwan_ajustes.h').read_text(encoding='utf-8')):
        count += 1
        if options.count(';') != options_es.count(';'):
            raise ValueError(f'{key}: es and en do not have the same options')
        if key in own:
            continue
        for text in filter(None, (name, help_text, options)):
            if text not in known:
                raise ValueError(f'{key}: {text!r} has no row in {path.name}')
            used.add(text)
        if options and len({column.count(';') for column in known[options]}) != 1:
            raise ValueError(f'{key}: {options!r} does not have the same options in every language')
    unused = set(known) - used
    if unused:
        raise ValueError(f'{path.name}: rows not used by any setting: {sorted(unused)}')
    return count


def python_fields(node, *, format_spec=False):
    if isinstance(node, ast.Constant) and isinstance(node.value, str):
        if not node.value and not format_spec:
            raise ValueError('empty language column')
        return (('literal', node.value),) if format_spec else printf_fields(node.value)
    if not isinstance(node, ast.JoinedStr):
        raise ValueError('expected a string literal or f-string')

    fields = []
    for part in node.values:
        if isinstance(part, ast.FormattedValue):
            spec = python_fields(part.format_spec, format_spec=True) if part.format_spec else ()
            fields.append(('f-string', ast.unparse(part.value), part.conversion, spec))
        else:
            fields.extend(python_fields(part, format_spec=format_spec))
    return tuple(fields)


def check_python(path):
    tree = ast.parse(path.read_text(encoding='utf-8'), filename=path.name)
    check_names = ('say', 'fail', 'tr')
    counts = dict.fromkeys(check_names, 0)
    for node in ast.walk(tree):
        if not isinstance(node, ast.Call) or not isinstance(node.func, ast.Name):
            continue
        name = node.func.id
        if name not in counts:
            continue
        # These wrappers forward their already checked arguments to tr.
        if name == 'tr' and [arg.id for arg in node.args if isinstance(arg, ast.Name)] == list(LANGUAGES):
            continue
        counts[name] += 1
        try:
            check_columns([python_fields(arg) for arg in node.args])
        except ValueError as error:
            raise ValueError(f'{path.name}:{node.lineno}: {name}: {error}') from error
    for name in check_names:
        if not counts[name]:
            raise ValueError(f'{path.name}: no {name} messages found')
    return counts


def main():
    try:
        settings = check_c(TOOLS / 'configurador_obiwan_textos.h', 'TX', has_identifier=True)
        options = check_settings()
        setup = check_c(TOOLS / 'setup_obiwan.c', 'T5')
        python = check_python(TOOLS / 'instalar_obiwan.py')
    except (OSError, SyntaxError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1
    print(f'configurador_obiwan_textos.h: {settings} TX rows OK')
    print(f'obiwan_ajustes.h: {options} settings with fr, de and it OK')
    print(f'setup_obiwan.c: {setup} T5 calls OK')
    print('instalar_obiwan.py: ' + ', '.join(f'{count} {name}' for name, count in python.items()) + ' messages OK')
    print('All messages have five language columns with matching format placeholders.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
