"""Testes do T-Embed PC sem Windows, placa ou internet: python -m unittest discover tests/pc"""

import json
import threading
import unittest

import httpx2
from fakes import FakeComputer, find_app

from tembed_pc import actions, claude, phrases
from tembed_pc.assistant import Assistant


def labels(text):
    plan = phrases.understand(text, find_app)
    return None if plan is None else [action.label for action in plan.actions]


class Phrases(unittest.TestCase):
    def test_understood(self):
        for text, expected in {
            "Eu quero que abra o Chrome e pesquise receita de pão no navegador e entre no YouTube.":
                ["Pesquisar “receita de pão” no Google no Chrome", "Entrar em www.youtube.com no Chrome"],
            "Abra o Chrome e pesquise receita de pão do navegador.":
                ["Pesquisar “receita de pão” no Google no Chrome"],
            "abre a calculadora, por favor": ["Abrir Calculadora"],
            "Entra no g1 ponto globo ponto com": ["Entrar em g1.globo.com"],
            "pesquise no YouTube lo-fi para estudar": ["Pesquisar “lo-fi para estudar” no YouTube"],
            "Pesquise como abrir uma conta no banco": ["Pesquisar “como abrir uma conta no banco” no Google"],
            "pesquise gatos e cachorros": ["Pesquisar “gatos e cachorros” no Google"],
            "Coloque o volume em 30%": ["Volume em 30%"],
            "abaixa o som": ["Diminuir o volume"],
            "Abra a pasta de downloads": ["Abrir a pasta Downloads"],
            "toca a próxima música": ["Próxima faixa"],
            "Abra uma nova aba": ["Abrir uma aba"],
            "abra o Word e escreva olá mundo": ["Abrir Word", "Digitar “olá mundo”"],
            "digite abra a porta, por favor feche": ["Digitar “abra a porta, por favor feche”"],
            "digite bom dia e aperte enter": ["Digitar “bom dia” e teclar Enter"],
        }.items():
            with self.subTest(text):
                self.assertEqual(labels(text), expected)

    def test_left_for_claude(self):
        for text in ("Quanto é dois mais dois?", "abra o meu trabalho da faculdade", "entre no primeiro resultado",
                     "abra a calculadora e faça um bolo", "coloque o volume em 300", "", "...", "não abra nada"):
            with self.subTest(text):
                self.assertIsNone(labels(text))
        self.assertFalse(phrases.understand("entre no site da prefeitura de Campinas", find_app).certain)


class Actions(unittest.TestCase):
    def test_refused(self):
        for fields in ({"type": "executar", "target": "cmd"}, {"type": "abrir_site", "target": "file:///C:/x.exe"},
                       {"type": "abrir_site", "target": "javascript:alert(1)"}, {"type": "abrir_site", "target": "x"},
                       {"type": "abrir_site", "target": "https://a.com", "browser": "calc"},
                       {"type": "abrir_site", "target": "https://user:pw@a.com"},
                       {"type": "abrir_pasta", "target": "C:\\Windows"}, {"type": "atalho", "target": "win r"},
                       {"type": "energia", "target": "formatar"}, {"type": "pesquisar", "text": "  "}):
            with self.subTest(fields), self.assertRaises(actions.InvalidAction):
                actions.build(**fields)

    def test_typed_text_has_no_line_breaks(self):
        self.assertEqual(actions.build("digitar", text="dir\r\ndel x\n").text, "dir del x")

    def test_urls(self):
        search = actions.build("pesquisar", "google", "pão & café?")
        self.assertEqual(search.url, "https://www.google.com/search?q=p%C3%A3o+%26+caf%C3%A9%3F")
        self.assertEqual(actions.build("abrir_primeiro_resultado", text="olx").url,
                         "https://duckduckgo.com/?q=%5Colx")

    def test_confirmation(self):
        asks = [a for a in (actions.build("energia", "desligar"), actions.build("digitar", text="oi", enter=True),
                            actions.build("atalho", "fechar janela"), actions.build("atalho", "enter"))]
        self.assertTrue(all(action.needs_confirmation for action in asks))
        self.assertFalse(actions.build("digitar", text="oi").needs_confirmation)


