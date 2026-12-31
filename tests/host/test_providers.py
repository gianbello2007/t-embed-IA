"""Checks the request bodies printed by test_providers against the rules of
the Messages API and of generateContent.  Usage: test_providers.py <program>"""
import json
import subprocess
import sys

lines = subprocess.run([sys.argv[1]], check=True, capture_output=True, text=True).stdout.splitlines()
bodies = dict(line.split("\t", 1) for line in lines)
assert len(bodies) > 25, len(bodies)


def check_claude(name, body):
    tools = {t["name"] for t in body.get("tools", [])}
    messages = body["messages"]
    assert messages[0]["role"] == "user"
    pending = []
    for i, message in enumerate(messages):
        assert message["role"] == ("user" if i % 2 == 0 else "assistant"), "turnos alternados"
        blocks = message["content"]
        assert blocks, "mensagem vazia"
        results = [b for b in blocks if b["type"] == "tool_result"]
        assert blocks[: len(results)] == results, "resultados vêm antes do texto"
        assert [r["tool_use_id"] for r in results] == pending, "um resultado para cada chamada, na ordem"
        assert all(r["content"].strip() for r in results)
        pending = [b["id"] for b in blocks if b["type"] == "tool_use"]
        for b in blocks:
            if b["type"] == "text":
                assert b["text"].strip()
            if b["type"] == "tool_use":
                assert isinstance(b["input"], dict) and tools
            if b["type"] == "server_tool_use":
                assert isinstance(b["input"], dict)
    assert not pending
    if tools:
        assert "leds" in tools and "pesquisar_na_web" not in tools
    if "compat" in name or "sem-funcoes" in name:
        assert "web_search" not in tools and "cache_control" not in body
        assert not any(b["type"] in ("thinking", "server_tool_use", "web_search_tool_result")
                       for m in messages if "compat" in name for b in m["content"])
    if "completo" in name:
        assert "web_search" in tools and body["cache_control"] == {"type": "ephemeral"}


def check_gemini(name, body):
    contents = body["contents"]
    assert contents[0]["role"] == "user"
    declared = [f["name"] for t in body.get("tools", []) for f in t.get("functionDeclarations", [])]
    pending = []
    for i, content in enumerate(contents):
        assert content["role"] == ("user" if i % 2 == 0 else "model"), "turnos alternados"
        parts = content["parts"]
        assert parts
        answers = [p["functionResponse"] for p in parts if "functionResponse" in p]
        assert [(a["name"], a.get("id")) for a in answers] == pending
        assert all(isinstance(a["response"], dict) and a["response"] for a in answers)
        calls = [p for p in parts if "functionCall" in p]
        pending = [(p["functionCall"]["name"], p["functionCall"].get("id")) for p in calls]
        if calls:
            assert declared and calls[0].get("thoughtSignature"), "a primeira chamada leva assinatura"
            assert all(isinstance(p["functionCall"].get("args", {}), dict) for p in calls)
    assert not pending
    assert ("pesquisar_na_web" in declared) == ("completo" in name or "compat" in name)


for name, text in bodies.items():
    body = json.loads(text)
    try:
        (check_claude if "messages" in body else check_gemini)(name, body)
    except AssertionError:
        print(name, json.dumps(body.get("messages") or body.get("contents"), ensure_ascii=False, indent=1))
        raise

first = json.loads(bodies["claude-funcoes-completo"])["messages"]
assert first[0]["content"][0]["text"].startswith("<contexto>")
assert [b["type"] for b in first[1]["content"]] == ["thinking", "text", "tool_use", "tool_use"]
assert first[1]["content"][2]["input"] == {"texto": "pão", "daqui_a_minutos": 5}
assert first[2]["content"][1]["is_error"] is True
broken = json.loads(bodies["claude-quebrado-completo"])["messages"][1]["content"][0]
assert broken["input"] == {"INVALID_JSON": '{"efeito": "gi'}
quoted = json.loads(bodies["claude-busca-completo"])["messages"][1]["content"]
assert [b["type"] for b in quoted] == ["server_tool_use", "web_search_tool_result", "text"]
assert quoted[2]["text"] == "Foi 2 a 1." and quoted[2]["citations"][0]["url"].endswith("/a")
signed = json.loads(bodies["gemini-funcoes-completo"])["contents"][1]["parts"]
assert signed[1]["thoughtSignature"] == "U0lH" and "thoughtSignature" not in signed[2]
nested = json.loads(bodies["gemini-pesquisa"])
assert nested["tools"] == [{"googleSearch": {}}]
print(f"provider tests OK ({len(bodies)} requests)")
