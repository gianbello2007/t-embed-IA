"""The functions declared to Claude and Gemini are valid JSON and schemas."""
import json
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
    assert schema["type"] == "object"
    properties = schema["properties"]
    for key, value in properties.items():
        assert re.fullmatch(r"[a-z_]+", key), key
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
print(f"{len(names)} functions declared OK")