def reply(body, stop="end_turn", status=200):
    """Claude com a rede trocada por uma resposta pronta; guarda o pedido."""
    sent = []

    def handler(request):
        sent.append(request)
        if status != 200:
            return httpx2.Response(status, json={"type": "error", "error": {"type": "x", "message": "x"}})
        return httpx2.Response(200, json={
            "id": "msg_1", "type": "message", "role": "assistant", "model": "claude-opus-5-6", "stop_reason": stop,
            "stop_sequence": None, "usage": {"input_tokens": 1, "output_tokens": 1},
            "content": [{"type": "thinking", "thinking": "", "signature": "s"}, {"type": "text", "text": body}]})

    client = claude.Claude("sk-ant-teste", http_client=httpx2.Client(transport=httpx2.MockTransport(handler)))
    client.client = client.client.with_options(max_retries=0)
    return client, sent


def action(**fields):
    return {"type": "", "target": "", "text": "", "browser": "", "enter": False, "amount": 0, **fields}


class ClaudePlan(unittest.TestCase):
    def test_plan_and_request(self):
        client, sent = reply(json.dumps({"message": "", "actions": [
            action(type="abrir_app", target="Google Chrome"), action(type="pesquisar", target="google", text="gatos")]}))
        plan = client.plan("quero ver uns gatos no chrome")
        self.assertEqual([a.label for a in plan.actions], ["Pesquisar “gatos” no Google no Chrome"])
        body = json.loads(sent[0].content)
        self.assertEqual(body["model"], claude.DEFAULT_MODEL)
        self.assertEqual(body["messages"], [{"role": "user", "content": "quero ver uns gatos no chrome"}])
        self.assertEqual(body["output_config"]["format"]["type"], "json_schema")
        self.assertEqual(body["fallbacks"], "default")

    def test_bad_answers(self):
        for body, stop in ((json.dumps({"message": "", "actions": [action(type="abrir_site", target="file:///c")]}),
                            "end_turn"), ("{", "end_turn"), ("{}", "end_turn"), ("", "refusal"),
                           ('{"actions": [], "message": ""}', "schema_enforcement_failed"), ("{", "max_tokens")):
            with self.subTest(body=body, stop=stop), self.assertRaises(claude.ClaudeError):
                reply(body, stop)[0].plan("x")

    def test_api_errors(self):
        for status, word in ((401, "chave"), (429, "Limite"), (529, "529")):
            with self.subTest(status), self.assertRaisesRegex(claude.ClaudeError, word):
                reply("", status=status)[0].plan("x")


class Typed(unittest.TestCase):
    def run_typed(self, text, planner=lambda: None, allow=False):
        computer, results = FakeComputer(), []
        done = threading.Event()

        def notify(kind, **data):
            if kind == "result":
                results.append(data)
                done.set()

        helper = Assistant(None, computer, planner, (claude.ClaudeError,), notify)
        helper.ask = lambda question: allow
        threading.Thread(target=helper.work, daemon=True).start()
        helper.typed(text)
        self.assertTrue(done.wait(5))
        helper.stop()
        return [a.label for a in computer.done], results[0]

    def test_asks_before_risky(self):
        self.assertEqual(self.run_typed("desligue o computador")[0], [])
        self.assertEqual(self.run_typed("desligue o computador", allow=True)[0], ["Desligar o computador em 30 segundos"])

    def test_claude_answers_without_actions(self):
        client, _ = reply(json.dumps({"message": "São quatro.", "actions": []}))
        self.assertEqual(self.run_typed("quanto é dois mais dois", lambda: client),
                         ([], {"heard": "quanto é dois mais dois", "detail": "São quatro.", "ok": True}))


if __name__ == "__main__":
    unittest.main()
