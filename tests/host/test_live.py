"""The board's voice client against a real WebSocket library.

Plays the Gemini Live API (same messages) with the `websockets` package:
checks what the board sends and answers with more speech than its queue holds.
Usage: python3 test_live.py <live_client>
"""
import array
import asyncio
import base64
import json
import sys

import websockets

RATE = 24000
seen = {"setups": [], "picture": 0, "answers": [], "sound": array.array("h"), "ends": 0}
position = 0


async def serve(ws):
    global position
    setup = json.loads(await ws.recv())["setup"]
    seen["setups"].append(setup)
    first = len(seen["setups"]) == 1
    await ws.send(json.dumps({"setupComplete": {}}).encode())
    update = {"newHandle": "retomar-é-1", "resumable": True}
    await ws.send(json.dumps({"sessionResumptionUpdate": update}).encode())
    async for message in ws:
        message = json.loads(message)
        if "toolResponse" in message:
            seen["answers"] += message["toolResponse"]["functionResponses"]
            await speak(ws, first)
            continue
        data = message["realtimeInput"]
        if "video" in data:
            seen["picture"] += len(data["video"]["data"])
            continue
        if "audio" in data:
            assert data["audio"]["mimeType"] == "audio/pcm;rate=16000"
            seen["sound"].frombytes(base64.b64decode(data["audio"]["data"], validate=True))
            continue
        assert data == {"audioStreamEnd": True}
        seen["ends"] += 1
        await (await ws.ping())  # the board must answer while it talks
        text = {"serverContent": {"inputTranscription": {"text": f"pergunta {seen['ends']} "}}}
        await ws.send(json.dumps(text, ensure_ascii=first).encode())
        args = {"texto": "chaves {}[] e \"aspas\"", "lista": [{"a": 1}]}
        call = {"functionCalls": [{"id": f"c{seen['ends']}", "name": "lembrar", "args": args}]}
        await ws.send(json.dumps({"toolCall": call}, ensure_ascii=not first, indent=2).encode())


async def speak(ws, first):
    global position
    for piece in range(20):
        pcm = array.array("h", ((position + i + 32768) % 65536 - 32768 for i in range(5000)))
        position += 5000
        part = {"inlineData": {"mimeType": f"audio/pcm;rate={RATE}", "data": base64.b64encode(pcm).decode()}}
        await ws.send(json.dumps({"serverContent": {"modelTurn": {"parts": [part]}}}).encode())
        await ws.send(json.dumps({"serverContent": {"outputTranscription": {"text": f"ção{piece} "}}}))
    await ws.send(json.dumps({"serverContent": {"generationComplete": True}}).encode())
    await ws.send(json.dumps({"serverContent": {"turnComplete": True}}).encode())
    if first:
        await ws.send(json.dumps({"goAway": {"timeLeft": "5s"}}).encode())


async def main():
    async with websockets.serve(serve, "127.0.0.1", 0, compression=None) as server:
        port = server.sockets[0].getsockname()[1]
        client = await asyncio.create_subprocess_exec(sys.argv[1], str(port), stdout=asyncio.subprocess.PIPE)
        out, _ = await asyncio.wait_for(client.communicate(), 40)
    text = out.decode()
    assert client.returncode == 0, text
    assert "conexao 0 terminou: 3" in text and "conexao 1 terminou: 0" in text, text
    assert "tocado: 200000 errado: 0 turnos: 2" in text, text
    assert "ouvido: pergunta 1 pergunta 2 " in text and text.count("ção19") == 2, text
    assert seen["picture"] == 800000 and [a["id"] for a in seen["answers"]] == ["c1", "c2"]
    sent = json.loads(seen["answers"][0]["response"]["result"])
    assert sent == {"texto": 'chaves {}[] e "aspas"', "lista": [{"a": 1}]}, sent
    one, two = seen["setups"]
    assert one["model"] == "models/gemini-3.8-live" and one["sessionResumption"] == {}
    assert two["sessionResumption"] == {"handle": "retomar-é-1"}
    assert one["systemInstruction"]["parts"][0]["text"] == 'Você é "simpático".\nFale pouco.'
    voice = one["generationConfig"]["speechConfig"]["voiceConfig"]["prebuiltVoiceConfig"]["voiceName"]
    assert voice == "Kore" and one["generationConfig"]["responseModalities"] == ["AUDIO"]
    assert seen["sound"].tolist() == list(range(24000)) and seen["ends"] == 2
    print("live conversation over a real WebSocket: ok")


asyncio.run(main())
