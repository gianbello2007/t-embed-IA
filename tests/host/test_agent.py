"""The functions declared to Claude and Gemini are valid JSON and schemas."""
import json
import os
import re
import subprocess
import sys

TYPES = {"string", "integer", "number", "boolean"}


def declared(which):
    return json.loads(subprocess.run([sys.argv[1], which], check=True, capture_output=True, text=True).stdout)


def check(name, description, schema):
    assert re.fullmatch(r"[a-zA-Z0-9_-]{1,64}", name), name
    assert len(description) > 20, name
    if schema is None:
        return
    check_object(name, schema)


def check_object(name, schema):
    assert schema["type"] == "object"
    properties = schema["properties"]
    for key, value in properties.items():
        assert re.fullmatch(r"[a-z_]+", key), key
        if value["type"] == "array":
            assert set(value) == {"type", "items"}, (name, key)
            check_object(name, value["items"])
            continue
        assert value["type"] in TYPES, (name, key)
        assert set(value) <= {"type", "description", "enum"}, (name, key)
    assert set(schema.get("required", [])) <= set(properties), name


claude = declared("claude")
own = [tool for tool in claude if "input_schema" in tool]
for tool in own:
    check(tool["name"], tool["description"], tool["input_schema"])
    assert tool["eager_input_streaming"] is True
assert [tool for tool in claude if tool not in own] == [
    {"type": "web_search_20250305", "name": "web_search", "max_uses": 4}
]
assert declared("claude-sem-busca") == own

gemini = declared("gemini")
assert len(gemini) == 1
functions = gemini[0]["functionDeclarations"]
for function in functions:
    check(function["name"], function["description"], function.get("parameters"))
    assert "parameters" not in function or function["parameters"]["properties"], function["name"]
names = [function["name"] for function in functions]
assert len(names) == len(set(names))
assert names == [tool["name"] for tool in own] + ["pesquisar_na_web"]
assert [f["name"] for f in declared("gemini-sem-busca")[0]["functionDeclarations"]] == names[:-1]
assert declared("voz") == declared("gemini-sem-busca") + [{"googleSearch": {}}]
assert declared("voz-sem-busca") == declared("gemini-sem-busca")

# What goes to the computer is what the program there understands.
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "pc"))
from tembed_pc import actions, tasks  # noqa: E402

assert set(tasks.TOOLS) <= set(names)
act = next(tool for tool in own if tool["name"] == "agir_no_computador")["input_schema"]
fields = act["properties"]["acoes"]["items"]["properties"]
assert set(fields) == set(tasks.FIELDS)
assert tuple(fields["tipo"]["enum"]) == actions.TYPES and fields["navegador"]["enum"] == list(actions.BROWSERS)
targets = {kind: set(re.split(r", | ou ", options)) for kind, options in
           re.findall(r"([a-z_]+): ([^.]+)(?:\. |$)", fields["alvo"]["description"])}
for kind, table in {"pesquisar": actions.ENGINES, "abrir_pasta": actions.FOLDERS, "atalho": actions.SHORTCUTS,
                    "volume": actions.VOLUME, "energia": actions.POWER}.items():
    assert targets[kind] == set(table), (kind, targets[kind] ^ set(table))
for name, field, values in (("consultar_computador", "o_que", ("janelas", "programas", "sistema", "texto_copiado")),
                            ("escrever_no_computador", "modo", ("copiar", "colar", "arquivo"))):
    schema = next(tool for tool in own if tool["name"] == name)["input_schema"]
    assert schema["properties"][field]["enum"] == list(values)
    for value in values:
        tasks.read(json.dumps({"tool": name, "input": {field: value, "texto": "x", "nome": "x.txt"}}).encode())
print(f"{len(names)} functions declared OK")
